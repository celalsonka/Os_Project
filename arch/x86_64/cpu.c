/*
 * cpu.c — İşlemci başlatma, kesme bayrağı ve görev yığını hazırlığı.
 */
#include "arch.h"
#include "x86_64.h"

#define RFLAGS_IF (1 << 9)              /* Kesmeler açık bayrağı */

void arch_init(void)
{
    gdt_init();
    idt_init();
    irq_init();
    keyboard_init();
}

void arch_enable_interrupts(void)
{
    __asm__ volatile("sti");
}

uint64_t arch_irq_save(void)
{
    uint64_t rflags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(rflags) : : "memory");
    return rflags;
}

void arch_irq_restore(uint64_t state)
{
    if (state & RFLAGS_IF)
        __asm__ volatile("sti" : : : "memory");
}

/* "sti; hlt" birlikte: sti bir sonraki komut bitene kadar kesmeyi geciktirir, bu yüzden
 * kesme sti ile hlt arasına kaçıp uyandırma kaybolmaz. */
void arch_wait_for_interrupt(void)
{
    __asm__ volatile("sti; hlt" : : : "memory");
}

/* Yeni görevin yığını, arch_context_switch'in ilk kez "geri yüklediği" bir çerçeveyle
 * hazırlanır: 6 sıfır yazmaç ve dönüş adresi olarak entry. En üstteki sahte dönüş adresi
 * entry'ye girerken yığını C çağrı kuralının beklediği hizaya (RSP % 16 == 8) getirir. */
uint64_t arch_stack_init(uint64_t stack_top, void (*entry)(void))
{
    uint64_t *sp = (uint64_t *)(stack_top & ~0xFULL);
    *--sp = 0;                          /* entry'nin "dönüş adresi" (hiç dönmez) */
    *--sp = (uint64_t)entry;            /* arch_context_switch'in ret'i buraya gider */
    for (int i = 0; i < 6; i++)         /* rbp, rbx, r12, r13, r14, r15 */
        *--sp = 0;
    return (uint64_t)sp;
}
