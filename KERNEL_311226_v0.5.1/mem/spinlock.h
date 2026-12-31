/* ============================================================================
   KLOCK — spinlock IRQ-safe para SMP
   LBF-OS64
   
   NAMESPACE PROPRIO
   O kernel ja tem util/sync.h com spinlock_t/spin_lock (lock do FAT32,
   test-and-set simples, sem irqsave). Este modulo NAO o substitui.
   Tudo aqui usa o prefixo klock_ para poder coexistir no mesmo .c.
   
   TTAS (test-and-test-and-set)
   O xchg atomico so corre quando o lock parece livre. Enquanto esta
   tomado, o ciclo interno apenas LE — mantem a linha de cache em
   Shared e evita o trafego de invalidacoes de um TAS puro.
   
   REGRA 1 — irqsave quando o handler pode tomar o lock
   Se um handler de interrupcao interromper o detentor e tentar o mesmo
   lock, ha deadlock imediato. irqsave custa um pushfq/popfq e elimina
   a classe inteira.
   
   REGRA 2 — ordem de aquisicao
     heap  ->  pmm  ->  vmm
   O proc_lock e' FOLHA: nunca chamar heap/pmm/vmm com ele tomado.
   O lock do FAT32 (util/sync.h) fica fora desta cadeia: nao tomar
   nenhum dos dois tendo o outro.
============================================================================ */
#ifndef LBF_KLOCK_H
#define LBF_KLOCK_H

#include <stdint.h>

typedef struct {
    volatile uint32_t locked;
    uint32_t          owner_apic;   /* diagnostico */
    uint64_t          count;        /* aquisicoes */
} klock_t;

#define KLOCK_INIT { 0u, 0xFFFFFFFFu, 0ull }

void klock_init(klock_t* l);
void klock_acquire(klock_t* l);
int  klock_tryacquire(klock_t* l);
void klock_release(klock_t* l);

uint64_t klock_acquire_irqsave(klock_t* l);
void     klock_release_irqrestore(klock_t* l, uint64_t flags);

/* ---------------------------------------------------------------------------
   INLINE — caminho quente
--------------------------------------------------------------------------- */
static inline void klock_relax(void){
    __asm__ volatile("pause");
}
static inline void klock_mb(void){
    __asm__ volatile("mfence" ::: "memory");
}
static inline void klock_barrier(void){
    __asm__ volatile("" ::: "memory");
}

static inline uint64_t klock_irq_save(void){
    uint64_t f;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(f) :: "memory");
    return f;
}
static inline void klock_irq_restore(uint64_t f){
    __asm__ volatile("push %0; popfq" :: "r"(f) : "memory", "cc");
}

static inline uint32_t klock_xchg32(volatile uint32_t* p, uint32_t v){
    __asm__ volatile("xchgl %0, %1"
                     : "=r"(v), "+m"(*p)
                     : "0"(v)
                     : "memory");
    return v;
}

static inline uint32_t klock_atomic_add32(volatile uint32_t* p, uint32_t v){
    return __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST);
}
static inline uint32_t klock_atomic_sub32(volatile uint32_t* p, uint32_t v){
    return __atomic_sub_fetch(p, v, __ATOMIC_SEQ_CST);
}
static inline uint32_t klock_atomic_load32(volatile uint32_t* p){
    return __atomic_load_n(p, __ATOMIC_SEQ_CST);
}
static inline void klock_atomic_store32(volatile uint32_t* p, uint32_t v){
    __atomic_store_n(p, v, __ATOMIC_SEQ_CST);
}
static inline int klock_cas32(volatile uint32_t* p, uint32_t esp, uint32_t novo){
    return __atomic_compare_exchange_n(p, &esp, novo, 0,
                                       __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
static inline uint64_t klock_atomic_add64(volatile uint64_t* p, uint64_t v){
    return __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST);
}

static inline uint64_t klock_tsc(void){
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

#endif /* LBF_KLOCK_H */
