/**
 * ============================================================================
 * GDT + TSS POR CPU — implementacao
 * ============================================================================
 */
#include "gdt.h"
#include "util/string.h"
#include "drivers/video.h"
#include "drivers/smp.h"

gdt_entry_t gdt_entries[GDT_ENTRIES] __attribute__((aligned(16)));
gdt_ptr_t   gdt_ptr;
tss_t       g_cpu_tss[GDT_MAX_CPUS]  __attribute__((aligned(16)));

/* 0 = todo o tss_set_stack escreve no CPU0 (comportamento antigo).
   1 = escreve no TSS do CPU que chama. Ligado por smp_init(). */
static volatile int g_tss_multicpu = 0;

static void gdt_set_gate(int32_t num, uint32_t base, uint32_t limit,
                         uint8_t access, uint8_t gran) {
    gdt_entries[num].base_low    = (base & 0xFFFF);
    gdt_entries[num].base_middle = (base >> 16) & 0xFF;
    gdt_entries[num].base_high   = (base >> 24) & 0xFF;
    gdt_entries[num].limit_low   = (limit & 0xFFFF);
    gdt_entries[num].granularity = (limit >> 16) & 0x0F;
    gdt_entries[num].granularity |= gran & 0xF0;
    gdt_entries[num].access      = access;
}

static void install_tss_desc(int cpu) {
    uint64_t base  = (uint64_t)&g_cpu_tss[cpu];
    uint32_t limit = sizeof(tss_t) - 1;
    int slot = 5 + cpu*2;

    tss_descriptor_t* d = (tss_descriptor_t*)&gdt_entries[slot];
    d->limit_low    = (limit & 0xFFFF);
    d->base_low     = (base & 0xFFFF);
    d->base_middle  = (base >> 16) & 0xFF;
    d->access       = 0x89;      /* present, ring0, TSS 64-bit disponivel */
    d->granularity  = (limit >> 16) & 0x0F;
    d->base_high    = (base >> 24) & 0xFF;
    d->base_highest = (uint32_t)(base >> 32);
    d->reserved     = 0;
}

void install_tss(void) {
    uint64_t boot_rsp = get_rsp();
    for (int i = 0; i < GDT_MAX_CPUS; i++) {
        memset(&g_cpu_tss[i], 0, sizeof(tss_t));
        /* placeholder: o BSP substitui no primeiro schedule,
           o AP substitui em smp_ap_main antes de estacionar */
        g_cpu_tss[i].rsp0        = boot_rsp;
        g_cpu_tss[i].iopb_offset = sizeof(tss_t);
        install_tss_desc(i);
    }
}

void tss_enable_smp(void) { g_tss_multicpu = 1; }

static int tss_cpu_actual(void) {
    if (!g_tss_multicpu) return 0;
    int c = smp_cpu_index();
    if (c < 0 || c >= GDT_MAX_CPUS) return 0;
    return c;
}

void tss_set_stack(uint64_t stack) {
    if (stack == 0) {
        vga_print_string("ERRO: TSS RSP0 SET TO ZERO!", 0, 0);
        return;
    }
    g_cpu_tss[tss_cpu_actual()].rsp0 = stack;
}

/* Variante explicita: usada pelo AP no arranque, quando o indice
   deduzido ainda pode ser o do BSP. */
void tss_set_stack_cpu(int cpu, uint64_t stack) {
    if (cpu < 0 || cpu >= GDT_MAX_CPUS || stack == 0) return;
    g_cpu_tss[cpu].rsp0 = stack;
}

void tss_load_cpu(int cpu) {
    if (cpu < 0 || cpu >= GDT_MAX_CPUS) return;
    uint16_t sel = (uint16_t)GDT_TSS_SEL(cpu);
    __asm__ volatile("ltr %w0" :: "r"(sel) : "memory");
}

uint64_t tss_get_rsp0(int cpu) {
    if (cpu < 0 || cpu >= GDT_MAX_CPUS) return 0;
    return g_cpu_tss[cpu].rsp0;
}

void gdt_init(void) {
    gdt_ptr.limit = (sizeof(gdt_entry_t) * GDT_ENTRIES) - 1;
    gdt_ptr.base  = (uint64_t)&gdt_entries;

    memset(gdt_entries, 0, sizeof(gdt_entries));

    gdt_set_gate(0, 0, 0,       0,    0);      /* 0x00 null        */
    gdt_set_gate(1, 0, 0xFFFFF, 0x9A, 0xAF);   /* 0x08 kernel code */
    gdt_set_gate(2, 0, 0xFFFFF, 0x92, 0xCF);   /* 0x10 kernel data */
    gdt_set_gate(3, 0, 0xFFFFF, 0xFA, 0xAF);   /* 0x18 user code   */
    gdt_set_gate(4, 0, 0xFFFFF, 0xF2, 0xCF);   /* 0x20 user data   */

    install_tss();
    gdt_flush(&gdt_ptr);
}
