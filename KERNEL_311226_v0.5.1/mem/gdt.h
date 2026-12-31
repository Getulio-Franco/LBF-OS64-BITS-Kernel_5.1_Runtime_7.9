/**
 * ============================================================================
 * GDT + TSS POR CPU
 * LBF-OS64
   
 * [SMP] Cada CPU precisa do SEU TSS. O RSP0 é lido pelo hardware quando
 * uma interrupção chega em Ring 3. Com um TSS único, dois CPUs em Ring 3
 * carregavam o mesmo RSP0 e escreviam na mesma pilha de kernel.
 * Não há spinlock que resolva: é o hardware a ler o mesmo descritor.
   
 * LAYOUT (compatível com o anterior — os selectores não mudam)
 *   0x00 null | 0x08 kcode | 0x10 kdata | 0x18 ucode | 0x20 udata
 *   0x28 TSS CPU0 (16 bytes, slots 5-6)
 *   0x38 TSS CPU1 (slots 7-8)
 *   0x48 TSS CPU2 ... etc.
   
 * O gdt_flush.asm continua a fazer ltr 0x28 — que é o TSS do BSP.
 * Os APs carregam o seu próprio selector via tss_load_cpu().
 * ============================================================================
 */
#ifndef GDT_H
#define GDT_H

#include <stdint.h>

#define GDT_MAX_CPUS     16
#define GDT_TSS_BASE     0x28
#define GDT_TSS_STRIDE   0x10
#define GDT_TSS_SEL(i)   (GDT_TSS_BASE + (i)*GDT_TSS_STRIDE)
#define GDT_ENTRIES      (5 + 2*GDT_MAX_CPUS)

struct gdt_entry_struct {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_middle;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} __attribute__((packed));
typedef struct gdt_entry_struct gdt_entry_t;

struct tss_descriptor_struct {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_middle;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
    uint32_t base_highest;
    uint32_t reserved;
} __attribute__((packed));
typedef struct tss_descriptor_struct tss_descriptor_t;

struct gdt_ptr_struct {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));
typedef struct gdt_ptr_struct gdt_ptr_t;

struct tss_struct {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iopb_offset;
} __attribute__((packed));
typedef struct tss_struct tss_t;

extern void     gdt_flush(gdt_ptr_t* gdt_ptr_addr);
extern void     enter_user_mode(uint64_t entry_point, uint64_t user_stack);
extern uint64_t get_rsp(void);

void gdt_init(void);
void install_tss(void);
void tss_set_stack(uint64_t stack);

/* ---- SMP ---- */
void tss_enable_smp(void);          /* passa a escrever no TSS do CPU actual */
void tss_load_cpu(int cpu);         /* ltr com o selector deste CPU */
uint64_t tss_get_rsp0(int cpu);     /* diagnostico */
void tss_set_stack_cpu(int cpu, uint64_t stack);   /* variante explicita */

#endif
