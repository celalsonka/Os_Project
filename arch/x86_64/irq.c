/*
 * irq.c — Donanım kesmeleri: 8259 PIC ve 8253/8254 PIT zamanlayıcısı.
 *
 * PIC (Programmable Interrupt Controller) cihazlardan gelen 16 kesme hattını (IRQ 0-15)
 * işlemciye iletir. Açılışta IRQ 0-7'yi vektör 8-15'e eşler; bunlar işlemci istisnalarıyla
 * çakıştığı için IRQ'ları 32-47'ye taşıyoruz. Her kesmeden sonra PIC'e "bitti" (EOI)
 * denmezse o hattan bir daha kesme gelmez.
 * PIT, 1193182 Hz'lik bir saati bölerek düzenli kesme (IRQ 0) üretir: zamanın kaynağı.
 * Kaynak: OSDev "8259 PIC", "Programmable Interval Timer".
 */
#include "arch.h"
#include "x86_64.h"

#define PIC1_CMD   0x20
#define PIC1_DATA  0x21
#define PIC2_CMD   0xA0
#define PIC2_DATA  0xA1
#define PIC_EOI    0x20
#define PIC_READ_ISR 0x0B           /* OCW3: "şu an hizmette olan" kesmeleri oku */
#define ICW1_INIT  0x11             /* Başlat, ICW4 gelecek */
#define ICW4_8086  0x01

#define IRQ_TIMER    0
#define IRQ_KEYBOARD 1
#define IRQ_CASCADE  2              /* İkinci PIC birinciye bu hattan bağlı */
#define IRQ_SPURIOUS_MASTER 7
#define IRQ_SPURIOUS_SLAVE  15

#define PIT_CHANNEL0 0x40
#define PIT_COMMAND  0x43
#define PIT_RATE_GENERATOR 0x34     /* Kanal 0, düşük+yüksek bayt, mod 2 (periyodik) */
#define PIT_BASE_HZ  1193182

void irq_init(void)
{
    /* Başlatma dizisi: ICW1 başlat, ICW2 vektör tabanı, ICW3 bağlantı, ICW4 mod. */
    outb(PIC1_CMD, ICW1_INIT);
    io_wait();
    outb(PIC2_CMD, ICW1_INIT);
    io_wait();
    outb(PIC1_DATA, 32);            /* IRQ 0-7  -> vektör 32-39 */
    io_wait();
    outb(PIC2_DATA, 40);            /* IRQ 8-15 -> vektör 40-47 */
    io_wait();
    outb(PIC1_DATA, 1 << IRQ_CASCADE);
    io_wait();
    outb(PIC2_DATA, IRQ_CASCADE);
    io_wait();
    outb(PIC1_DATA, ICW4_8086);
    io_wait();
    outb(PIC2_DATA, ICW4_8086);
    io_wait();

    /* Maske: 1 = kapalı. Yalnızca zamanlayıcı ve klavye açık. */
    outb(PIC1_DATA, (uint8_t)~((1 << IRQ_TIMER) | (1 << IRQ_KEYBOARD)));
    outb(PIC2_DATA, 0xFF);

    uint16_t divisor = PIT_BASE_HZ / TIMER_HZ;
    outb(PIT_COMMAND, PIT_RATE_GENERATOR);
    outb(PIT_CHANNEL0, divisor & 0xFF);
    outb(PIT_CHANNEL0, divisor >> 8);
}

/* Sahte kesme: PIC hattı bırakılan bir kesmeyi IRQ 7/15 olarak bildirebilir. Gerçekten
 * hizmette mi diye ISR yazmacına bakılır; sahteyse o PIC'e EOI gönderilmez. */
static bool is_spurious(int irq)
{
    if (irq == IRQ_SPURIOUS_MASTER) {
        outb(PIC1_CMD, PIC_READ_ISR);
        return !(inb(PIC1_CMD) & 0x80);
    }
    if (irq == IRQ_SPURIOUS_SLAVE) {
        outb(PIC2_CMD, PIC_READ_ISR);
        if (!(inb(PIC2_CMD) & 0x80)) {
            outb(PIC1_CMD, PIC_EOI);    /* Birinci PIC kesmeyi gerçekten iletti */
            return true;
        }
    }
    return false;
}

void irq_handle(int irq)
{
    if (is_spurious(irq))
        return;
    /* EOI en başta: zamanlayıcı başka bir göreve geçebilir ve buraya uzun süre dönmeyebilir.
     * Kesmeler işleyici boyunca kapalı olduğundan iç içe kesme oluşmaz. */
    if (irq >= 8)
        outb(PIC2_CMD, PIC_EOI);
    outb(PIC1_CMD, PIC_EOI);

    if (irq == IRQ_TIMER)
        kernel_timer_tick();
    else if (irq == IRQ_KEYBOARD)
        keyboard_irq();
}
