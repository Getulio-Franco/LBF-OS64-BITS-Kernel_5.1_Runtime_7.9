/* ============================================================================
   MP3_PARSER.H — CONTENTOR MPEG AUDIO
   Projeto: AUDIO PLAYER LBF · modulo audio_mp3
   
   ---------------------------------------------------------------------------
   PAPEL
   ---------------------------------------------------------------------------
   Parsear o ficheiro e expor:
     - propriedades (versao, layer, bitrate, rate, canais)
     - duracao e numero de frames
     - CBR ou VBR (Xing/VBRI)
     - indice de frames para seek
   
   NAO descodifica audio. Isso e o mp3_motor.
   
   ---------------------------------------------------------------------------
   CONVENCAO DE LAYER — alinhada com o minimp3
   ---------------------------------------------------------------------------
   Os bits crus do header codificam ao contrario (01=III, 11=I).
   Aqui usamos o numero humano, igual ao que o decoder reporta:
   
       MP3_LAYER_I   = 1
       MP3_LAYER_II  = 2
       MP3_LAYER_III = 3
   
   A conversao faz-se UMA vez em mp3_parse_header: layer = 4 - layer_br.
   Assim info->layer do parser e info.layer do motor sao comparaveis
   directamente, sem conversoes espalhadas pelo codigo.
   
   ---------------------------------------------------------------------------
   ESTRUTURA DE UM MP3
   ---------------------------------------------------------------------------
   [ID3v2 opcional]        tag no inicio, tamanho synchsafe
   [frame][frame][frame]   cada um auto-sincronizado
   [ID3v1 opcional]        128 bytes no fim, "TAG"
   
   Nao ha contentor: os frames encontram-se pelo sync word 0xFFE.
   
   ---------------------------------------------------------------------------
   HEADER (4 bytes, big-endian)
   ---------------------------------------------------------------------------
   31..21  sync = 0x7FF
   20..19  versao: 00=2.5  01=reservado  10=2  11=1
   18..17  layer:  01=III  10=II  11=I  00=reservado
   16      protecao CRC (0 = tem CRC de 2 bytes a seguir)
   15..12  indice de bitrate
   11..10  indice de sample rate
   9       padding
   8       privado
   7..6    modo: 00=stereo 01=joint 10=dual 11=mono
   5..4    extensao de modo
   3       copyright  2 original  1..0 enfase
   
   ---------------------------------------------------------------------------
   TAMANHO DO FRAME
   ---------------------------------------------------------------------------
   Layer I:      (12 * bitrate / rate + padding) * 4     slot de 4 bytes
   Layer II/III: (spf/8) * bitrate / rate + padding      slot de 1 byte
============================================================================ */

#ifndef MP3_PARSER_H
#define MP3_PARSER_H

#include <stdint.h>

/* 15000 frames = ~6.5 min a 38.28 frames/s. 8 bytes cada -> 120 KB. */
#define MP3_MAX_FRAMES   15000

/* versoes MPEG (valor cru dos bits 20..19) */
#define MP3_VER_2_5      0
#define MP3_VER_RESERV   1
#define MP3_VER_2        2
#define MP3_VER_1        3

/* layers — numero humano, igual ao que o minimp3 reporta */
#define MP3_LAYER_I      1
#define MP3_LAYER_II     2
#define MP3_LAYER_III    3

/* modos de canais */
#define MP3_CH_STEREO    0
#define MP3_CH_JOINT     1
#define MP3_CH_DUAL      2
#define MP3_CH_MONO      3

/* ---------------------------------------------------------------------------
   HEADER DESCODIFICADO
--------------------------------------------------------------------------- */
typedef struct {
    uint8_t  versao;             /* MP3_VER_* */
    uint8_t  layer;              /* MP3_LAYER_* (1..3) */
    uint8_t  modo_canais;        /* MP3_CH_* */
    uint8_t  mode_ext;
    uint8_t  padding;
    uint8_t  tem_crc;
    uint8_t  canais;             /* 1 ou 2, derivado do modo */
    uint16_t bitrate_kbps;
    uint32_t sample_rate;
    uint16_t samples_por_frame;  /* 1152 / 576 / 384 */
    uint32_t frame_bytes;        /* tamanho total, header incluido */
} mp3_hdr_t;

/* ---------------------------------------------------------------------------
   PROPRIEDADES DO FICHEIRO
--------------------------------------------------------------------------- */
typedef struct {
    /* do primeiro frame valido */
    uint8_t  versao;
    uint8_t  layer;
    uint8_t  modo_canais;
    uint8_t  mode_ext;
    uint8_t  canais;
    uint16_t bitrate_kbps;
    uint32_t sample_rate;
    uint16_t samples_por_frame;
    int      tem_crc;

    /* global */
    uint32_t n_frames;
    uint32_t duracao_ms;
    uint32_t audio_bytes;
    uint32_t bitrate_medio;
    int      vbr;

    /* tags */
    uint32_t id3v2_off;
    uint32_t id3v2_size;
    int      id3v2_presente;
    int      id3v1_presente;

    /* Xing/VBRI */
    int      xing_presente;
    uint32_t xing_frames;
    uint32_t xing_bytes;
    uint8_t  xing_toc[100];
    int      xing_toc_valido;
    uint32_t encoder_delay;      /* amostras a descartar no inicio (LAME) */
    uint32_t encoder_padding;    /* amostras a descartar no fim */

    /* localizacao */
    uint32_t audio_off;          /* offset absoluto do primeiro frame */
    uint32_t ficheiro_size;

    /* diagnostico */
    uint32_t n_leituras;
    uint64_t bytes_lidos;
    uint32_t frames_rejeitados;
} mp3_info_t;

/* ---------------------------------------------------------------------------
   INDICE
--------------------------------------------------------------------------- */
typedef struct {
    uint32_t off;                /* absoluto no ficheiro */
    uint32_t size;               /* incluindo header */
} mp3_entry_t;

typedef struct {
    mp3_entry_t frame[MP3_MAX_FRAMES];
    uint32_t    n;
} mp3_index_t;

/* ---------------------------------------------------------------------------
   API
--------------------------------------------------------------------------- */

/** @brief Descodifica 4 bytes de header. Devolve frame_bytes ou 0. */
uint32_t mp3_parse_header(const uint8_t h[4], mp3_hdr_t* out);

/**
 * @brief Le o inicio, salta ID3v2, encontra o primeiro frame, le Xing/VBRI.
 *        Uma leitura de 64 KB. Nao constroi o indice.
 */
int mp3_open(const char* nome, mp3_info_t* info);

/**
 * @brief Constroi o indice em blocos de 256 KB.
 *        Um frame so e aceite se o seguinte tambem tiver header valido.
 */
int mp3_build_index(const char* nome, mp3_info_t* info, mp3_index_t* idx);

/** @brief Frame correspondente a um instante. Usa TOC do Xing se houver. */
uint32_t mp3_frame_do_tempo(const mp3_info_t* info, const mp3_index_t* idx,
                            uint32_t ms);

/** @brief Instante em ms do inicio de um frame. */
uint32_t mp3_tempo_do_frame(const mp3_info_t* info, uint32_t frame);

/** @brief Texto da versao. Ex: "MPEG1 Layer III". */
void mp3_versao_str(const mp3_info_t* info, char* out, uint32_t cap);

/** @brief Texto do modo. Ex: "joint stereo". */
const char* mp3_canais_str(uint8_t modo);

#endif /* MP3_PARSER_H */
