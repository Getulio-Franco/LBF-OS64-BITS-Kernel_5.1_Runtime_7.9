/* ============================================================================
   APIC — Local APIC (por CPU) + I/O APIC (partilhado) + ACPI/MADT
   LBF-OS64
   
   ETAPA A: descoberta e inicializacao. NAO acorda CPUs.
   
   IMPORTANTE — ROTAS DE INTERRUPCAO
   ioapic_init() DESCOBRE e MASCARA todas as linhas. Nao roteia nada.
   O teu teclado/disco/audio continuam a usar o PIC 8259 e os vectores
   que a idt.c ja registou. Mudar para o I/O APIC e um passo separado:
   exige reescrever as entradas da IDT e os EOIs dos handlers.
   
   Se roteares agora, o teclado morre.
============================================================================ */
#ifndef LBF_APIC_H
#define LBF_APIC_H

#include <stdint.h>

#define APIC_MAX_CPUS     32
#define APIC_MAX_IOAPIC    4
#define APIC_MAX_OVERRIDE 24

/* --- vectores reservados para SMP (nao colidem com os do PIC 32..47) --- */
#define APIC_VEC_SPURIOUS   0xFF
#define APIC_VEC_TIMER      0xF0
#define APIC_VEC_IPI_PARK   0xF1
#define APIC_VEC_TLB_SHOOT  0xF2

/* --- delivery modes do ICR --- */
#define APIC_DM_FIXED       0x000
#define APIC_DM_LOWEST      0x100
#define APIC_DM_SMI         0x200
#define APIC_DM_NMI         0x400
#define APIC_DM_INIT        0x500
#define APIC_DM_STARTUP     0x600

typedef struct {
    uint8_t  apic_id;
    uint8_t  acpi_uid;
    uint32_t flags;
    int      enabled;      /* bit0 das flags do MADT */
    int      is_bsp;
} apic_cpu_t;

typedef struct {
    uint8_t  id;
    uint64_t phys;
    uint32_t gsi_base;
    uint32_t max_redir;
} apic_ioapic_t;

typedef struct {
    uint8_t  source_irq;
    uint32_t gsi;
    uint16_t flags;
} apic_override_t;

/* ---------------------------------------------------------------------------
   ACPI / MADT
--------------------------------------------------------------------------- */
int  apic_acpi_init(void);            /* 1 = MADT lido com sucesso */
int  apic_cpu_count(void);            /* CPUs habilitados no MADT */
const apic_cpu_t* apic_cpu(int i);
int  apic_bsp_index(void);
int  apic_ioapic_count(void);
const apic_ioapic_t* apic_ioapic(int i);
const apic_override_t* apic_override(int i);
int  apic_override_count(void);
uint64_t apic_lapic_phys(void);
void apic_dump(void);

/* ---------------------------------------------------------------------------
   LOCAL APIC
--------------------------------------------------------------------------- */
int      lapic_init(void);            /* BSP: MSR + MMIO + spurious + LVT mask */
int      lapic_enable_ap(void);       /* AP: mesmo, sem tocar em globais */
uint32_t lapic_id(void);
void     lapic_eoi(void);
uint32_t lapic_read(uint32_t reg);
void     lapic_write(uint32_t reg, uint32_t val);

int  lapic_ipi_idle(uint32_t timeout_us);
void lapic_send_init(uint8_t apic_id);
void lapic_send_startup(uint8_t apic_id, uint8_t vector);
void lapic_send_fixed(uint8_t apic_id, uint8_t vector);

void lapic_timer_start(uint32_t hz, uint8_t vector);
void lapic_timer_stop(void);

/* ---------------------------------------------------------------------------
   I/O APIC — descoberta e mascara. Routing fica para depois.
--------------------------------------------------------------------------- */
int  ioapic_init(void);
void ioapic_mask_all(void);
void ioapic_route(uint8_t ioapic_idx, uint8_t irq, uint8_t vector,
                  uint8_t dest_apic, int active_low, int level);

/* ---- handlers dos vectores APIC (ligados na IDT) ---- */
uint64_t apic_timer_handler(void* frame);   /* devolve o RSP a usar */
void     apic_ipi_handler(void);
uint64_t apic_ticks(int cpu);
uint64_t apic_ipi_count(int cpu);

/* Hook do escalonador. NULL = o tick so' conta.
   Em passo 5 o proc.c instala aqui a sua funcao de troca. */
void apic_set_tick_hook(uint64_t (*fn)(uint64_t rsp));

#endif /* LBF_APIC_H */
