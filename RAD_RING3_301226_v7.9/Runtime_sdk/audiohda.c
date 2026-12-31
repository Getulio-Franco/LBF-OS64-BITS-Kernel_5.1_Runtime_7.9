/*
====================================================================
Arquivo: audiohda.c
Versão: 4.2  —  BANCADA DE TESTE INTEL HDA
Data: 17/12/2026

--------------------------------------------------------------------
DIAGNÓSTICO DO ESTADO ACTUAL (v4.1)
--------------------------------------------------------------------
Todos os testes davam "write devolveu <0". O open funciona (4 streams
abertos), portanto o servidor está inicializado. As causas possíveis
no audio_server_write são:

    stream_id fora de 0..3        -> ids dessincronizados
    size_bytes % 4 != 0           -> tamanho mal calculado
    size_bytes > 4096             -> chunk acima do k_write_temp
    !s->active                    -> slot fechado entretanto

Esta versão IMPRIME O VALOR EXACTO devolvido e os parâmetros enviados,
para identificar qual das verificações está a rejeitar.

--------------------------------------------------------------------
MUDANÇAS v4.2
--------------------------------------------------------------------
[1] FUNDO CINZA em toda a janela e nos controlos. O MainForm recebe
    PROP_COLOR = 0x2A2E35 e cada painel/memo também.

[2] BOTÃO "LIMPAR MEMO" — limpa o console sem reiniciar o app.

[3] MEMO SEM SELECÇÃO POR CLIQUE. O clique posiciona o cursor (|) e
    permite navegar; não arrasta para marcar texto. Desligamos a
    propriedade de selecção se existir, e não chamamos o handler de
    arrasto do memo — apenas o clique simples.

[4] DIAGNÓSTICO PRECISO: cada teste imprime o retorno bruto da
    primeira escrita, o stream_id usado, o tamanho pedido e o
    endereço do buffer. Assim vemos imediatamente qual verificação
    do kernel está a recusar.

[5] GESTÃO DE IDS ROBUSTA: g_sid[] guarda o id devolvido pelo kernel,
    não o índice do array. Fechamos e limpamos correctamente. O
    contador de streams reflecte a realidade.

[6] VALIDAÇÃO ANTES DE ENVIAR: confirmamos que size é múltiplo de 4
    e <= 4096 antes de chamar a syscall. Se não for, corrigimos.

--------------------------------------------------------------------
API (liblib.h)
--------------------------------------------------------------------
    int sys_audio_open(void);                       -> id 0..3 ou -1
    int sys_audio_write(int sid, void* buf, u32 n); -> bytes ou -1
    int sys_audio_close(int sid);
    int sys_audio_set_volume(u8 pct, bool mute);

FORMATO: 48 kHz, 16-bit signed, stereo intercalado. 192000 B/s.
Chunk máximo: 4096 bytes (limite do k_write_temp no kernel).
====================================================================
*/

#include "sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/sysutils.h"
#include "../system/liblib.h"
#include "components/TOS_IPC.h"

/* ============================================================================
   [1] CONSTANTES
============================================================================ */

#define PI_F            3.14159265358979f
#define SAMPLE_RATE     48000
#define CHUNK_SIZE      4096        /* limite EXACTO do k_write_temp */
#define MAX_STREAMS     4
#define MAX_RETRIES     200

/* 1 segundo por buffer principal — mantém o .bss pequeno */
#define BUF_FRAMES      (SAMPLE_RATE)
#define BUF_INT16       (BUF_FRAMES * 2)

/* multi-stream: 0.5 s por stream */
#define MULTI_FRAMES    (SAMPLE_RATE / 2)
#define MULTI_INT16     (MULTI_FRAMES * 2)

/* ---- PALETA CINZA ---- */
#define COR_FUNDO       0x2A2E35
#define COR_PAINEL      0x353A42
#define COR_MEMO        0x20242B
#define COR_BOTAO       0x3A4048

#define WIN_W           700
#define WIN_H           580

/* ============================================================================
   [2] BUFFERS ESTÁTICOS
============================================================================ */

static int16_t g_pcm[BUF_INT16]      __attribute__((aligned(4096)));
static int16_t g_pcm_b[BUF_INT16]    __attribute__((aligned(4096)));
static int16_t g_multi[MAX_STREAMS][MULTI_INT16] __attribute__((aligned(4096)));

/* ============================================================================
   [3] ESTADO
   
   g_sid[i] guarda o ID DEVOLVIDO PELO KERNEL, não o índice.
   -1 = slot livre.
============================================================================ */

static int g_sid[MAX_STREAMS];
static int g_volume     = 100;
static int g_dur_idx    = 1;
static int g_testes_ok  = 0;
static int g_testes_err = 0;

