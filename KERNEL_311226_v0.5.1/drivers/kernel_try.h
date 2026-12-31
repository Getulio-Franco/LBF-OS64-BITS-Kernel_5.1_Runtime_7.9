// kernel_try.h
#ifndef KERNEL_TRY_H
#define KERNEL_TRY_H

#include <stdint.h>
#include "idt.h"

typedef struct {
    uint64_t rsp;
    uint64_t rbp;
    uint64_t rip;
    uint64_t rbx;
    uint64_t r12;
    uint64_t r13;
    uint64_t r14;
    uint64_t r15;
    uint32_t active;      // 1 se estiver dentro de um K_TRY
    uint32_t last_error;  // Código da exceção IDT (ex: 14 para #PF)
    uint64_t rflags;      /* [NOVO] offset 72 — sizeof continua 80 */
} k_exception_frame_t;

/* [SMP] um contexto por CPU; definido em idt.c */
k_exception_frame_t* k_env(void);

/* returns_twice: o compilador precisa saber que ha um segundo retorno */
int k_setjmp(k_exception_frame_t* env) __attribute__((returns_twice));

/* Aninhavel: guarda o contexto externo e repoe-no nas duas saidas.
   PROIBIDO return/goto/break que salte para fora do bloco. */
#define K_TRY \
    { k_exception_frame_t* kx_ = k_env(); \
      k_exception_frame_t kx_prev_ = *kx_; \
      if (k_setjmp(kx_) == 0) { \
          kx_->active = 1;

#define K_EXCEPT \
          *kx_ = kx_prev_; \
      } else { \
          uint32_t kx_err_ = kx_->last_error; \
          *kx_ = kx_prev_; \
          kx_->last_error = kx_err_;

#define K_END_TRY } }

#endif
