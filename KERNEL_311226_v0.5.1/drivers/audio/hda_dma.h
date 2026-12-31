/**
 * ============================================================================
 * HDA_DMA.H — STREAM DMA DO INTEL HDA
 * LBF-OS64  |  v4.2
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * [FIX 4.2] MAPA COM PAGINA DE GUARDA
 * ---------------------------------------------------------------------------
 * A v4.1 punha a estrutura em 0x6009000, exactamente no byte seguinte ao
 * fim do buffer PCM B (0x6005000 + 16384 = 0x6009000). Zero folga.
 *
 * Os logs provaram o problema:
 *   - struct em 0x6008000 -> magic=0, buf_size=0, tudo apagado
 *   - struct em 0x6009000 -> buf_size sobrescrito com 0x123455 sem parar
 *
 * Agora ha UMA PAGINA INTEIRA de guarda entre os buffers e a estrutura:
 *
 *   0x6000000  BDL             4 KB
 *   0x6001000  PCM metade A   16 KB   (0x1000..0x4FFF)
 *   0x6005000  PCM metade B   16 KB   (0x5000..0x8FFF)
 *   0x6009000  GUARDA          4 KB   <-- ninguem escreve aqui
 *   0x600A000  estrutura       4 KB
 *   ------------------------------------
 *   total                     44 KB   (0xB000)
 *
 * Qualquer escrita que se passe uma pagina alem do buffer B cai na
 * guarda e nao destroi a estrutura. O self-test verifica a guarda.
 *
 * ---------------------------------------------------------------------------
 * INSTANCIA
 * ---------------------------------------------------------------------------
 *   hda_dma.c:  hda_dma_stream_t* g_hda_stream = (void*)HDA_CTRL_PHYS;
 *   hda_dma.h:  extern hda_dma_stream_t* g_hda_stream;
 *
 * Ponteiro real, sem macros sobre o nome. Quem usa escreve
 * g_hda_stream->campo ou passa g_hda_stream directamente.
 * ============================================================================
 */

#ifndef HDA_DMA_H
#define HDA_DMA_H

#include <stdint.h>
#include <stdbool.h>
#include "hda_codec.h"

/* ============================================================================
   [1] CONFIGURACAO DOS BUFFERS
============================================================================ */

#define HDA_BUFFER_PAGES      8
#define HDA_PAGE_SIZE         4096
#define HDA_TOTAL_BUFFER      (HDA_BUFFER_PAGES * HDA_PAGE_SIZE)   /* 32768 */
#define HDA_BDL_ENTRIES       2
#define HDA_FRAME_BYTES       4
#define HDA_HALF_BYTES        (HDA_TOTAL_BUFFER / 2)               /* 16384 */
#define HDA_HALF_SAMPLES      (HDA_HALF_BYTES / sizeof(int16_t))   /* 8192  */
#define HDA_BDL_FLAG_IOC      (1U << 0)
#define HDA_DMA_MAGIC         0x48444D41u

/* ============================================================================
   [2] MAPA FISICO — COM PAGINA DE GUARDA
   
   NAO alterar estes offsets sem recalcular a folga.
   CTRL_OFF tem de ser >= PCM_B_OFF + HALF_BYTES + PAGE_SIZE.
============================================================================ */

#define HDA_DMA_BASE_PHYS     0x6000000ULL

#define HDA_BDL_OFF           0x0000u    /* 4 KB  BDL                    */
#define HDA_PCM_A_OFF         0x1000u    /* 16 KB metade A: 0x1000-0x4FFF */
#define HDA_PCM_B_OFF         0x5000u    /* 16 KB metade B: 0x5000-0x8FFF */
#define HDA_GUARD_OFF         0x9000u    /* 4 KB  GUARDA: ninguem escreve */
#define HDA_CTRL_OFF          0xA000u    /* 4 KB  estrutura               */
#define HDA_REGION_BYTES      0xB000u    /* 44 KB total                   */

#define HDA_BDL_PHYS          (HDA_DMA_BASE_PHYS + HDA_BDL_OFF)
#define HDA_PCM_A_PHYS        (HDA_DMA_BASE_PHYS + HDA_PCM_A_OFF)
#define HDA_PCM_B_PHYS        (HDA_DMA_BASE_PHYS + HDA_PCM_B_OFF)
#define HDA_GUARD_PHYS        (HDA_DMA_BASE_PHYS + HDA_GUARD_OFF)
#define HDA_CTRL_PHYS         (HDA_DMA_BASE_PHYS + HDA_CTRL_OFF)

/* Verificacao estatica do mapa: se alguem mexer nos offsets e a folga
   deixar de existir, isto rebenta na compilacao. */
typedef char hda_mapa_folga_ok[
    (HDA_CTRL_OFF >= (HDA_PCM_B_OFF + HDA_HALF_BYTES + HDA_PAGE_SIZE)) ? 1 : -1
];

/* ============================================================================
   [3] DIAGNOSTICO
   
   HDA_DMA_DBG      0 = silencioso, 1 = log detalhado
   HDA_DBG_SELFTEST 1 = verifica a regiao no init (recomendado)
   HDA_VIGIA        1 = vigia tamanho e magic SEMPRE (throttle interno)
============================================================================ */

#define HDA_DMA_DBG        0
#define HDA_DBG_SELFTEST   1
#define HDA_DBG_IRQ_TRACE  0
#define HDA_VIGIA          1

/* ============================================================================
   [4] ESTRUTURAS
============================================================================ */

typedef struct hda_bdl_entry {
    uint64_t phys_addr;
    uint32_t length;
    uint32_t flags;
} __attribute__((packed)) hda_bdl_entry_t;

typedef struct {
    hda_hardware_context_t* hw;
    hda_codec_t*            codec;
    uint32_t stream_offset;
    uint8_t  stream_tag;

    hda_bdl_entry_t* bdl_table;
    uint64_t         bdl_phys_addr;
    int16_t*         pcm_a;
    int16_t*         pcm_b;
    int16_t*         pcm_virtual_buffers[HDA_BUFFER_PAGES];

    uint32_t pcm_buffer_size;
    bool     is_running;
    uint8_t  last_error_status;
    uint8_t  current_buffer_index;
    volatile uint8_t completed_index;
    volatile bool    refill_pending;
    uint32_t irq_count;

    uint32_t poll_calls;
    uint32_t fifo_errors;
    uint32_t desc_errors;
    uint32_t selftest_falhas;
    uint32_t magic;
} hda_dma_stream_t;

/* ============================================================================
   [5] INSTANCIA UNICA
============================================================================ */

extern hda_dma_stream_t* g_hda_stream;

/* ============================================================================
   [6] API
============================================================================ */

bool hda_dma_init(hda_dma_stream_t* s, hda_hardware_context_t* hw,
                  hda_codec_t* codec);
void hda_dma_start(hda_dma_stream_t* s);
void hda_dma_stop(hda_dma_stream_t* s);
void hda_dma_handle_irq(hda_dma_stream_t* s);
void hda_dma_poll(hda_dma_stream_t* s);
void hda_dma_sync_cache(void);

int  hda_dma_sane(const hda_dma_stream_t* s);
void hda_dma_dump(const hda_dma_stream_t* s, const char* momento);

#endif /* HDA_DMA_H */
