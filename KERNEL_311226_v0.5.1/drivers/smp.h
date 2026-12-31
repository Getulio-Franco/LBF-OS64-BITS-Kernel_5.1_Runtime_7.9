#ifndef LBF_SMP_H
#define LBF_SMP_H

#include <stdint.h>
#include "../mem/spinlock.h"

#define SMP_MAX_CPUS       16
#define SMP_AP_STACK_SIZE  8192

/* Mantemos o locktest desativado por macro, mas a estrutura fica igual */
#define SMP_LOCKTEST   0   

#define SMP_TRAMP_PHYS     0x6000u
#define SMP_TRAMP_VECTOR   (SMP_TRAMP_PHYS >> 12)

typedef struct {
    volatile uint32_t started;
    volatile uint32_t parked;
    volatile uint32_t apic_id;
    volatile uint64_t tsc_at_start;
    volatile uint64_t heartbeats;

    uint32_t cpu_index;
    uint64_t stack_top;

    void*       current;
    void*       runqueue;
    klock_t     lock;
    uint64_t    ticks;
} smp_percpu_t; /* REMOVIDO aligned(64) para evitar mudar o layout de memória agora */

int  smp_init(void);
int  smp_start_aps(void);
int  smp_cpu_count(void);
int  smp_online_count(void);
int  smp_cpu_index(void);
int  smp_is_bsp(void);
smp_percpu_t* smp_percpu(int idx);
smp_percpu_t* smp_this(void);
void smp_ap_main(uint32_t cpu_index);
void smp_dump(void);
void smp_set_bsp_fast(int on);
int  smp_ipi_selftest(void);

#endif
