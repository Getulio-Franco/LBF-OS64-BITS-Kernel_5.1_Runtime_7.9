/* ============================================================================
   AVI_PARSER.H — LEITOR DE CONTENTOR AVI (RIFF)
   LBF-OS64  |  v2.0
   
   ---------------------------------------------------------------------------
   [v2.0] LEITURA EM BLOCOS + CARGA INTEGRADA
   ---------------------------------------------------------------------------
   O custo de sys_fat_read_at e por CHAMADA: cada uma percorre a cadeia
   FAT desde o inicio ate ao offset. Ler 8 bytes custa quase o mesmo
   que ler 256 KB.
   
   A v1.x fazia ~1400 chamadas pequenas para indexar e carregar um
   ficheiro de 8 MB. Isso levava minutos.
   
   Agora:
     - headers lidos num bloco de 64 KB, parseados em memoria
     - idx1 lido em blocos de 64 KB, sem validacao por entrada
     - base dos offsets descoberta por amostragem em memoria
     - movi lido sequencialmente em blocos de 256 KB, com os chunks
       parseados E os dados copiados para os buffers do caller
   
   Resultado: ~35 chamadas em vez de 1400.
   
   ---------------------------------------------------------------------------
   API NOVA
   ---------------------------------------------------------------------------
   avi_carregar_tudo() faz indexacao E carga numa unica passagem.
   E o caminho rapido, usado pelo VidPlay.
   
   avi_open() + avi_build_index() continuam disponiveis para quem so
   quer metadados ou prefere carregar depois.
   
   ---------------------------------------------------------------------------
   LIMITACOES
   ---------------------------------------------------------------------------
   - Primeiro par video+audio apenas
   - OpenDML (AVI > 1 GB) nao suportado
   - Buffers de destino fornecidos pelo caller
============================================================================ */

#ifndef AVI_PARSER_H
#define AVI_PARSER_H

#include <stdint.h>

#define AVI_MAX_FRAMES    4500
#define AVI_MAX_AUDIO     9000

#define AVI_FOURCC_MJPG   0x47504A4Du   /* 'MJPG' */
#define AVI_FOURCC_DIB    0x20424944u   /* 'DIB ' */

#define AVI_TYPE_VIDS     0x73646976u   /* 'vids' */
#define AVI_TYPE_AUDS     0x73647561u   /* 'auds' */

/* ---------------------------------------------------------------------------
   PROPRIEDADES DO FILME
--------------------------------------------------------------------------- */
typedef struct {
    uint32_t largura;
    uint32_t altura;
    uint32_t us_por_frame;
    uint32_t total_frames;
    uint32_t fps_x100;

    uint32_t video_fourcc;
    uint16_t video_bits;
    uint32_t video_stream_idx;
    int      video_ok;

    uint16_t audio_formato;
    uint16_t audio_canais;
    uint32_t audio_rate;
    uint16_t audio_bits;
    uint32_t audio_block_align;
    uint32_t audio_bytes_sec;
    uint32_t audio_stream_idx;
    int      audio_ok;
    int      audio_pcm;

    uint32_t movi_off;
    uint32_t movi_size;
    uint32_t ficheiro_size;

    /* diagnostico: quantas syscalls de leitura foram feitas */
    uint32_t n_leituras;
    uint64_t bytes_lidos;
} avi_info_t;

typedef struct {
    uint32_t off;
    uint32_t size;
} avi_entry_t;

typedef struct {
    avi_entry_t video[AVI_MAX_FRAMES];
    uint32_t    n_video;

    avi_entry_t audio[AVI_MAX_AUDIO];
    uint32_t    n_audio;

    uint64_t    audio_bytes_total;
    uint32_t    audio_ms_total;

    uint64_t    video_bytes_total;
} avi_index_t;

/* ---------------------------------------------------------------------------
   DESTINOS DA CARGA INTEGRADA
   
   O caller fornece os buffers. O parser copia os payloads directamente
   enquanto percorre o movi, sem segunda passagem de leitura.
   
   vram deve ter video_bytes_total bytes (calculado numa primeira
   passagem rapida pelo idx1, ou estimado).
   
   Se vram for NULL, so indexa — nao copia video.
   Se aram for NULL, so indexa — nao copia audio.
--------------------------------------------------------------------------- */
typedef struct {
    uint8_t* vram;
    uint32_t vram_cap;
    uint32_t vram_usado;
    uint32_t vframe_off[AVI_MAX_FRAMES];

    uint8_t* aram;
    uint32_t aram_cap;
    uint32_t aram_usado;
} avi_destino_t;

/* ---------------------------------------------------------------------------
   API
--------------------------------------------------------------------------- */

/** @brief Le os headers. Poucas leituras, tudo em blocos. */
int avi_open(const char* nome, avi_info_t* info);

/** @brief Constroi o indice sem carregar dados. */
int avi_build_index(const char* nome, const avi_info_t* info, avi_index_t* idx);

/**
 * @brief Indexa E carrega numa unica passagem pelo movi.
 *
 * Este e o caminho rapido. Percorre o movi em blocos de 256 KB,
 * parseia os chunks em memoria e copia os payloads para dst.
 *
 * @param nome  Ficheiro.
 * @param info  Preenchido por avi_open(). Actualizado com estatisticas.
 * @param idx   Saida do indice.
 * @param dst   Buffers de destino. Pode ter vram/aram a NULL para so indexar.
 * @return 1 sucesso, 0 falha.
 */
int avi_carregar_tudo(const char* nome, avi_info_t* info,
                      avi_index_t* idx, avi_destino_t* dst);

/** @brief Calcula o total de bytes de video a partir do idx1, sem carregar. */
int avi_calcular_tamanhos(const char* nome, const avi_info_t* info,
                          uint64_t* out_video, uint64_t* out_audio);

void avi_dump_info(const avi_info_t* info, const avi_index_t* idx);
void avi_fourcc_str(uint32_t fcc, char* out);
int  avi_primeiros_bytes(const char* nome, const avi_index_t* idx, uint8_t* out4);

#endif /* AVI_PARSER_H */