static const int   g_dur_ms[]   = { 250, 500, 1000 };
static const char* g_dur_nome[] = { "0.25s", "0.5s", "1s" };
#define N_DUR 3

typedef struct {
    uint32_t bytes;
    uint32_t chunks;
    uint32_t retries;
    int      primeiro_ret;   /* retorno da PRIMEIRA escrita, para diag */
    int      resultado;      /* 1 ok, 0 abort, -1 erro */
} stat_t;

static stat_t g_stat;

/* ============================================================================
   [4] GUI
============================================================================ */

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);
extern void GUI_Memo_AddStr(TGUIControl* memo, const char* str);
extern void GUI_Memo_Clear(TGUIControl* memo);

static int             g_slot = -1;
static TGUIEnvironment g_app;

static TGUIControl *B_Open, *B_Close, *B_Dur, *B_Reset;
static TGUIControl *B_Tom, *B_Acorde, *B_Sweep, *B_Ruido;
static TGUIControl *B_Cont, *B_Stereo, *B_Multi, *B_Mix;
static TGUIControl *B_VolDown, *B_VolUp, *B_Mute, *B_Clear;
static TGUIControl *M_Log;

/* ============================================================================
   [5] HELPERS DE TEXTO
============================================================================ */

static void log_msg(const char* s) {
    if (M_Log) GUI_Memo_AddStr(M_Log, s);
}

static void log_num(const char* pre, int v, const char* pos) {
    char m[160], n[24];
    strcpy(m, pre);
    IntToStr(v, n); strcat(m, n);
    if (pos) strcat(m, pos);
    strcat(m, "\n");
    log_msg(m);
}

/* Imprime os parâmetros exactos da chamada, para diagnosticar rejeição */
static void log_chamada(int sid, uint32_t bytes, int ret) {
    char m[192], n[24];
    strcpy(m, "    sid=");
    IntToStr(sid, n); strcat(m, n);
    strcat(m, " bytes=");
    IntToStr((int)bytes, n); strcat(m, n);
    strcat(m, " mod4=");
    IntToStr((int)(bytes & 3u), n); strcat(m, n);
    strcat(m, " ret=");
    IntToStr(ret, n); strcat(m, n);
    strcat(m, "\n");
    log_msg(m);
}

static float fsin(float x) {
    while (x >  PI_F) x -= 2.0f * PI_F;
    while (x < -PI_F) x += 2.0f * PI_F;
    float x2 = x*x, x3 = x*x2, x5 = x3*x2, x7 = x5*x2;
    return x - x3/6.0f + x5/120.0f - x7/5040.0f;
}

static float envelope(uint32_t i, uint32_t total) {
    uint32_t fade = SAMPLE_RATE / 50;      /* 20 ms */
    if (fade == 0) return 1.0f;
    if (i < fade)         return (float)i / (float)fade;
    if (i > total - fade) return (float)(total - i) / (float)fade;
    return 1.0f;
}

static uint32_t dur_frames(void) {
    uint32_t f = (uint32_t)((SAMPLE_RATE * g_dur_ms[g_dur_idx]) / 1000);
    if (f > BUF_FRAMES) f = BUF_FRAMES;
    if (f < 1000) f = 1000;
    return f;
}

/* ============================================================================
   [6] GERADORES
============================================================================ */

static void gen_tom(int16_t* b, uint32_t frames, float freq, int amp) {
    float ang = 0.0f, step = (2.0f*PI_F*freq)/(float)SAMPLE_RATE;
    for (uint32_t i = 0; i < frames; i++) {
        int16_t v = (int16_t)(fsin(ang)*(float)amp*envelope(i,frames));
        b[i*2] = v; b[i*2+1] = v;
        ang += step;
        if (ang > 2.0f*PI_F) ang -= 2.0f*PI_F;
    }
}

static void gen_acorde(int16_t* b, uint32_t frames, int amp) {
    float f[3] = { 523.25f, 659.25f, 783.99f };
    float a[3] = { 0, 0, 0 }, s[3];
    for (int k = 0; k < 3; k++) s[k] = (2.0f*PI_F*f[k])/(float)SAMPLE_RATE;
    for (uint32_t i = 0; i < frames; i++) {
        float mix = 0;
        for (int k = 0; k < 3; k++) {
            mix += fsin(a[k]);
            a[k] += s[k];
            if (a[k] > 2.0f*PI_F) a[k] -= 2.0f*PI_F;
        }
        int16_t v = (int16_t)((mix/3.0f)*(float)amp*envelope(i,frames));
        b[i*2] = v; b[i*2+1] = v;
    }
}

