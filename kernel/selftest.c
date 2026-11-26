/*
 * selftest.c — Boot-time tests of the architecture-independent code.
 *
 * We wrote our own C library and memory management, so catching mistakes early matters:
 * a badly formatted number or a page handed out twice would otherwise show up later as an
 * unrelated, puzzling crash. The printf expectations are the behaviour of standard C.
 */
#include "selftest.h"

#include <stdint.h>

#include "arch.h"
#include "font.h"
#include "heap.h"
#include "kprintf.h"
#include "panic.h"
#include "pmm.h"
#include "string.h"
#include "utf8.h"

static int passed, failed;

static void check(int ok, const char *what)
{
    if (ok) {
        passed++;
    } else {
        failed++;
        kprintf("  FAILED: %s\n", what);
    }
}

/* Compares ksnprintf output with the expected text; the call itself is the message. */
#define CHECK_FMT(expected, ...)                                \
    do {                                                        \
        char buf_[64];                                          \
        ksnprintf(buf_, sizeof(buf_), __VA_ARGS__);             \
        check(strcmp(buf_, expected) == 0, #__VA_ARGS__);       \
    } while (0)

static void test_kprintf(void)
{
    CHECK_FMT("-42", "%d", -42);
    CHECK_FMT("   42|42   |", "%5d|%-5d|", 42, 42);
    CHECK_FMT("-0042", "%05d", -42);
    CHECK_FMT("ff FF 0", "%x %X %u", 255u, 255u, 0u);
    CHECK_FMT("18446744073709551615", "%llu", (unsigned long long)UINT64_MAX);
    CHECK_FMT("-9223372036854775808", "%lld", (long long)INT64_MIN);
    CHECK_FMT("-2147483648", "%d", INT32_MIN);
    CHECK_FMT("0x0000000000001234", "%p", (void *)0x1234);
    CHECK_FMT("7 ab", "%zu %lx", (size_t)7, 0xabUL);
    CHECK_FMT("A%", "%c%%", 'A');
    CHECK_FMT("[ğü  ]", "[%-4s]", "ğü");          /* The width counts characters */

    char small[4];
    int n = ksnprintf(small, sizeof(small), "abcdef");
    check(n == 6 && strcmp(small, "abc") == 0, "ksnprintf truncation");
}

static void test_string(void)
{
    char buf[8] = "abcdef";
    memmove(buf + 1, buf, 5);                       /* Overlapping, forwards */
    check(memcmp(buf, "aabcde", 6) == 0, "memmove forwards");
    memmove(buf, buf + 1, 5);                       /* Overlapping, backwards */
    check(memcmp(buf, "abcdee", 6) == 0, "memmove backwards");
    check(strcmp("abc", "abd") < 0 && strcmp("b", "a") > 0 && strcmp("x", "x") == 0,
          "strcmp");
    check(strlen("ğ") == 2, "strlen counts UTF-8 bytes");
}

static void test_utf8(void)
{
    char out[4];
    check(utf8_encode(0x011F, out) == 2 && (uint8_t)out[0] == 0xC4 && (uint8_t)out[1] == 0x9F,
          "utf8_encode ğ");
    check(utf8_encode(0x20AC, out) == 3, "utf8_encode €");

    /* "ğ€" + a stray byte (0x80) + "A" -> U+011F, U+20AC, U+FFFD, 'A' */
    const uint8_t input[] = { 0xC4, 0x9F, 0xE2, 0x82, 0xAC, 0x80, 'A' };
    const uint32_t expected[] = { 0x011F, 0x20AC, UTF8_REPLACEMENT, 'A' };
    struct utf8_decoder d = { 0 };
    uint32_t got[4];
    int count = 0;
    for (size_t i = 0; i < sizeof(input) && count < 4; i++) {
        if (utf8_decode(&d, input[i], &got[count]))
            count++;
    }
    check(count == 4 && memcmp(got, expected, sizeof(expected)) == 0, "utf8_decode");
}

/* Does every embedded font load, with its own glyph for the Turkish letters? */
static void test_fonts(void)
{
    const char *active = font_current()->name;
    for (size_t i = 0; font_name(i); i++) {
        bool ok = font_select(font_name(i));
        const uint32_t turkish[] = { 0x011F, 0x0131, 0x0130, 0x015F, 0x00E7, 0x00F6, 0x00FC };
        for (size_t k = 0; ok && k < sizeof(turkish) / sizeof(turkish[0]); k++)
            ok = font_has_glyph(turkish[k]);
        check(ok, font_name(i));
    }
    check(font_select(active), "switch back to the active font");
    check(!font_select("no-such-font") && font_current()->name == active,
          "an unknown font keeps the active font");
}

/* Allocated pages are distinct, aligned and zeroed; freeing restores the counter. */
static void test_pmm(void)
{
    enum { N = 64 };
    uint64_t pages[N], before = pmm_free_pages();
    bool ok = true;
    for (int i = 0; i < N; i++) {
        pages[i] = pmm_alloc();
        ok = ok && pages[i] && pages[i] % PAGE_SIZE == 0 && *(uint64_t *)pages[i] == 0;
        for (int j = 0; j < i; j++)
            ok = ok && pages[i] != pages[j];
    }
    check(ok && pmm_free_pages() == before - N, "pmm_alloc: distinct, aligned, zeroed");
    for (int i = 0; i < N; i++)
        pmm_free(pages[i]);
    check(pmm_free_pages() == before, "pmm_free restores the counter");
}

/* After mixed allocations and frees, merging neighbours must restore the heap. */
static void test_heap(void)
{
    size_t before = heap_free_bytes();
    void *p[8];
    for (int i = 0; i < 8; i++)
        p[i] = kmalloc(100 * (i + 1));
    bool ok = true;
    for (int i = 0; i < 8; i++)
        ok = ok && p[i] && (uintptr_t)p[i] % 16 == 0;
    check(ok, "kmalloc: 16-byte aligned");
    memset(p[3], 0xAB, 400);                    /* Must not damage the next block's header */
    for (int i = 0; i < 8; i += 2)              /* Even blocks first, then odd: holes appear */
        kfree(p[i]);
    for (int i = 1; i < 8; i += 2)
        kfree(p[i]);
    check(heap_free_bytes() == before, "kfree merges blocks");
    void *big = kmalloc(before - 64);
    check(big != NULL, "no fragmentation: a large block fits");
    kfree(big);
}

/* Permissions of the kernel address space, and a separate user address space. */
static void test_paging(void)
{
    uint64_t phys;
    int flags;
    check(!arch_translate(0, 0, &phys, &flags), "address 0 unmapped (NULL is caught)");
    check(arch_translate(0, (uint64_t)&selftest_run, &phys, &flags) &&
              (flags & MAP_EXEC) && !(flags & MAP_WRITE), "kernel code is read-only");
    check(arch_translate(0, (uint64_t)&passed, &phys, &flags) && (flags & MAP_WRITE) &&
              !(flags & MAP_USER) && !(flags & MAP_EXEC), "kernel data: writable, NX, not for programs");

    uint64_t before = pmm_free_pages();
    uint64_t space = arch_space_create();
    uint64_t page = pmm_alloc();
    bool ok = space && page && arch_map(space, USER_SPACE_BASE, page, MAP_USER | MAP_WRITE);
    check(ok && arch_translate(space, USER_SPACE_BASE, &phys, &flags) && phys == page &&
              (flags & MAP_USER), "user address space");
    check(!arch_translate(0, USER_SPACE_BASE, &phys, &flags), "address spaces are separate");
    arch_space_destroy(space);                  /* The page and the tables are given back */
    check(pmm_free_pages() == before, "an address space is freed completely");
}

void selftest_run(void)
{
    test_kprintf();
    test_string();
    test_utf8();
    test_fonts();
    test_pmm();
    test_heap();
    test_paging();
    kprintf("selftest: %d/%d passed\n", passed, passed + failed);
    if (failed)
        panic("selftest: %d tests failed", failed);
}
