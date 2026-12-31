/* ============================================================================
   KLOCK — implementacao
============================================================================ */
#include "spinlock.h"

void klock_init(klock_t* l){
    if(!l) return;
    l->locked     = 0;
    l->owner_apic = 0xFFFFFFFFu;
    l->count      = 0;
    klock_mb();
}

int klock_tryacquire(klock_t* l){
    if(!l) return 0;
    if(klock_xchg32(&l->locked, 1u) != 0u) return 0;
    klock_barrier();
    l->count++;
    return 1;
}

void klock_acquire(klock_t* l){
    if(!l) return;
    for(;;){
        if(klock_xchg32(&l->locked, 1u) == 0u) break;
        while(l->locked) klock_relax();
    }
    klock_barrier();
    l->count++;
}

void klock_release(klock_t* l){
    if(!l) return;
    klock_barrier();
    __atomic_store_n(&l->locked, 0u, __ATOMIC_RELEASE);
}

uint64_t klock_acquire_irqsave(klock_t* l){
    uint64_t f = klock_irq_save();
    klock_acquire(l);
    return f;
}

void klock_release_irqrestore(klock_t* l, uint64_t flags){
    klock_release(l);
    klock_irq_restore(flags);
}