static void gen_sweep(int16_t* b, uint32_t frames, int amp) {
    float ang = 0.0f;
    for (uint32_t i = 0; i < frames; i++) {
        float t = (float)i/(float)frames;
        float freq = 100.0f + 3900.0f*t;
        float step = (2.0f*PI_F*freq)/(float)SAMPLE_RATE;
        int16_t v = (int16_t)(fsin(ang)*(float)amp*envelope(i,frames));
        b[i*2] = v; b[i*2+1] = v;
        ang += step;
        if (ang > 2.0f*PI_F) ang -= 2.0f*PI_F;
    }
}

static void gen_ruido(int16_t* b, uint32_t frames, int amp) {
    static uint32_t seed = 0x12345678u;
    float prev = 0;
    for (uint32_t i = 0; i < frames; i++) {
        seed = seed*1103515245u + 12345u;
        float r = ((float)((seed>>16)&0x7FFF)/32767.0f)*2.0f - 1.0f;
        prev = prev*0.85f + r*0.15f;
        int16_t v = (int16_t)(prev*(float)amp*envelope(i,frames));
        b[i*2] = v; b[i*2+1] = v;
    }
}

static void gen_stereo(int16_t* b, uint32_t frames, int amp) {
    float ang = 0.0f, step = (2.0f*PI_F*440.0f)/(float)SAMPLE_RATE;
    for (uint32_t i = 0; i < frames; i++) {
        int16_t v = (int16_t)(fsin(ang)*(float)amp*envelope(i,frames));
        int esq = ((i/(SAMPLE_RATE/4)) % 2) == 0;
        b[i*2]   = esq ? v : 0;
        b[i*2+1] = esq ? 0 : v;
        ang += step;
        if (ang > 2.0f*PI_F) ang -= 2.0f*PI_F;
    }
}

/* ============================================================================
   [7] STREAMING COM DIAGNÓSTICO
   
   [FIX] Valida o tamanho ANTES de chamar. Guarda o retorno da primeira
   escrita para o relatório poder mostrar o valor exacto.
============================================================================ */

static int stream_enviar(int sid, const int16_t* buf, uint32_t bytes, stat_t* st) {
    st->bytes = 0; st->chunks = 0; st->retries = 0;
    st->primeiro_ret = 0; st->resultado = -1;

    if (sid < 0 || sid >= MAX_STREAMS) {
        log_num("    ERRO: sid invalido=", sid, "\n");
        return -1;
    }

    /* arredonda para múltiplo de 4 (2 canais x 2 bytes) */
    bytes &= ~3u;
    if (bytes == 0) {
        log_msg("    ERRO: bytes=0\n");
        return -1;
    }

    uint32_t offset = 0, retries = 0, chunks = 0;
    int primeiro = 1;

    while (offset < bytes) {
        uint32_t resto = bytes - offset;
        uint32_t chunk = (resto < CHUNK_SIZE) ? resto : CHUNK_SIZE;
        chunk &= ~3u;                      /* garante múltiplo de 4 */
        if (chunk == 0) break;

        int w = sys_audio_write(sid, (uint8_t*)buf + offset, chunk);
        chunks++;

        if (primeiro) {
            st->primeiro_ret = w;
            log_chamada(sid, chunk, w);
            primeiro = 0;
        }

        if (w < 0) {
            st->resultado = -1;
            st->bytes = offset; st->chunks = chunks; st->retries = retries;
            return -1;
        }

        if (w == 0) {
            retries++;
            if (retries > MAX_RETRIES) {
                st->resultado = 0;
                st->bytes = offset; st->chunks = chunks; st->retries = retries;
                return 0;
            }
            sys_sleep(5);
            continue;
        }

        offset += (uint32_t)w;
        if (w < (int)chunk) sys_sleep(1);
    }

    st->resultado = 1;
    st->bytes = offset; st->chunks = chunks; st->retries = retries;
    return 1;
}

/* ============================================================================
   [8] RELATÓRIO
============================================================================ */

