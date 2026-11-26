/*
 * font.c — Parses the embedded PSF fonts and builds the code point -> glyph table.
 *
 * The fonts come from Linux's console-setup package (Terminus: SIL OFL 1.1; VGA: public
 * domain) and are embedded into the kernel's .rodata with .incbin (Makefile, build/fonts/).
 * The Lat15-* fonts contain the Turkish letters (ğ ı İ ş ...).
 * Two formats exist (sources: the kbd project's "psffontformat"; OSDev "PC Screen Font"):
 *   PSF1: 4-byte header; always 8 wide; 256/512 glyphs; Unicode table of 16-bit numbers.
 *   PSF2: 32-byte header; any size; Unicode table in UTF-8.
 * In both tables a glyph's entry ends with a terminator (PSF1 0xFFFF, PSF2 0xFF); what follows
 * a "sequence" marker (0xFFFE / 0xFE) are combined characters, which are skipped.
 */
#include "font.h"

#include "string.h"
#include "utf8.h"

/* Embeds a font file into .rodata; sym = its start, sym_end = its end. */
#define EMBED_FONT(sym, file)                                      \
    __asm__(".section .rodata\n" #sym ":\n"                        \
            ".incbin \"" FONT_DIR "/" file ".psf\"\n" #sym "_end:\n" \
            ".previous\n");                                        \
    extern const uint8_t sym[], sym##_end[]

EMBED_FONT(font_terminus16, "Lat15-Terminus16");
EMBED_FONT(font_terminus24, "Lat15-Terminus24x12");
EMBED_FONT(font_terminus32, "Lat15-Terminus32x16");
EMBED_FONT(font_vga16, "Lat15-VGA16");
EMBED_FONT(font_vga8, "Lat15-VGA8");

static const struct {
    const char *name;
    const uint8_t *start, *end;
} embedded[] = {
    { "terminus16", font_terminus16, font_terminus16_end },     /* 8x16 */
    { "terminus24", font_terminus24, font_terminus24_end },     /* 12x24 */
    { "terminus32", font_terminus32, font_terminus32_end },     /* 16x32 */
    { "vga16", font_vga16, font_vga16_end },                    /* 8x16, the classic VGA font */
    { "vga8", font_vga8, font_vga8_end },                       /* 8x8 */
};
#define EMBEDDED_COUNT (sizeof(embedded) / sizeof(embedded[0]))

#define PSF1_MAGIC      0x0436
#define PSF1_MODE512    0x01    /* 512 glyphs (otherwise 256) */
#define PSF1_HAS_TABLE  0x06    /* Has a Unicode table */
#define PSF1_SEPARATOR  0xFFFF
#define PSF1_SEQUENCE   0xFFFE
#define PSF2_MAGIC      0x864AB572
#define PSF2_HAS_TABLE  0x01
#define PSF2_SEPARATOR  0xFF
#define PSF2_SEQUENCE   0xFE

#define NO_GLYPH        0xFFFF  /* In glyph_of[]: "no glyph for this code point" */
#define MAP_SIZE        0x10000 /* Only the Basic Multilingual Plane (U+0000-U+FFFF) */

static struct font current;
static uint16_t glyph_of[MAP_SIZE];     /* Code point -> glyph number (128 KiB) */
static uint16_t fallback;               /* Glyph for characters the font lacks */

/* Numbers in the file are little-endian and may be unaligned: read byte by byte. */
static uint32_t read16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t read32(const uint8_t *p) { return read16(p) | (read16(p + 2) << 16); }

static void map(uint32_t cp, uint32_t glyph)
{
    if (cp < MAP_SIZE && glyph_of[cp] == NO_GLYPH)     /* The first match wins */
        glyph_of[cp] = (uint16_t)glyph;
}

