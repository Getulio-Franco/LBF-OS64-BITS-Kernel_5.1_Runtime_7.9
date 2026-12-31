/* ============================================================================
   MP3_MOTOR.H — DESCODIFICACAO DE MP3
   Projeto: AUDIO PLAYER LBF · modulo audio_mp3
   
   ---------------------------------------------------------------------------
   O QUE FAZ
   ---------------------------------------------------------------------------
   Recebe bytes de MP3 em RAM e devolve PCM stereo 16-bit, pronto para o
   conversor reamostrar para 48 kHz. Usa o minimp3 (CC0, conforme ISO).
   
   ---------------------------------------------------------------------------
   DOIS CONTEXTOS
   
   O leitor precisa de descodificar em duas frentes ao mesmo tempo:
     reproducao  sequencial, com bit reservoir e overlap intactos
     analise     varrimento para a forma de onda, independente
   
   Partilhar o estado corromperia ambos. Por isso cada frente tem o seu
   mp3_motor_t. O contexto e grande (~10 KB): static ou heap, nunca pilha.
   
   ---------------------------------------------------------------------------
   COMO USAR
   ---------------------------------------------------------------------------
       static mp3_motor_t mot;
       mp3_motor_abrir(&mot, buf, n);
       while (mp3_motor_proximo(&mot, pcm, MP3_MOTOR_MAX_PCM, &r) > 0) { ... }
   
   O cursor avanca sozinho pelos bytes que o decoder consumiu, incluindo
   ID3 e lixo saltados. Quem chama nao precisa de saber onde comeca cada
   frame.
   
   ---------------------------------------------------------------------------
   REQUISITOS
   ---------------------------------------------------------------------------
   FPU    o minimp3 usa float. O kernel tem de guardar/restaurar o estado
          da FPU nas trocas de contexto.
   PILHA  mp3dec_decode_frame aloca ~15 KB locais. A pilha do processo
          tem de comportar com folga.
============================================================================ */

#ifndef MP3_MOTOR_H
#define MP3_MOTOR_H

#include <stdint.h>

/* 1152 frames x 2 canais */
#define MP3_MOTOR_MAX_PCM   (1152*2)

enum {
    MP3_MOTOR_OK = 0,
    MP3_MOTOR_ERR_PARAM,
    MP3_MOTOR_ERR_FIM,
    MP3_MOTOR_ERR_LAYER,
    MP3_MOTOR_ERR_SYNC
};

/* estado opaco: o tamanho real vem do minimp3, mas quem usa so precisa
   de saber que e grande. Definimos com margem e verificamos no .c. */
typedef struct {
    /* mdct_overlap[2][9*32] + qmf_state[15*2*32] floats = 6144 B
       reserv_buf[511] + header[4] + 2 ints            =  523 B
       arredondado com folga para alinhamento */
    uint64_t _dec[1024];        /* 8 KB, cobre mp3dec_t (~7 KB) */
    const uint8_t* buf;
    uint32_t n;
    uint32_t pos;
    int      pronto;
} mp3_motor_t;

typedef struct {
    uint32_t sample_rate;
    uint16_t frames;
    uint8_t  canais_originais;
    uint16_t bitrate_kbps;
    uint32_t bytes_consumidos;
    uint32_t cursor;
    int      erro;
} mp3_motor_info_t;

void mp3_motor_abrir(mp3_motor_t* m, const uint8_t* dados, uint32_t n);
void mp3_motor_reiniciar(mp3_motor_t* m);
void mp3_motor_posicionar(mp3_motor_t* m, uint32_t offset);

uint32_t mp3_motor_proximo(mp3_motor_t* m, int16_t* pcm, uint32_t cap,
                           mp3_motor_info_t* info);

uint32_t mp3_motor_cursor(const mp3_motor_t* m);
uint32_t mp3_motor_restantes(const mp3_motor_t* m);

const char* mp3_motor_erro_str(int err);

#endif /* MP3_MOTOR_H */