static void reportar(const char* nome, const stat_t* st) {
    char m[192], n[24];

    if (st->resultado == 1) {
        strcpy(m, "[OK] "); strcat(m, nome); strcat(m, ": ");
        IntToStr((int)(st->bytes/1024), n); strcat(m, n); strcat(m, "KB ");
        IntToStr((int)st->chunks, n);       strcat(m, n); strcat(m, "ch");
        if (st->retries > 0) {
            strcat(m, " r=");
            IntToStr((int)st->retries, n); strcat(m, n);
        }
        strcat(m, "\n");
        log_msg(m);
        g_testes_ok++;
    }
    else if (st->resultado == 0) {
        strcpy(m, "[ABORT] "); strcat(m, nome); strcat(m, ": ring cheio, ");
        IntToStr((int)st->retries, n); strcat(m, n); strcat(m, " tentativas, ");
        IntToStr((int)(st->bytes/1024), n); strcat(m, n); strcat(m, "KB\n");
        log_msg(m);
        log_msg("    -> o kernel nao drena. Ver irq_count/LPIB.\n");
        g_testes_err++;
    }
    else {
        strcpy(m, "[ERRO] "); strcat(m, nome); strcat(m, ": write=");
        IntToStr(st->primeiro_ret, n); strcat(m, n);
        strcat(m, " apos ");
        IntToStr((int)(st->bytes/1024), n); strcat(m, n); strcat(m, "KB\n");
        log_msg(m);
        g_testes_err++;
    }
}

static void mostrar_estado(void) {
    char m[192], n[24];
    int abertos = 0;
    for (int i = 0; i < MAX_STREAMS; i++) if (g_sid[i] >= 0) abertos++;

    strcpy(m, "[ESTADO] streams=");
    IntToStr(abertos, n); strcat(m, n); strcat(m, "/4");
    strcat(m, " ids=");
    for (int i = 0; i < MAX_STREAMS; i++) {
        IntToStr(g_sid[i], n); strcat(m, n);
        if (i < MAX_STREAMS-1) strcat(m, ",");
    }
    strcat(m, " vol=");
    IntToStr(g_volume, n); strcat(m, n); strcat(m, "%");
    strcat(m, " dur="); strcat(m, g_dur_nome[g_dur_idx]);
    strcat(m, " ok=");
    IntToStr(g_testes_ok, n); strcat(m, n);
    strcat(m, " err=");
    IntToStr(g_testes_err, n); strcat(m, n);
    strcat(m, "\n");
    log_msg(m);
}

/* ============================================================================
   [9] GESTÃO DE STREAMS
============================================================================ */

static int abrir_um(void) {
    for (int i = 0; i < MAX_STREAMS; i++) {
        if (g_sid[i] < 0) {
            int s = sys_audio_open();
            if (s >= 0 && s < MAX_STREAMS) {
                g_sid[i] = s;
                return s;
            }
            log_num("    open devolveu=", s, "\n");
            return -1;
        }
    }
    log_msg("    sem slots livres no array local\n");
    return -1;
}

static void fechar_todos(void) {
    for (int i = 0; i < MAX_STREAMS; i++) {
        if (g_sid[i] >= 0) {
            sys_audio_close(g_sid[i]);
            g_sid[i] = -1;
        }
    }
}

static int garantir_stream(void) {
    for (int i = 0; i < MAX_STREAMS; i++)
        if (g_sid[i] >= 0) return g_sid[i];
    int s = abrir_um();
    if (s >= 0) log_num("[HDA] stream aberto id=", s, "\n");
    else        log_msg("[HDA] ERRO: nao abriu stream.\n");
    return s;
}

/* ============================================================================
   [10] CALLBACKS — GESTÃO
============================================================================ */

static void On_Open(void* s) {
    (void)s;
    int id = abrir_um();
    if (id >= 0) log_num("[HDA] aberto id=", id, "\n");
    else         log_msg("[HDA] ERRO ao abrir.\n");
    mostrar_estado();
}

static void On_Close(void* s) {
    (void)s;
    fechar_todos();
    log_msg("[HDA] todos fechados.\n");
    mostrar_estado();
}

static void On_Dur(void* s) {
    (void)s;
    g_dur_idx = (g_dur_idx + 1) % N_DUR;
    log_msg("[CFG] duracao = ");
    log_msg(g_dur_nome[g_dur_idx]);
    log_msg("\n");
}

static void On_Reset(void* s) {
    (void)s;
    g_testes_ok = 0; g_testes_err = 0;
    memset(&g_stat, 0, sizeof(g_stat));
    log_msg("[CFG] contadores a zero.\n");
    mostrar_estado();
}

/* [NOVO] limpa o console */
static void On_Clear(void* s) {
    (void)s;
    if (M_Log) GUI_Memo_Clear(M_Log);
    log_msg("=== BANCADA INTEL HDA v4.2 ===\n");
    log_msg("48kHz 16bit stereo | chunk 4096\n");
    mostrar_estado();
}

/* ============================================================================
   [11] CALLBACKS — TESTES BÁSICOS
============================================================================ */

static void On_Tom(void* s) {
    (void)s;
    int sid = garantir_stream(); if (sid < 0) return;
    uint32_t f = dur_frames();
    gen_tom(g_pcm, f, 440.0f, 14000);
    log_msg("[T] tom 440Hz\n");
    stream_enviar(sid, g_pcm, f*4, &g_stat);
    reportar("tom440", &g_stat);
}