static void read_psf1_table(const uint8_t *p, const uint8_t *end)
{
    for (uint32_t glyph = 0; glyph < current.glyph_count && p + 2 <= end; glyph++) {
        bool in_sequence = false;
        for (; p + 2 <= end; p += 2) {
            uint32_t value = read16(p);
            if (value == PSF1_SEPARATOR)
                break;
            if (value == PSF1_SEQUENCE)
                in_sequence = true;
            else if (!in_sequence)
                map(value, glyph);
        }
        p += 2;                                         /* Skip the terminator */
    }
}

static void read_psf2_table(const uint8_t *p, const uint8_t *end)
{
    for (uint32_t glyph = 0; glyph < current.glyph_count && p < end; glyph++) {
        bool in_sequence = false;
        struct utf8_decoder dec = { 0 };
        for (; p < end && *p != PSF2_SEPARATOR; p++) {
            uint32_t cp;
            if (*p == PSF2_SEQUENCE)
                in_sequence = true;
            else if (utf8_decode(&dec, *p, &cp) && !in_sequence)
                map(cp, glyph);
        }
        p++;                                            /* Skip the terminator */
    }
}

/* Reads the header into *f; returns the start of the Unicode table, the start of the
 * glyphs for a font without a table, or NULL for a damaged file. */
static const uint8_t *parse_header(const uint8_t *data, const uint8_t *end, struct font *f)
{
    size_t size = (size_t)(end - data);
    bool has_table;
    if (size >= 4 && read16(data) == PSF1_MAGIC) {
        f->width = 8;
        f->height = data[3];
        f->glyph_count = (data[2] & PSF1_MODE512) ? 512 : 256;
        f->glyphs = data + 4;
        has_table = data[2] & PSF1_HAS_TABLE;
    } else if (size >= 32 && read32(data) == PSF2_MAGIC) {
        f->glyphs = data + read32(data + 8);            /* Header size */
        has_table = read32(data + 12) & PSF2_HAS_TABLE;
        f->glyph_count = read32(data + 16);
        f->height = read32(data + 24);
        f->width = read32(data + 28);
    } else {
        return NULL;
    }
    f->stride = (f->width + 7) / 8;
    f->glyph_size = f->stride * f->height;
    const uint8_t *table = f->glyphs + f->glyph_count * f->glyph_size;
    if (f->width == 0 || f->height == 0 || f->glyph_count > NO_GLYPH || table > end)
        return NULL;
    return has_table ? table : f->glyphs;
}

bool font_select(const char *name)
{
    for (size_t i = 0; i < EMBEDDED_COUNT; i++) {
        if (strcmp(embedded[i].name, name) != 0)
            continue;
        struct font f = { .name = embedded[i].name };
        const uint8_t *table = parse_header(embedded[i].start, embedded[i].end, &f);
        if (!table)
            return false;               /* The active font stays unchanged */
        current = f;

        memset(glyph_of, 0xFF, sizeof(glyph_of));       /* Hepsi NO_GLYPH */
        if (table == current.glyphs) {                  /* No table: glyph n = character n */
            for (uint32_t g = 0; g < current.glyph_count; g++)
                map(g, g);
        } else if (read16(embedded[i].start) == PSF1_MAGIC) {
            read_psf1_table(table, embedded[i].end);
        } else {
            read_psf2_table(table, embedded[i].end);
        }

        fallback = glyph_of[UTF8_REPLACEMENT];
        if (fallback == NO_GLYPH)
            fallback = glyph_of['?'] != NO_GLYPH ? glyph_of['?'] : 0;
        return true;
    }
    return false;
}

const struct font *font_current(void)
{
    return &current;
}

const char *font_name(size_t i)
{
    return i < EMBEDDED_COUNT ? embedded[i].name : NULL;
}

bool font_has_glyph(uint32_t cp)
{
    return cp < MAP_SIZE && glyph_of[cp] != NO_GLYPH;
}

const uint8_t *font_glyph(uint32_t cp)
{
    uint32_t glyph = font_has_glyph(cp) ? glyph_of[cp] : fallback;
    return current.glyphs + glyph * current.glyph_size;
}
