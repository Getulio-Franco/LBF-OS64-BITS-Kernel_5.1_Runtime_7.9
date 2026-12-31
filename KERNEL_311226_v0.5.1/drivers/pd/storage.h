/**
 * ============================================================================
 * STORAGE.H - GERENCIADOR UNIFICADO DE DISCOS (v3.0)
 * ============================================================================
 *
 * Abstrai SATA (AHCI) e USB (EHCI) atras de uma interface comum por dev_id.
 *
 *   dev 0 = SATA / C:
 *   dev 1 = USB  / D:
 *   dev 2 = USB  / E:
 *
 * CONVENCAO DE RETORNO das funcoes de I/O:  1 = sucesso, 0 = falha.
 * Os drivers subjacentes usam convencoes diferentes (AHCI: 0 = sucesso;
 * EHCI: 1 = sucesso). A traducao e feita em storage.c.
 *
 * ---------------------------------------------------------------------------
 * [NOVO v3.0] CACHE DE LEITURA À FRENTE
 * ---------------------------------------------------------------------------
 * O FAT32 com clusters de 512 bytes pede UM sector por chamada. Cada
 * pedido vira um comando de disco que espera uma rotacao (~8-11 ms).
 * Para 4 MB sao 8192 comandos = mais de um minuto.
 *
 * O disco le 128 sectores contiguos quase pelo mesmo custo de ler 1:
 * o tempo dominante e busca + rotacao, nao a transferencia.
 *
 * Agora um pedido pequeno le 128 sectores (64 KB) e guarda. Os 127
 * pedidos seguintes acertam no cache e sao servidos por memcpy.
 *
 * Toda a escrita invalida o cache da unidade — sem isso, ler depois
 * de escrever devolveria dados velhos.
 *
 * O cache vive em storage.c, protegido pelo fat32_vol_lock(dev) que
 * o caller ja segura. Nenhum outro modulo precisa de mudar.
 * ============================================================================
 */

#ifndef STORAGE_H
#define STORAGE_H

#include <stdint.h>
#include <stddef.h>

#define STORAGE_MAX_DEVICES   4

#define STORAGE_DEV_SATA      0
#define STORAGE_DEV_USB       1
#define STORAGE_DEV_USB2      2

/* Assinaturas dos drivers de hardware.
   NOTA: no EHCI o primeiro parametro e o ENDERECO USB, nao o dev_id.
   Ver comentario em storage.c sobre o mapeamento dev->addr. */
typedef int (*storage_read_func_t)(uint32_t lba, uint32_t count, void* buffer);
typedef int (*storage_write_func_t)(uint32_t lba, uint32_t count, const void* buffer);

typedef struct {
    uint8_t  id;
    uint8_t  active;            /* 1 se registado e montado */
    uint32_t total_sectors;
    uint32_t block_size;
    const char* name;
    storage_read_func_t  read_sectors;
    storage_write_func_t write_sectors;
} block_device_t;

void storage_init(void);

int  storage_register_device(uint8_t id, const char* name,
                             uint32_t total_sectors, uint32_t block_size,
                             storage_read_func_t read_f, storage_write_func_t write_f);

void storage_unregister_device(uint8_t id);

/* Le count sectores a partir de lba. 1 sucesso, 0 falha.
   Passa pelo cache read-ahead quando o pedido e pequeno. */
int storage_read_sectors(uint8_t dev_id, uint32_t lba, uint32_t count, void* buffer);

/* Escreve count sectores a partir de lba. 1 sucesso, 0 falha.
   INVALIDA o cache da unidade antes de escrever. */
int storage_write_sectors(uint8_t dev_id, uint32_t lba, uint32_t count, const void* buffer);

/* Consulta se o dispositivo esta registado e activo. */
int storage_dev_pronto(uint8_t dev_id);

/* Diagnostico: 1 se a escrita USB esta habilitada nesta build. */
int storage_usb_write_habilitada(void);

/* ---------------------------------------------------------------------------
   CACHE READ-AHEAD
--------------------------------------------------------------------------- */

/** @brief Invalida o cache de uma unidade. 0xFF invalida todas. */
void storage_cache_invalidar(uint8_t dev_id);

/** @brief Zera as estatisticas do cache. */
void storage_cache_reset_stats(void);

/** @brief Imprime hits, misses, taxa de acerto e sectores/comando. */
void storage_cache_dump_stats(void);

#endif /* STORAGE_H */
