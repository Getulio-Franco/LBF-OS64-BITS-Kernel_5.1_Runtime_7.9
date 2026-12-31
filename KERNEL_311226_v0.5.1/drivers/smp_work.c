/* SMP_WORK - implementacao */
#include "drivers/smp_work.h"
#include "drivers/smp.h"
#include "drivers/apic.h"
#include "drivers/proc.h"
#include "mem/heap.h"
#include "mem/spinlock.h"

extern void kdebug_print(const char* s);

#define VEC_ACORDAR 0xF1

static smp_work_fn       g_fn;
static void*             g_arg;
static uint64_t          g_ini[SMP_MAX_CPUS], g_fim[SMP_MAX_CPUS];
static volatile uint32_t g_ready[SMP_MAX_CPUS];
static volatile uint32_t g_gen = 0;       /* muda a cada trabalho */
static volatile uint32_t g_pend = 0;      /* fatias por terminar  */
static volatile uint32_t g_busy = 0;      /* um trabalho de cada vez */
/* diagnostico por CPU: 1 = viu o trabalho, 2 = terminou a fatia */
static volatile uint32_t g_etapa[SMP_MAX_CPUS];

static void num(uint64_t x);

__attribute__((force_align_arg_pointer))
static void worker_task(void) {
    int me = smp_cpu_index();
    uint32_t visto = __atomic_load_n(&g_gen, __ATOMIC_ACQUIRE);
    __atomic_store_n(&g_ready[me], 1u, __ATOMIC_RELEASE);

    for (;;) {
        /* cli + teste + sti;hlt: o IPI nao se perde entre o teste e o hlt */
        __asm__ volatile("cli");
        uint32_t gen = __atomic_load_n(&g_gen, __ATOMIC_ACQUIRE);
        if (gen == visto) {
            __asm__ volatile("sti; hlt");
            continue;
        }
        __asm__ volatile("sti");
        visto = gen;
        if (g_fim[me] > g_ini[me]) {
            g_etapa[me] = 1;
            g_fn(g_arg, g_ini[me], g_fim[me]);
            g_etapa[me] = 2;
            __atomic_sub_fetch(&g_pend, 1u, __ATOMIC_RELEASE);
        }
    }
}

int smp_parallel_for(smp_work_fn fn, void* arg, uint64_t n) {
    if (!fn || n == 0) return 0;

    /* ocupado: faz tudo aqui, sem esperar */
    if (__atomic_exchange_n(&g_busy, 1u, __ATOMIC_ACQUIRE)) {
        fn(arg, 0, n);
        return 0;
    }

    int me = smp_cpu_index();
    int cpus[SMP_MAX_CPUS];
    uint32_t k = 0;
    for (int c = 0; c < SMP_MAX_CPUS; c++) {
        g_ini[c] = g_fim[c] = 0;
        g_etapa[c] = 0;
        if (c != me && __atomic_load_n(&g_ready[c], __ATOMIC_ACQUIRE))
            cpus[k++] = c;
    }

    uint64_t fatia = n / (k + 1);
    if (fatia == 0) k = 0;                /* pequeno demais para dividir */

    g_fn = fn;
    g_arg = arg;
    for (uint32_t i = 0; i < k; i++) {
        g_ini[cpus[i]] = fatia * (i + 1);
        g_fim[cpus[i]] = (i + 1 == k) ? n : fatia * (i + 2);
    }
    __atomic_store_n(&g_pend, k, __ATOMIC_RELEASE);
    __atomic_add_fetch(&g_gen, 1u, __ATOMIC_RELEASE);

    for (uint32_t i = 0; i < k; i++) {
        uint64_t f = klock_irq_save();    /* ICR hi/lo sem interrupcao */
        lapic_send_fixed((uint8_t)smp_percpu(cpus[i])->apic_id, VEC_ACORDAR);
        klock_irq_restore(f);
    }

    fn(arg, 0, k ? fatia : n);            /* a primeira fatia e' nossa */

    uint64_t t0 = klock_tsc();
    while (__atomic_load_n(&g_pend, __ATOMIC_ACQUIRE)) {
        if (klock_tsc() - t0 > 15000000000ull) {   /* ~5 s a 3 GHz */
            kdebug_print("[SMPWORK] TIMEOUT, fatias por terminar=");
            num(g_pend); kdebug_print("\n");
            for (uint32_t i = 0; i < k; i++) {
                int c = cpus[i];
                kdebug_print("  CPU ");    num((uint64_t)c);
                kdebug_print(" etapa=");   num(g_etapa[c]);
                kdebug_print(" ticks=");   num(apic_ticks(c));
                kdebug_print("\n");
            }
            return -1;            /* g_busy fica 1: daqui em diante e' serial */
        }
        klock_relax();
    }
    __atomic_store_n(&g_busy, 0u, __ATOMIC_RELEASE);
    return 0;
}

