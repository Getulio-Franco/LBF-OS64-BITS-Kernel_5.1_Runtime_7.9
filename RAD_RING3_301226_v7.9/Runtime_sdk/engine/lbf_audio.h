/* ============================================================================
   LBF AUDIO v1.0 — camada 4 da engine LBF-OS
   
   Mixer HDA: musica em loop + vozes de SFX com prioridade, ao ritmo do
   consumo do hardware (sem depender da taxa do get_system_ticks).
   
   FORMATO: 48 kHz, 16-bit signed, stereo intercalado.
   SFX sao MONO (somam-se aos dois canais). Musica e STEREO.
   
   PACING POR CONSUMO
     aud_tick() mistura blocos de 20 ms e envia-os enquanto o ring aceita.
     Quando sys_audio_write devolve menos do que pedimos, o resto fica
     pendente e e flushado no tick seguinte. Produz-se exactamente ao
     ritmo que o DMA consome — nao ha drift nem underrun, e nao importa
     se o tick do sistema e de 1 ms, 10 ms ou 16 ms.
   
   SEM MALLOC: buffers estaticos. Bloco de 960 frames = 3840 bytes,
   abaixo do chunk de 4096 do kernel -> uma syscall por bloco.
============================================================================ */
#ifndef LBF_AUDIO_H
#define LBF_AUDIO_H

#include <stdint.h>

#define AUD_MIX_FRAMES   960        /* 20 ms a 48 kHz */
#define AUD_MAX_SFX      24
#define AUD_MAX_VOZES    8

/* ---- ciclo de vida ---- */
int  aud_init(void);                /* 0 ok */
void aud_shutdown(void);            /* fecha o stream */
void aud_set_mudo(int m);
int  aud_mudo(void);
void aud_stop_all(void);            /* silencio imediato */
int  aud_stream_aberto(void);

/* ---- banco de SFX (mono) ---- */
int  aud_sfx_reg(const int16_t* mono, uint32_t frames);   /* id ou -1 */
void aud_sfx_play(int id, int prio, int vol_pct);         /* prio 0 = ambiente */
int  aud_vozes_ativas(void);

/* ---- musica (stereo intercalado, loop) ---- */
void aud_mus_set(const int16_t* stereo, uint32_t frames);
void aud_mus_start(void);
void aud_mus_stop(void);
void aud_mus_volume(int pct);       /* 0..100 */
int  aud_mus_a_tocar(void);

/* ---- volume global do mixer (software) ---- */
void aud_volume_master(int pct);    /* 0..100 */

/* ---- chamar uma vez por frame de jogo ---- */
void aud_tick(void);

/* ---- kit de sintese (para gerar SFX sem copiar msin/frand) ---- */
float aud_sin(float x);
void  aud_gen_tom(int16_t* b, uint32_t n, float f0, float f1, int amp);
void  aud_gen_ruido(int16_t* b, uint32_t n, int amp, int lp_pct);

/* ---------------------------------------------------------------------------
   VOZES CONTINUAS — sons sem inicio nem fim (motor, vento, derrape)
   
   O callback recebe os acumuladores stereo do bloco (int32, ja na
   escala final de amostra) e SOMA a sua contribuicao para `frames`
   amostras (frames <= AUD_MIX_FRAMES). Corre uma vez por bloco de
   20 ms, mantem o seu proprio estado interno.
--------------------------------------------------------------------------- */
#define AUD_MAX_VOZCONT 2
typedef void (*AudVozFn)(int32_t* L, int32_t* R, uint32_t frames, void* ctx);

int  aud_voz_reg(AudVozFn fn, void* ctx);   /* devolve slot ou -1 */
void aud_voz_on(int slot, int on);
int  aud_voz_ativa(int slot);

#endif /* LBF_AUDIO_H */
