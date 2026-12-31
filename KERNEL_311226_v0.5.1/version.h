/**
 * ============================================================================
 * VERSION.H — IDENTIDADE DA BUILD
 * ============================================================================
 * UNICO sitio onde se muda a versao. Todos os modulos que imprimem
 * versao incluem este ficheiro.
 *
 * REGRA: ao fechar uma versao, mudar SO aqui e recompilar tudo.
 * ============================================================================
 */
#ifndef VERSION_H
#define VERSION_H

#define OS_NOME        "LBF-OS 64"
#define OS_KERNEL_VER  "5.0"
#define OS_RUNTIME_VER "7.9"
#define OS_BUILD_DATA  "2026-12-30"
#define OS_BUILD_TAG   "SMP-RAMALTA"

/* String unica para logs e splash. Concatenada em tempo de compilacao. */
#define OS_BUILD_STR   OS_NOME " | K" OS_KERNEL_VER " | R" OS_RUNTIME_VER \
                       " | " OS_BUILD_DATA " | " OS_BUILD_TAG

#endif
