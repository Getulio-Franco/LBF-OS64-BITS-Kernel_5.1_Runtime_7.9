/**
 * ============================================================================
 * FAT32 COPY / MOVE - HEADER (v5.3)
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * NOVIDADE v5.3: NORMALIZACAO DE CAMINHOS COM PREFIXO DE UNIDADE
 * ---------------------------------------------------------------------------
 * Os logs provaram que D:->C: saia com NOT_FOUND entre XC-2 e XC-3:
 *
 *   [XC-1] dev_src=1 dev_dst=0
 *   [XC-2] SRC spc=64 DST spc=1
 *   [R] saida NOT_FOUND        <- nem chegou a XC-3
 *
 * Causa: o caller passa "D:/arq.bin" mas o contexto ja esta na unidade D:.
 * O fat32_find_entry_ctx procurava um directorio chamado "D:" na raiz.
 *
 * Agora todos os caminhos passam por xc_strip_dev(), que remove o
 * prefixo "X:" e as barras iniciais antes de resolver.
 *
 * ---------------------------------------------------------------------------
 * REGRAS DE PROJETO (aprendidas com os bugs anteriores)
 * ---------------------------------------------------------------------------
 * 1. SEM trava externa ao chamar funcoes de fat32_file.c: elas ja tomam
 *    fat32_vol_lock internamente. Segurar o lock aqui = deadlock recursivo.
 *
 * 2. SEM kmalloc do arquivo inteiro: copia em fatias limitadas.
 *
 * 3. Buffers via kmalloc (heap 0xC0000000+), visivel em qualquer CR3.
 *    Nunca pmm_alloc_block — causava #PF em syscall Ring 3.
 *
 * 4. Falha a meio => destino parcial removido, sem lixo nem orfaos.
 *
 * 5. Verificacao final usa o caminho JA NORMALIZADO, nao o original.
 *
 * 6. Guardas: origem==destino (por cluster), origem diretorio, inexistente.
 * ============================================================================
 */

#ifndef FS_FAT32_COPY_H
#define FS_FAT32_COPY_H

#include <stdint.h>
#include "fs/fat32.h"
#include "fs/fat32_file.h"

/* ============================================================================
   CODIGOS DE ERRO PROPRIOS DO XCOPY
============================================================================ */
#define XC_ERR_ARGS        -1
#define XC_ERR_MESMO       -2
#define XC_ERR_ORIG_DIR    -3
#define XC_ERR_MEM         -4
#define XC_ERR_READ        -5
#define XC_ERR_WRITE       -6
#define XC_ERR_APPEND      -7
#define XC_ERR_VERIFY      -8
#define XC_ERR_DELETE      -9
#define XC_ERR_DEV        -10
#define XC_ERR_NOCTX      -11

/* Teto do buffer de fatia na copia mesma-unidade */
#define XCOPY_MAX_CHUNK  16384u

/* ============================================================================
   MESMA UNIDADE
============================================================================ */

int fat32_copy_file(const char* source, const char* destination);
int fat32_move_file(const char* source, const char* destination);
int fat32_find_entry_path(const char* path, fat32_directory_entry_t* out_entry);

/* ============================================================================
   ENTRE UNIDADES
============================================================================ */

int fat32_copy_file_x(uint8_t dev_src, const char* src,
                      uint8_t dev_dst, const char* dst);

int fat32_move_file_x(uint8_t dev_src, const char* src,
                      uint8_t dev_dst, const char* dst);

#endif /* FS_FAT32_COPY_H */
