/* ============================================================================
   SMP_SCHED - ponte entre os stubs ASM e o escalonador
   
   Este header so' DECLARA. As definicoes e as variaveis static vivem
   em smp_sched.c — coloca-las aqui causa "undeclared" e "redefinition".
============================================================================ */
#ifndef LBF_SMP_SCHED_H
#define LBF_SMP_SCHED_H

#include <stdint.h>

/* 1 = o reaper adia a libertacao enquanto algum CPU esta entre
   schedule() e sched_switch_done(). Deixar a 0 ate' confirmar que
   TODOS os caminhos ASM que consomem o RSP de schedule() chamam
   sched_switch_done. */
#define SCHED_REAP_GUARD  0

/* Chamado pelo C (schedule) ANTES de devolver o novo RSP. */
void sched_switch_begin(void);

/* Chamado pelo ASM DEPOIS de "mov rsp, rax", ja' na pilha nova. */
void sched_switch_done(void);

/* Definido em proc.c: larga a referencia 'g_prev' deste CPU. */
void sched_prev_retire(int cpu);

/* 1 se algum CPU esta a meio de uma troca de pilha. */
int  sched_switch_in_flight(void);

/* Trocas de contexto por CPU (diagnostico). */
uint64_t sched_switches(int cpu);

/* Quantas syscalls chegaram num CPU que nao o BSP (deve ser 0). */
uint32_t smp_syscall_off_bsp(void);

/* Porta das syscalls: mesma assinatura de syscall_handler. */
uint64_t smp_syscall(uint64_t num, uint64_t a1, uint64_t a2,
                     uint64_t a3, uint64_t a4, uint64_t a5);

#endif /* LBF_SMP_SCHED_H */
