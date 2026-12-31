/* ============================================================================
   SMP_WORK - paralelismo simples: o BSP divide, os APs ajudam
   fn roda em varios CPUs ao mesmo tempo, com o CR3 do kernel:
     - so enderecos do kernel (nunca ponteiros de um app ring 3)
     - so calculo e memoria: sem drivers, video por funcao, FAT32 ou kmalloc
     - cada fatia [ini, fim) escreve apenas na sua parte
============================================================================ */
#ifndef LBF_SMP_WORK_H
#define LBF_SMP_WORK_H
#include <stdint.h>

typedef void (*smp_work_fn)(void* arg, uint64_t ini, uint64_t fim);

/* cria um worker por AP e a tarefa de benchmark (depois do scheduler_init) */
void smp_work_start(uint64_t k_cr3);

/* executa fn sobre [0, n). Devolve 0 quando todas as fatias terminam.
   Devolve -1 se um AP nao terminar em cerca de 5 s (TSC): nesse caso NAO
   libertar o buffer, porque o AP ainda pode escrever nele. */
int smp_parallel_for(smp_work_fn fn, void* arg, uint64_t n);
#endif
