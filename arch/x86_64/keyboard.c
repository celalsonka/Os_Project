/*
 * keyboard.c — PS/2 klavye sürücüsü (yoklama ile) ve Türkçe Q klavye düzeni.
 *
 * Klavye her tuşa basıldığında ve bırakıldığında bir "tarama kodu" (scancode) gönderir.
 * Tarama kodu tuşun fiziksel yerini söyler, harfi söylemez; hangi harfin yazılacağına
 * klavye düzeni (burada Türkçe Q) karar verir. PS/2 denetleyicisi (8042) kodları
 * varsayılan olarak "set 1" biçimine çevirir: basış = kod, bırakış = kod | 0x80.
 * Bazı tuşlar (sağ Alt = AltGr, keypad Enter) önce 0xE0 ön eki gönderir.
 *
 * Şimdilik kesme yok: durum yazmacını sürekli okuyarak (yoklama/polling) bayt bekliyoruz.
 * Denetleyiciyi BIOS'un kurduğu haliyle kullanıyoruz. Kaynak: OSDev "PS/2 Keyboard".
 */
#include "arch.h"
#include "io.h"

#define PS2_DATA          0x60
#define PS2_STATUS        0x64
#define STATUS_OUTPUT_FULL 0x01   /* Okunacak bayt var */
#define STATUS_FROM_MOUSE  0x20   /* Bayt fareden geldi (klavyeye ait değil) */

#define SC_RELEASE        0x80    /* Bırakış kodlarında 7. bit 1 */
#define SC_EXTENDED       0xE0
#define SC_LEFT_SHIFT     0x2A
#define SC_RIGHT_SHIFT    0x36
#define SC_ALT            0x38    /* 0xE0 ön ekiyle: sağ Alt (AltGr) */
#define SC_CAPS_LOCK      0x3A
#define SC_ENTER          0x1C    /* 0xE0 ön ekiyle: keypad Enter */
#define KEY_COUNT         0x58

/* Türkçe Q düzeni: tarama kodu -> Unicode kod noktası. 0 = karakter üretmeyen tuş. */
static const uint16_t keymap_normal[KEY_COUNT] = {
    [0x02] = '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '*', '-', '\b', '\t',
    [0x10] = 'q', 'w', 'e', 'r', 't', 'y', 'u', 0x0131 /* ı */, 'o', 'p',
             0x011F /* ğ */, 0x00FC /* ü */, '\n',
    [0x1E] = 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', 0x015F /* ş */, 'i', '"',
    [0x2B] = ',', 'z', 'x', 'c', 'v', 'b', 'n', 'm', 0x00F6 /* ö */, 0x00E7 /* ç */, '.',
    [0x37] = '*', [0x39] = ' ', [0x56] = '<',
};

static const uint16_t keymap_shift[KEY_COUNT] = {
    [0x02] = '!', '\'', '^', '+', '%', '&', '/', '(', ')', '=', '?', '_', '\b', '\t',
    [0x10] = 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P',
             0x011E /* Ğ */, 0x00DC /* Ü */, '\n',
    [0x1E] = 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', 0x015E /* Ş */, 0x0130 /* İ */,
             0x00E9 /* é */,
    [0x2B] = ';', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', 0x00D6 /* Ö */, 0x00C7 /* Ç */, ':',
    [0x37] = '*', [0x39] = ' ', [0x56] = '>',
};

/* AltGr (sağ Alt) ile basılınca. */
static const uint16_t keymap_altgr[KEY_COUNT] = {
    [0x03] = 0x00A3 /* £ */, '#', '$', 0x00BD /* ½ */, [0x08] = '{', '[', ']', '}', '\\', '|',
    [0x10] = '@', [0x12] = 0x20AC /* € */, [0x1B] = '~', [0x2B] = '`', [0x56] = '|',
};

static bool shift_down, altgr_down, caps_lock, extended;

/* Harf tuşları: Caps Lock yalnızca bunları etkiler. Türkçe Q'da üç harf sırası
 * kesintisiz (q..ü, a..i, z..ç), bu yüzden üç aralık yeterli. */
static bool is_letter_key(uint8_t sc)
{
    return (sc >= 0x10 && sc <= 0x1B) || (sc >= 0x1E && sc <= 0x28) ||
           (sc >= 0x2C && sc <= 0x34);
}

static uint8_t read_scancode(void)
{
    for (;;) {
        uint8_t status = inb(PS2_STATUS);
        if (!(status & STATUS_OUTPUT_FULL)) {
            cpu_relax();
            continue;
        }
        uint8_t byte = inb(PS2_DATA);   /* Okumak tamponu boşaltır */
        if (!(status & STATUS_FROM_MOUSE))
            return byte;
    }
}

/* Bir tarama kodunu işler; karakter üretirse onu, üretmezse 0 döndürür. */
static uint32_t handle_scancode(uint8_t sc)
{
    if (sc == SC_EXTENDED) {
        extended = true;
        return 0;
    }
    bool released = sc & SC_RELEASE;
    uint8_t key = sc & ~SC_RELEASE;

    if (extended) {             /* Ön ekli tuşlardan yalnızca AltGr ve keypad Enter */
        extended = false;
        if (key == SC_ALT)
            altgr_down = !released;
        else if (key == SC_ENTER && !released)
            return '\n';
        return 0;
    }

    if (key == SC_LEFT_SHIFT || key == SC_RIGHT_SHIFT) {
        shift_down = !released;
        return 0;
    }
    if (released || key >= KEY_COUNT)
        return 0;
    if (key == SC_CAPS_LOCK) {
        caps_lock = !caps_lock;
        return 0;
    }

    if (altgr_down)
        return keymap_altgr[key];
    bool upper = shift_down != (caps_lock && is_letter_key(key));
    return upper ? keymap_shift[key] : keymap_normal[key];
}

uint32_t arch_keyboard_read(void)
{
    for (;;) {
        uint32_t c = handle_scancode(read_scancode());
        if (c)
            return c;
    }
}
