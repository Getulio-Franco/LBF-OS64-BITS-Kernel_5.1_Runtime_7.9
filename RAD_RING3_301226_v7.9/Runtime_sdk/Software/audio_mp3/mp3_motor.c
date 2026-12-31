/* ============================================================================
   MP3_MOTOR.C — DESCODIFICACAO DE MP3
   Projeto: AUDIO PLAYER LBF · modulo audio_mp3
   
   ---------------------------------------------------------------------------
   ESTRUTURA
   ---------------------------------------------------------------------------
   Seccao 1  configuracao do minimp3
   Seccao 2  implementacao (unica no programa)
   Seccao 3  wrapper com contextos independentes
   
   ---------------------------------------------------------------------------
   SIMD ACTIVO
   
   MINIMP3_NO_SIMD esta comentado: o codigo usa SSE2 em x64. Medido no
   leitor, o decode escalar ja era suficiente (<1 ms/frame), mas o SIMD
   reduz para ~1/3 e da folga para ficheiros de bitrate alto.
   
   Requisito: o kernel guarda o estado XMM nas trocas de contexto. Sem
   isso o audio sai corrompido. Confirmado a funcionar neste sistema.
   
   ---------------------------------------------------------------------------
   LICENCA
   ---------------------------------------------------------------------------
   minimp3: dominio publico (CC0), por lieff.
   https://github.com/lieff/minimp3
============================================================================ */

#include "mp3_motor.h"
#include "../system/string.h"

/* ============================================================================
   SECCAO 1 — CONFIGURACAO
============================================================================ */

#define MINIMP3_NO_STDIO
#define MINIMP3_ONLY_MP3
/* #define MINIMP3_NO_SIMD */   /* SSE2 activo: ~3x mais rapido */

/* ============================================================================
   SECCAO 2 — IMPLEMENTACAO
   
   Unica no programa. Noutro .c o linker ve simbolos duplicados.
============================================================================ */

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

/* ============================================================================
   SECCAO 3 — WRAPPER
============================================================================ */

/* O contexto publico tem de caber o mp3dec_t. Verificamos em compilacao:
   se o minimp3 crescer numa actualizacao, isto falha e avisa-nos. */
typedef char mp3_motor_tamanho_ok[
    (sizeof(((mp3_motor_t*)0)->_dec) >= sizeof(mp3dec_t)) ? 1 : -1
];

static inline mp3dec_t* dec_de(mp3_motor_t* m){
    return (mp3dec_t*)m->_dec;
}

/* Janela de alimentacao: ~10 frames. Buffers curtos dao falsos sync. */
#define JANELA  (16u*1024u)

void mp3_motor_abrir(mp3_motor_t* m, const uint8_t* dados, uint32_t n){
    if(!m) return;
    memset(m->_dec,0,sizeof(m->_dec));
    m->buf = dados;
    m->n   = dados ? n : 0;
    m->pos = 0;
    mp3dec_init(dec_de(m));
    m->pronto = 1;
}

void mp3_motor_reiniciar(mp3_motor_t* m){
    if(!m) return;
    mp3dec_init(dec_de(m));
    m->pronto = 1;
}

void mp3_motor_posicionar(mp3_motor_t* m, uint32_t offset){
    if(!m) return;
    if(offset > m->n) offset = m->n;
    m->pos = offset;
    mp3dec_init(dec_de(m));
    m->pronto = 1;
}

uint32_t mp3_motor_cursor(const mp3_motor_t* m){
    return m ? m->pos : 0;
}

uint32_t mp3_motor_restantes(const mp3_motor_t* m){
    if(!m) return 0;
    return (m->pos < m->n) ? (m->n - m->pos) : 0;
}

uint32_t mp3_motor_proximo(mp3_motor_t* m, int16_t* pcm, uint32_t cap,
                           mp3_motor_info_t* info){
    if(info){
        info->sample_rate      = 0;
        info->frames           = 0;
        info->canais_originais = 0;
        info->bitrate_kbps     = 0;
        info->bytes_consumidos = 0;
        info->cursor           = m ? m->pos : 0;
        info->erro             = MP3_MOTOR_OK;
    }

    if(!m || !pcm || cap < MP3_MOTOR_MAX_PCM){
        if(info) info->erro = MP3_MOTOR_ERR_PARAM;
        return 0;
    }
    if(!m->buf || m->pos >= m->n){
        if(info) info->erro = MP3_MOTOR_ERR_FIM;
        return 0;
    }
    if(!m->pronto) mp3_motor_reiniciar(m);

    uint32_t disp = m->n - m->pos;
    if(disp > JANELA) disp = JANELA;

    mp3dec_frame_info_t fi;
    memset(&fi,0,sizeof(fi));

    int amostras = mp3dec_decode_frame(dec_de(m),
                                       m->buf + m->pos, (int)disp,
                                       pcm, &fi);

    if(fi.frame_bytes <= 0){
        if(info) info->erro = MP3_MOTOR_ERR_SYNC;
        return 0;
    }

    uint32_t consumidos = (uint32_t)fi.frame_bytes;

    /* nunca consumir mais do que demos: protege contra dados corrompidos */
    if(consumidos > disp){
        m->pos = m->n;
        if(info){
            info->erro             = MP3_MOTOR_ERR_SYNC;
            info->bytes_consumidos = disp;
            info->cursor           = m->pos;
        }
        return 0;
    }

    m->pos += consumidos;

    if(info){
        info->bytes_consumidos = consumidos;
        info->cursor           = m->pos;
        info->sample_rate      = (uint32_t)(fi.hz > 0 ? fi.hz : 0);
        info->canais_originais = (uint8_t)(fi.channels > 0 ? fi.channels : 0);
        info->bitrate_kbps     = (uint16_t)(fi.bitrate_kbps > 0 ? fi.bitrate_kbps : 0);
        info->frames           = (uint16_t)(amostras > 0 ? amostras : 0);
    }

    if(amostras <= 0) return 0;          /* saltou ID3 ou lixo */
    if(fi.layer != 3){
        if(info) info->erro = MP3_MOTOR_ERR_LAYER;
        return 0;
    }
    if(amostras > 1152){
        if(info) info->erro = MP3_MOTOR_ERR_SYNC;
        return 0;
    }

    /* mono -> stereo, de tras para a frente para nao sobrescrever */
    if(fi.channels == 1){
        for(int i = amostras-1; i >= 0; i--){
            int16_t v = pcm[i];
            pcm[i*2]   = v;
            pcm[i*2+1] = v;
        }
    }

    return (uint32_t)amostras;
}

const char* mp3_motor_erro_str(int err){
    switch(err){
        case MP3_MOTOR_OK:        return "ok";
        case MP3_MOTOR_ERR_PARAM: return "parametros";
        case MP3_MOTOR_ERR_FIM:   return "fim do stream";
        case MP3_MOTOR_ERR_LAYER: return "nao e Layer III";
        case MP3_MOTOR_ERR_SYNC:  return "sem sync";
        default:                  return "erro desconhecido";
    }
}