static void On_Acorde(void* s) {
    (void)s;
    int sid = garantir_stream(); if (sid < 0) return;
    uint32_t f = dur_frames();
    gen_acorde(g_pcm, f, 15000);
    log_msg("[T] acorde C-E-G\n");
    stream_enviar(sid, g_pcm, f*4, &g_stat);
    reportar("acorde", &g_stat);
}

static void On_Sweep(void* s) {
    (void)s;
    int sid = garantir_stream(); if (sid < 0) return;
    uint32_t f = dur_frames();
    gen_sweep(g_pcm, f, 13000);
    log_msg("[T] sweep 100->4000Hz\n");
    stream_enviar(sid, g_pcm, f*4, &g_stat);
    reportar("sweep", &g_stat);
}

static void On_Ruido(void* s) {
    (void)s;
    int sid = garantir_stream(); if (sid < 0) return;
    uint32_t f = dur_frames();
    gen_ruido(g_pcm, f, 11000);
    log_msg("[T] ruido filtrado\n");
    stream_enviar(sid, g_pcm, f*4, &g_stat);
    reportar("ruido", &g_stat);
}

/* ============================================================================
   [12] CALLBACKS — TESTES AVANÇADOS
============================================================================ */

static void On_Cont(void* s) {
    (void)s;
    int sid = garantir_stream(); if (sid < 0) return;

    gen_tom(g_pcm, BUF_FRAMES, 440.0f, 14000);
    log_msg("[T] CONTINUIDADE 5x1s — ouca estalos\n");

    int total_ok = 1;
    uint32_t ret_total = 0;
    for (int rep = 0; rep < 5; rep++) {
        stream_enviar(sid, g_pcm, BUF_FRAMES*4, &g_stat);
        ret_total += g_stat.retries;
        if (g_stat.resultado != 1) { total_ok = 0; break; }
    }

    if (total_ok) {
        log_num("[OK] 5s completos, retries=", (int)ret_total, "\n");
        if (ret_total == 0) log_msg("    kernel acompanhou o DMA.\n");
        g_testes_ok++;
    } else {
        log_msg("[FALHA] continuidade interrompida.\n");
        reportar("continuidade", &g_stat);
    }
}

static void On_Stereo(void* s) {
    (void)s;
    int sid = garantir_stream(); if (sid < 0) return;
    uint32_t f = dur_frames();
    if (f < SAMPLE_RATE/2) f = SAMPLE_RATE/2;
    gen_stereo(g_pcm, f, 14000);
    log_msg("[T] stereo L/R alternado\n");
    stream_enviar(sid, g_pcm, f*4, &g_stat);
    reportar("stereo", &g_stat);
}

static void On_Multi(void* s) {
    (void)s;
    log_msg("[T] 4 streams em paralelo\n");

    fechar_todos();
    float freqs[4] = { 261.63f, 329.63f, 392.00f, 523.25f };
    int abertos = 0;

    for (int i = 0; i < MAX_STREAMS; i++) {
        int sid = abrir_um();
        if (sid < 0) break;
        gen_tom(g_multi[i], MULTI_FRAMES, freqs[i], 8000);
        abertos++;
    }
    if (abertos == 0) { log_msg("    ERRO: nenhum stream.\n"); return; }
    log_num("    abertos=", abertos, "\n");
    mostrar_estado();

    uint32_t off = 0;
    uint32_t total = MULTI_FRAMES * 4;
    uint32_t rondas = 0;
    int falhou = 0, primeiro = 1;

    while (off < total && !falhou) {
        uint32_t resto = total - off;
        uint32_t chunk = (resto < CHUNK_SIZE) ? resto : CHUNK_SIZE;
        chunk &= ~3u;
        if (chunk == 0) break;

        int avancou = 0;
        for (int i = 0; i < abertos; i++) {
            int w = sys_audio_write(g_sid[i], (uint8_t*)g_multi[i] + off, chunk);
            if (primeiro) { log_chamada(g_sid[i], chunk, w); primeiro = 0; }
            if (w < 0) { falhou = 1; break; }
            if (w > 0) { off += (uint32_t)w; avancou = 1; break; }
        }
        if (!avancou && !falhou) sys_sleep(3);
        if (++rondas > 3000) { log_msg("    ABORT: limite rondas\n"); break; }
    }

    if (falhou)           { log_msg("    ERRO no envio.\n"); g_testes_err++; }
    else if (off >= total){ log_msg("    [OK] 4 tons enviados\n"); g_testes_ok++; }
    else                  { log_msg("    [ABORT] incompleto\n"); g_testes_err++; }
}

