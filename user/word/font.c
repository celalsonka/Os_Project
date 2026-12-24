/*
 * font.c — The letters: five sizes of the Terminus font.
 *
 * The same kind of PSF files the console uses (kernel/font.c explains the format), but here
 * all five must be ready at the same time, so each has its own table. Every letter of a size
 * is equally wide. Bold and italic are made from these shapes while drawing (view.c).
 */
#include "../../kernel/include/utf8.h"
#include "word.h"

/* Embeds a font file into the program; sym = its start, sym_end = its end. */
#define EMBED_FONT(sym, file)                                      \
    __asm__(".section .rodata\n" #sym ":\n"                        \
            ".incbin \"" FONT_DIR "/Lat15-" file ".psf\"\n" #sym "_end:\n" \
            ".previous\n");                                        \
    extern const uint8_t sym[], sym##_end[]

EMBED_FONT(terminus16, "Terminus16");
EMBED_FONT(terminus20, "Terminus20x10");
EMBED_FONT(terminus24, "Terminus24x12");
EMBED_FONT(terminus28, "Terminus28x14");
EMBED_FONT(terminus32, "Terminus32x16");

static const struct {
    const uint8_t *start, *end;
} files[SIZE_COUNT] = {
    { terminus16, terminus16_end }, { terminus20, terminus20_end }, { terminus24, terminus24_end },
    { terminus28, terminus28_end }, { terminus32, terminus32_end },
};

#define PSF1_MAGIC      0x0436          /* PSF1: 4-byte header, 8 wide, 16-bit Unicode table */
#define PSF1_MODE512    0x01
#define PSF1_SEPARATOR  0xFFFF
#define PSF1_SEQUENCE   0xFFFE
#define PSF2_SEPARATOR  0xFF            /* PSF2: 32-byte header, any size, UTF-8 table */
#define PSF2_SEQUENCE   0xFE
#define MAP_SIZE        0x2600          /* Letters, punctuation, currency, box drawing */

static struct font {
    const uint8_t *glyphs;
    int width, height, stride, ascent;
    uint16_t glyph_of[MAP_SIZE];        /* Code point -> glyph number, 0 = not in the font */
} fonts[SIZE_COUNT];

/* Numbers in the file are little-endian and may be unaligned: read byte by byte. */
static uint32_t read16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t read32(const uint8_t *p) { return read16(p) | read16(p + 2) << 16; }

static void map(struct font *f, uint32_t c, int glyph)
{
    if (c < MAP_SIZE && !f->glyph_of[c])
        f->glyph_of[c] = (uint16_t)glyph;
}

static void parse(struct font *f, const uint8_t *data, const uint8_t *end)
{
    bool psf1 = read16(data) == PSF1_MAGIC;
    int count;
    if (psf1) {
        count = data[2] & PSF1_MODE512 ? 512 : 256;
        f->width = 8;
        f->height = data[3];
        f->glyphs = data + 4;
    } else {
        count = (int)read32(data + 16);
        f->height = (int)read32(data + 24);
        f->width = (int)read32(data + 28);
        f->glyphs = data + read32(data + 8);
    }
    f->stride = (f->width + 7) / 8;

    /* The table lists, for each glyph, the code points it draws; what follows a "sequence"
     * marker (combined characters) is skipped. */
    const uint8_t *p = f->glyphs + count * f->stride * f->height;
    for (int glyph = 0; glyph < count && p < end; glyph++) {
        bool in_sequence = false;
        if (psf1) {
            for (; read16(p) != PSF1_SEPARATOR; p += 2) {
                in_sequence = in_sequence || read16(p) == PSF1_SEQUENCE;
                if (!in_sequence)
                    map(f, read16(p), glyph);
            }
            p += 2;
        } else {
            struct utf8_decoder decoder = { 0 };
            for (; *p != PSF2_SEPARATOR; p++) {
                uint32_t c;
                in_sequence = in_sequence || *p == PSF2_SEQUENCE;
                if (!in_sequence && utf8_decode(&decoder, *p, &c))
                    map(f, c, glyph);
            }
            p++;
        }
    }

    /* Letters of different sizes on one line must stand on the same line: find where 'H'
     * ends, i.e. its lowest row with a pixel. */
    const uint8_t *h = f->glyphs + f->glyph_of['H'] * f->stride * f->height;
    for (int row = 0; row < f->height; row++)
        if (h[row * f->stride] || h[row * f->stride + f->stride - 1])
            f->ascent = row + 1;
}

void fonts_init(void)
{
    for (int size = 0; size < SIZE_COUNT; size++)
        parse(&fonts[size], files[size].start, files[size].end);
}

struct glyph glyph_for(uint32_t cell)
{
    const struct font *f = &fonts[CELL_SIZE(cell)];
    uint32_t c = CELL_CHAR(cell);
    int glyph = c < MAP_SIZE && f->glyph_of[c] ? f->glyph_of[c] : f->glyph_of['?'];
    return (struct glyph){ f->glyphs + glyph * f->stride * f->height,
                           f->width, f->height, f->stride, f->ascent };
}