/* ---------------------------------------------------------------------------
   BENCHMARK
--------------------------------------------------------------------------- */
#define BENCH_N (256u * 1024u)            /* 1 MB */

static void bench_calculo(void* arg, uint64_t ini, uint64_t fim) {
    uint32_t* v = (uint32_t*)arg;
    for (uint64_t i = ini; i < fim; i++) {
        uint32_t x = (uint32_t)i + 1u;
        for (int r = 0; r < 32; r++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; }
        v[i] = x;
    }
}

static void bench_preencher(void* arg, uint64_t ini, uint64_t fim) {
    volatile uint32_t* v = (volatile uint32_t*)arg;
    for (int r = 0; r < 8; r++)
        for (uint64_t i = ini; i < fim; i++) v[i] = 0x00336699u;
}

static void num(uint64_t x) {
    char b[24];
    int i = 23;
    b[i] = 0;
    do { b[--i] = (char)('0' + x % 10); x /= 10; } while (x);
    kdebug_print(&b[i]);
}

static uint64_t soma(const uint32_t* v) {
    uint64_t s = 0;
    for (uint64_t i = 0; i < BENCH_N; i++) s = s * 31 + v[i];
    return s;
}

/* mede sem interrupcoes: nenhuma outra tarefa do BSP entra no meio */
static int medir(const char* nome, smp_work_fn fn, uint32_t* v) {
    kdebug_print("[SMPWORK] "); kdebug_print(nome); kdebug_print(": serial...\n");
    uint64_t f = klock_irq_save();
    fn(v, 0, BENCH_N);                    /* aquece */
    uint64_t t0 = klock_tsc();
    fn(v, 0, BENCH_N);
    uint64_t t1 = klock_tsc();
    klock_irq_restore(f);

    uint64_t esperado = soma(v);
    for (uint64_t i = 0; i < BENCH_N; i++) v[i] = 0;

    kdebug_print("[SMPWORK] "); kdebug_print(nome); kdebug_print(": paralelo...\n");
    f = klock_irq_save();
    uint64_t t2 = klock_tsc();
    int r = smp_parallel_for(fn, v, BENCH_N);
    uint64_t t3 = klock_tsc();
    klock_irq_restore(f);
    if (r != 0) return r;

    uint64_t um = t1 - t0, varios = (t3 - t2) ? (t3 - t2) : 1;
    uint64_t x10 = um * 10 / varios;
    kdebug_print("[SMPWORK] "); kdebug_print(nome);
    kdebug_print(": 1 CPU=");   num(um / 1000);
    kdebug_print("k  paralelo="); num(varios / 1000);
    kdebug_print("k  ganho=");  num(x10 / 10); kdebug_print("."); num(x10 % 10);
    kdebug_print(soma(v) == esperado ? "x  resultado OK\n" : "x  RESULTADO ERRADO\n");
    return 0;
}

__attribute__((force_align_arg_pointer))
static void bench_task(void) {
    sys_sleep(5000);                      /* deixa o arranque assentar */
    uint32_t* v = (uint32_t*)kmalloc(BENCH_N * sizeof(uint32_t));
    if (!v) {
        kdebug_print("[SMPWORK] sem memoria para o teste\n");
    } else {
        uint32_t ap = 0;
        for (int c = 0; c < SMP_MAX_CPUS; c++) ap += g_ready[c];
        kdebug_print("[SMPWORK] workers prontos: "); num(ap); kdebug_print("\n");
        if (medir("calculo ", bench_calculo, v) == 0 &&
            medir("preencher", bench_preencher, v) == 0)
            kfree(v);
    }
    terminate_current_process();
}

void smp_work_start(uint64_t k_cr3) {
    for (int c = 1; c < smp_online_count(); c++)
        create_process_on(c, worker_task, RING0, "SMP_Worker", k_cr3);
   // create_process(bench_task, RING0, "SMP_Bench", k_cr3); - Comentado 301226
}