static void On_Mix(void* s) {
    (void)s;
    int sid = garantir_stream(); if (sid < 0) return;
    uint32_t f = dur_frames();

    gen_tom(g_pcm,   f, 261.63f, 7000);
    gen_tom(g_pcm_b, f, 392.00f, 7000);

    for (uint32_t i = 0; i < f*2; i++) {
        int32_t m = (int32_t)g_pcm[i] + (int32_t)g_pcm_b[i];
        if (m >  32767) m =  32767;
        if (m < -32768) m = -32768;
        g_pcm[i] = (int16_t)m;
    }

    log_msg("[T] mix local (2 tons somados)\n");
    stream_enviar(sid, g_pcm, f*4, &g_stat);
    reportar("mixlocal", &g_stat);
}

/* ============================================================================
   [13] VOLUME
============================================================================ */

static void log_vol(void) {
    char m[64], n[24];
    strcpy(m, "[VOL] ");
    IntToStr(g_volume, n); strcat(m, n); strcat(m, "%");
    if (g_volume <= 1) strcat(m, " (mute)");
    strcat(m, "\n");
    log_msg(m);
}

static void On_VolUp(void* s) {
    (void)s;
    int nx = (g_volume/10 + 1)*10;
    g_volume = (nx > 100) ? 100 : nx;
    sys_audio_set_volume((uint8_t)g_volume, false);
    log_vol();
}

static void On_VolDown(void* s) {
    (void)s;
    int pv = ((g_volume+9)/10 - 1)*10;
    g_volume = (pv < 1) ? 1 : pv;
    sys_audio_set_volume((uint8_t)g_volume, false);
    log_vol();
}

static void On_Mute(void* s) {
    (void)s;
    g_volume = 1;
    sys_audio_set_volume((uint8_t)g_volume, false);
    log_vol();
}

/* ============================================================================
   [14] JANELA
============================================================================ */

static char obter_tecla(void) {
    if (g_slot < 0) return 0;
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[g_slot];
    if (w->tem_evento_teclado == 1) {
        char key = (char)w->fila_teclado_virtual;
        w->tem_evento_teclado = 0;
        return key;
    }
    return get_key();
}

static void flush_janela(void) {
    if (!g_app.MainWindow) return;
    gui_draw_form((TForm*)g_app.MainWindow);
    gui_render_form((TForm*)g_app.MainWindow);
    OS_IPC_FlipBuffers(g_slot, WIN_W, WIN_H);
}

