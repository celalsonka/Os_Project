/*
 * utf8.h — UTF-8 kodlama/çözme.
 *
 * UTF-8, Unicode kod noktalarını 1-4 bayta kodlar: ASCII tek bayttır, 'ğ' (U+011F)
 * gibi harfler 2 bayttır. Kaynak kodumuz ve seri port UTF-8 kullanır; ekran ise
 * her kod noktası için fonttan bir glif çizer.
 */
#ifndef UTF8_H
#define UTF8_H

#include <stdbool.h>
#include <stdint.h>

#define UTF8_REPLACEMENT 0xFFFD /* Bozuk bayt dizisi yerine kullanılan "�" */

/* Bayt bayt çözücü: kprintf karakterleri tek tek ürettiği için durum saklanır. */
struct utf8_decoder {
    uint32_t cp;        /* Birikmekte olan kod noktası */
    int remaining;      /* Beklenen devam baytı sayısı */
};

/* Bir bayt verir; bir kod noktası tamamlanınca *out'a yazıp true döndürür. */
bool utf8_decode(struct utf8_decoder *d, uint8_t byte, uint32_t *out);

/* Kod noktasını out'a (en çok 4 bayt) kodlar, bayt sayısını döndürür. */
int utf8_encode(uint32_t cp, char out[4]);

#endif