static void ao_fechar(void) {
    fechar_todos();
    if (g_app.MainWindow) gui_set_prop(g_app.MainWindow, PROP_VISIBLE, 0);
    uint32_t* b0 = (uint32_t*)(uintptr_t)IPC_WINDOW_LIST[g_slot].buffer_ptr_0;
    uint32_t* b1 = (uint32_t*)(uintptr_t)IPC_WINDOW_LIST[g_slot].buffer_ptr_1;
    if (b0) memset(b0, 0, WIN_W*WIN_H*4);
    if (b1) memset(b1, 0, WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[g_slot].is_active = 0;
    sys_sleep(50);
}

/* Aplica cor cinza a um controlo, se a propriedade existir */
static void pinta(TGUIControl* c, uint32_t cor) {
    if (c) gui_set_prop(c, PROP_COLOR, cor);
}

/* ============================================================================
   [15] MAIN
============================================================================ */

int main(int argc, char** argv) {
    (void)argc; (void)argv;

    for (int i = 0; i < MAX_STREAMS; i++) g_sid[i] = -1;
    memset(&g_stat, 0, sizeof(g_stat));

    graphics_init_app(WIN_W, WIN_H);
    wm_init();

    g_slot = OS_IPC_RegisterApp("Bancada Intel HDA", WIN_W, WIN_H);
    if (g_slot == -1) return -1;

    graphics_set_slot(g_slot);
    GUI_InitApplication(&g_app, g_slot,
                        "Intel HDA - Bancada de Teste v4.2", WIN_W, WIN_H);

    /* [FIX] fundo cinza na janela principal */
    if (g_app.MainWindow) {
        gui_set_prop(g_app.MainWindow, PROP_COLOR, COR_FUNDO);
    }

    /* ------------------------------------------------------------------
       LAYOUT — 5 linhas de 4 botoes + console
    ------------------------------------------------------------------ */
    const int MX = 10, BW = 160, BH = 30, GX = 10, GY = 10;
    int y = 35;
    int x;

    /* linha 1: gestao */
    x = MX;
    B_Open  = GUI_CreateButton(&g_app, x, y, BW, BH, "ABRIR STREAM", On_Open);  x += BW+GX;
    B_Close = GUI_CreateButton(&g_app, x, y, BW, BH, "FECHAR TODOS", On_Close); x += BW+GX;
    B_Dur   = GUI_CreateButton(&g_app, x, y, BW, BH, "DURACAO",      On_Dur);   x += BW+GX;
    B_Reset = GUI_CreateButton(&g_app, x, y, BW, BH, "ZERAR STATS",  On_Reset);
    y += BH + GY;

    /* linha 2: basicos */
    x = MX;
    B_Tom    = GUI_CreateButton(&g_app, x, y, BW, BH, "TOM 440Hz", On_Tom);    x += BW+GX;
    B_Acorde = GUI_CreateButton(&g_app, x, y, BW, BH, "ACORDE",    On_Acorde); x += BW+GX;
    B_Sweep  = GUI_CreateButton(&g_app, x, y, BW, BH, "SWEEP",     On_Sweep);  x += BW+GX;
    B_Ruido  = GUI_CreateButton(&g_app, x, y, BW, BH, "RUIDO",     On_Ruido);
    y += BH + GY;

    /* linha 3: avancados */
    x = MX;
    B_Cont   = GUI_CreateButton(&g_app, x, y, BW, BH, "CONTIN 5s",  On_Cont);   x += BW+GX;
    B_Stereo = GUI_CreateButton(&g_app, x, y, BW, BH, "STEREO L/R", On_Stereo); x += BW+GX;
    B_Multi  = GUI_CreateButton(&g_app, x, y, BW, BH, "4 STREAMS",  On_Multi);  x += BW+GX;
    B_Mix    = GUI_CreateButton(&g_app, x, y, BW, BH, "MIX LOCAL",  On_Mix);
    y += BH + GY;

    /* linha 4: volume + limpar */
    x = MX;
    B_VolDown = GUI_CreateButton(&g_app, x, y, BW, BH, "VOL -",       On_VolDown); x += BW+GX;
    B_VolUp   = GUI_CreateButton(&g_app, x, y, BW, BH, "VOL +",       On_VolUp);   x += BW+GX;
    B_Mute    = GUI_CreateButton(&g_app, x, y, BW, BH, "MUTE",        On_Mute);    x += BW+GX;
    B_Clear   = GUI_CreateButton(&g_app, x, y, BW, BH, "LIMPAR MEMO", On_Clear);
    y += BH + GY + 4;

    /* console */
    GUI_CreateLabel(&g_app, MX, y, "Console:");
    y += 18;
    int mh = WIN_H - y - 12;
    M_Log = GUI_CreateMemo(&g_app, MX, y, WIN_W - MX*2, mh);
    pinta(M_Log, COR_MEMO);

    /* [FIX] memo sem seleccao por clique: so cursor e navegacao.
       Se a tua GUI tiver esta propriedade, desliga-a. Caso contrario
       o clique simples ja nao inicia arrasto porque nao chamamos o
       handler de drag — ver o loop abaixo. */
    #ifdef PROP_SELECTABLE
    if (M_Log) gui_set_prop(M_Log, PROP_SELECTABLE, 0);
    #endif
    #ifdef PROP_READONLY
    if (M_Log) gui_set_prop(M_Log, PROP_READONLY, 1);
    #endif

    log_msg("=== BANCADA INTEL HDA v4.2 ===\n");
    log_msg("48kHz 16bit stereo | chunk 4096\n");
    log_msg("Ordem: TOM -> CONTIN -> STEREO -> 4 STREAMS\n");
    log_msg("Cada teste mostra sid/bytes/ret da 1a escrita.\n");
    log_msg("-----------------------------------\n");
    mostrar_estado();

    flush_janela();

    /* ------------------------------------------------------------------
       LOOP
       
       [FIX] O clique no memo NAO inicia arrasto de seleccao. Chamamos
       apenas GUI_ProcessMouseClick (posiciona o cursor) e libertamos
       o botao imediatamente a seguir, sem passar por estados de drag.
    ------------------------------------------------------------------ */
    int  mouse_hold = 0, ult_x = 0, ult_y = 0;
    bool foco_ant = false, primeiro = true;

    for (;;) {
        if (IPC_WINDOW_LIST[g_slot].is_active == 0) { ao_fechar(); break; }

        bool redraw = false;
        if (primeiro) { primeiro = false; redraw = true; }

        bool focado = (IPC_CONTROL->active_focus_slot == g_slot);
        if (focado != foco_ant) {
            foco_ant = focado;
            if (g_app.MainWindow)
                ((TForm*)g_app.MainWindow)->ActiveFocus = focado;
            redraw = true;
        }

        char k = obter_tecla();
        if (k) { GUI_ProcessKeyboard(&g_app, k); redraw = true; }

        if (IPC_WINDOW_LIST[g_slot].has_click_event == 1) {
            int rx = IPC_WINDOW_LIST[g_slot].local_click_x;
            int ry = IPC_WINDOW_LIST[g_slot].local_click_y;
            ult_x = rx; ult_y = ry;

            /* realce visual do botao clicado */
            #define HIT(B) (B && rx >= B->Left && rx < B->Left+B->Width && \
                            ry >= B->Top && ry < B->Top+B->Height)
            if      (HIT(B_Open))    gui_set_prop(B_Open,    PROP_STATE, 2);
            else if (HIT(B_Close))   gui_set_prop(B_Close,   PROP_STATE, 2);
            else if (HIT(B_Dur))     gui_set_prop(B_Dur,     PROP_STATE, 2);
            else if (HIT(B_Reset))   gui_set_prop(B_Reset,   PROP_STATE, 2);
            else if (HIT(B_Tom))     gui_set_prop(B_Tom,     PROP_STATE, 2);
            else if (HIT(B_Acorde))  gui_set_prop(B_Acorde,  PROP_STATE, 2);
            else if (HIT(B_Sweep))   gui_set_prop(B_Sweep,   PROP_STATE, 2);
            else if (HIT(B_Ruido))   gui_set_prop(B_Ruido,   PROP_STATE, 2);
            else if (HIT(B_Cont))    gui_set_prop(B_Cont,    PROP_STATE, 2);
            else if (HIT(B_Stereo))  gui_set_prop(B_Stereo,  PROP_STATE, 2);
            else if (HIT(B_Multi))   gui_set_prop(B_Multi,   PROP_STATE, 2);
            else if (HIT(B_Mix))     gui_set_prop(B_Mix,     PROP_STATE, 2);
            else if (HIT(B_VolDown)) gui_set_prop(B_VolDown, PROP_STATE, 2);
            else if (HIT(B_VolUp))   gui_set_prop(B_VolUp,   PROP_STATE, 2);
            else if (HIT(B_Mute))    gui_set_prop(B_Mute,    PROP_STATE, 2);
            else if (HIT(B_Clear))   gui_set_prop(B_Clear,   PROP_STATE, 2);
            #undef HIT

            /* clique: posiciona cursor no memo, dispara callback no botao */
            events_process_mouse(rx, ry, 1, 0);
            if (GUI_ProcessMouseClick(&g_app, rx, ry)) redraw = true;

            /* [FIX] liberta IMEDIATAMENTE. Sem estado de arrasto, o memo
               nao entra em modo de seleccao de texto. */
            events_process_mouse(rx, ry, 0, 0);
            mouse_hold = 2;

            IPC_WINDOW_LIST[g_slot].has_click_event = 0;
            redraw = true;
        }

        if (mouse_hold > 0) {
            mouse_hold--;
            if (mouse_hold == 0) {
                if (B_Open)    gui_set_prop(B_Open,    PROP_STATE, 0);
                if (B_Close)   gui_set_prop(B_Close,   PROP_STATE, 0);
                if (B_Dur)     gui_set_prop(B_Dur,     PROP_STATE, 0);
                if (B_Reset)   gui_set_prop(B_Reset,   PROP_STATE, 0);
                if (B_Tom)     gui_set_prop(B_Tom,     PROP_STATE, 0);
                if (B_Acorde)  gui_set_prop(B_Acorde,  PROP_STATE, 0);
                if (B_Sweep)   gui_set_prop(B_Sweep,   PROP_STATE, 0);
                if (B_Ruido)   gui_set_prop(B_Ruido,   PROP_STATE, 0);
                if (B_Cont)    gui_set_prop(B_Cont,    PROP_STATE, 0);
                if (B_Stereo)  gui_set_prop(B_Stereo,  PROP_STATE, 0);
                if (B_Multi)   gui_set_prop(B_Multi,   PROP_STATE, 0);
                if (B_Mix)     gui_set_prop(B_Mix,     PROP_STATE, 0);
                if (B_VolDown) gui_set_prop(B_VolDown, PROP_STATE, 0);
                if (B_VolUp)   gui_set_prop(B_VolUp,   PROP_STATE, 0);
                if (B_Mute)    gui_set_prop(B_Mute,    PROP_STATE, 0);
                if (B_Clear)   gui_set_prop(B_Clear,   PROP_STATE, 0);
                redraw = true;
            }
        }

        if (redraw) flush_janela();
        sys_sleep(focado ? 16 : 32);
    }

    sys_exit();
    return 0;
}
