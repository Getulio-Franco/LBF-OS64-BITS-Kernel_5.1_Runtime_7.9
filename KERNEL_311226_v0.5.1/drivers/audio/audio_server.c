/*
====================================================================
                    HISTÓRICO DE COLABORAÇÃO
====================================================================
Arquivo: audio_server.c
Versão: 3.0
Data: 17/12/2026
Autor: LBF-OS Team

--------------------------------------------------------------------
MUDANÇAS v3.0 — GUARDAS CONTRA CORRUPÇÃO + DIAGNÓSTICO
--------------------------------------------------------------------
[FIX 1] O LOG PROVOU A CORRUPÇÃO DO STREAM

    [HDA_DIAG] buf_size=4294967295 irq_count=4294967295 is_running=1

    pcm_buffer_size devia ser HDA_TOTAL_BUFFER (32768). Com 0xFFFFFFFF:

        half_frames  = 0xFFFFFFFF / 8 = 536.870.911
        half_samples = 1.073.741.822
        memcpy(target, mixer_buffer, 2.147.483.644)   <- 2 GB!

    O SYS_AUDIO_WRITE chama audio_server_poll ANTES de escrever.
    A syscall nunca retornava -> os botões do app penduravam para
    sempre, sem crash, sem resposta. Exactamente o sintoma observado.

[FIX 2] GUARDAS EM TODOS OS CAMINHOS QUE CALCULAM TAMANHOS

    dma_sane() valida o stream antes de qualquer aritmética:
      - ponteiro não nulo
      - pcm_buffer_size dentro de [4096, 262144]
      - pcm_buffer_size múltiplo de 8 (2 canais x 2 bytes x 2 metades)
      - pcm_virtual_buffers[half] não nulo

    Se falhar, a função RETORNA em vez de copiar gigabytes. O sistema
    continua vivo e o log diz o que está errado.

[FIX 3] DIAGNÓSTICO INSTRUMENTADO

    AS_DBG 1 liga mensagens em cada operação: init, open, write,
    refill, poll. Cada uma mostra os valores reais usados, para ver
    onde divergem do esperado.

    dbg_stream() imprime o estado do DMA uma vez por segundo no poll,
    para apanhar o momento em que pcm_buffer_size se corrompe.

[FIX 4] LIMITES EXPLÍCITOS NOS LOOPS

    Os loops de mistura tinham "j < half_samples" sem tecto. Agora
    half_samples é limitado a MIXER_BUFFER_SIZE antes do loop, mesmo
    que a guarda anterior tenha passado por algum caminho imprevisto.

[FIX 5] memset DO MIXER COM TAMANHO FIXO

    Era memset(mixer_buffer, 0, half_samples * sizeof(int16_t)) — se
    half_samples estivesse errado, limpava além do array. Agora usa
    sizeof(mixer_buffer), que é constante em tempo de compilação.

--------------------------------------------------------------------
MANTIDO DA v2.1/v2.2
--------------------------------------------------------------------
- Buffers ESTÁTICOS alinhados (padrão AC97). PMM não é mapeado no
  PML4 do processo Ring 3; syscalls correm com o CR3 do processo.
- Ring buffer por stream: 16 KB = 8192 amostras estéreo.
- Volume 100% SOFTWARE. Nenhum verbo de hardware na syscall — o
  ganho do codec fica no máximo (0xB07F no boot) e o mixer controla.
- Backpressure: escrita parcial devolve os bytes aceites; o Ring 3
  faz sys_sleep e reenvia o resto.
====================================================================
*/

#include "audio_server.h"
#include "util/string.h"
#include "util/sysutils.h"
#include "drivers/video.h"
#include "hda_volume.h"

/* ============================================================================
   [1] CONFIGURAÇÃO E DIAGNÓSTICO
   
   AS_DBG   0 = silencioso
            1 = regista cada operação com os valores reais
   
   AS_TRACE_POLL  1 = imprime o estado do DMA periodicamente no poll,
                      para apanhar o instante da corrupção
============================================================================ */

#define AS_DBG          0
#define AS_TRACE_POLL   0

/* Limites de sanidade do buffer DMA.
   HDA_TOTAL_BUFFER = 8 páginas * 4096 = 32768. Aceitamos até 256 KB
   para tolerar configurações futuras, mas nada acima disso. */
#define DMA_BUF_MIN     4096u
#define DMA_BUF_MAX     262144u

/* Buffer estático temporário para cópia segura da Ring 3.
   4096 bytes = tamanho máximo de um chunk do template v3.0. */
static int16_t k_write_temp[2048] __attribute__((aligned(4096)));

/* Contadores de diagnóstico */
static uint32_t g_dbg_poll_calls   = 0;
static uint32_t g_dbg_refill_calls = 0;
static uint32_t g_dbg_write_calls  = 0;
static uint32_t g_dbg_guard_hits   = 0;

/* ============================================================================
   [2] HELPERS DE DIAGNÓSTICO
   
   Locais, sem depender de util/string para formatar — assim funcionam
   mesmo que esse módulo esteja com problemas.
============================================================================ */

#if AS_DBG

static void as_str(const char* s) {
    vga_print_string((char*)s, 0, 38);
}

static void as_num(uint32_t v) {
    char b[16];
    int i = 0;
    if (v == 0) { b[i++] = '0'; }
    else {
        char t[16]; int j = 0;
        while (v > 0 && j < 15) { t[j++] = (char)('0' + (v % 10u)); v /= 10u; }
        while (j > 0) b[i++] = t[--j];
    }
    b[i] = '\0';
    vga_print_string(b, 0, 38);
}

static void as_hex(uint32_t v) {
    static const char hx[] = "0123456789ABCDEF";
    char b[12];
    b[0] = '0'; b[1] = 'x';
    for (int k = 0; k < 8; k++) b[2+k] = hx[(v >> ((7-k)*4)) & 0xF];
    b[10] = '\0';
    vga_print_string(b, 0, 38);
}

/* Imprime o estado completo do stream DMA. Usado no init e no trace
   periódico do poll — é aqui que vemos pcm_buffer_size a corromper-se. */
static void dbg_stream(const char* momento, hda_dma_stream_t* d) {
    as_str("[AS_DMA] ");
    as_str(momento);
    as_str("\n");

    if (!d) { as_str("  stream=NULL\n"); return; }

    as_str("  ptr=");        as_hex((uint32_t)(uintptr_t)d);
    as_str(" buf_size=");    as_num(d->pcm_buffer_size);
    as_str(" (hex ");        as_hex(d->pcm_buffer_size);
    as_str(")\n");

    as_str("  is_running="); as_num(d->is_running ? 1u : 0u);
    as_str(" irq_count=");   as_num(d->irq_count);
    as_str(" refill_pend="); as_num(d->refill_pending ? 1u : 0u);
    as_str(" compl_idx=");   as_num(d->completed_index);
    as_str("\n");

    as_str("  vbuf[0]=");    as_hex((uint32_t)(uintptr_t)d->pcm_virtual_buffers[0]);
    as_str(" vbuf[4]=");     as_hex((uint32_t)(uintptr_t)d->pcm_virtual_buffers[HDA_BUFFER_PAGES/2]);
    as_str("\n");
}

#else
#define as_str(x)        ((void)0)
#define as_num(x)        ((void)0)
#define as_hex(x)        ((void)0)
#define dbg_stream(a,b)  ((void)0)
#endif

/* ============================================================================
   [3] GUARDA DE SANIDADE DO STREAM
   
   [FIX 2] Chamada ANTES de qualquer aritmética sobre pcm_buffer_size.
   
   Sem isto, um valor de 0xFFFFFFFF fazia o memcpy tentar copiar 2 GB
   para um buffer de 32 KB — a syscall nunca retornava e o app pendurava.
   
   Devolve 1 se o stream está utilizável, 0 caso contrário.
============================================================================ */

static int dma_sane(hda_dma_stream_t* d, const char* quem) {
    if (!d) {
#if AS_DBG
        as_str("[AS_GUARD] ");
        as_str(quem);
        as_str(": stream NULL\n");
#endif
        g_dbg_guard_hits++;
        return 0;
    }

    uint32_t sz = d->pcm_buffer_size;

    if (sz < DMA_BUF_MIN || sz > DMA_BUF_MAX) {
#if AS_DBG
        as_str("[AS_GUARD] ");
        as_str(quem);
        as_str(": buf_size INVALIDO = ");
        as_num(sz);
        as_str(" (esperado 32768)\n");
#endif
        g_dbg_guard_hits++;
        return 0;
    }

    /* Tem de ser múltiplo de 8: 2 canais * 2 bytes * 2 metades */
    if ((sz & 7u) != 0) {
#if AS_DBG
        as_str("[AS_GUARD] ");
        as_str(quem);
        as_str(": buf_size nao multiplo de 8 = ");
        as_num(sz);
        as_str("\n");
#endif
        g_dbg_guard_hits++;
        return 0;
    }

    return 1;
}

/* Valida o ponteiro de destino de uma metade. */
static int16_t* dma_half_ptr(hda_dma_stream_t* d, uint8_t half) {
    if (!d || half >= 2) return 0;
    uint32_t idx = (uint32_t)half * (HDA_BUFFER_PAGES / 2);
    if (idx >= HDA_BUFFER_PAGES) return 0;
    return d->pcm_virtual_buffers[idx];
}

/* ============================================================================
   [4] INICIALIZAÇÃO
============================================================================ */

bool audio_server_init(audio_server_t* server, hda_dma_stream_t* dma) {
    if (!server || !dma) {
        as_str("[AS_INIT] ERRO: server ou dma NULL\n");
        return false;
    }

    as_str("[AS_INIT] a inicializar servidor\n");
    dbg_stream("no init", dma);

    server->volume_dirty        = false;
    server->pending_volume      = 100;
    server->dma_stream          = dma;
    server->dma_use_second_half = false;
    server->is_initialized      = false;

    for (int i = 0; i < MAX_AUDIO_STREAMS; i++) {
        server->streams[i].active       = false;
        server->streams[i].pid          = 0;
        server->streams[i].volume       = 100;
        server->streams[i].muted        = false;
        server->streams[i].rb_write_pos = 0;
        server->streams[i].rb_read_pos  = 0;
        memset(server->streams[i].ring_buffer, 0,
               sizeof(server->streams[i].ring_buffer));
    }

    /* [FIX 5] sizeof constante, nunca derivado de valor do stream */
    memset(server->mixer_buffer, 0, sizeof(server->mixer_buffer));

    server->is_initialized = true;

    g_dbg_poll_calls   = 0;
    g_dbg_refill_calls = 0;
    g_dbg_write_calls  = 0;
    g_dbg_guard_hits   = 0;

    /* Avisa já se o stream chegou corrompido ao init */
    if (!dma_sane(dma, "init")) {
        as_str("[AS_INIT] AVISO: stream com tamanho invalido JA NO INIT.\n");
        as_str("[AS_INIT] O servidor inicia mas o refill sera recusado.\n");
    }

    vga_print_string("[AUDIO_SRV] Servidor de audio iniciado.\n", 0, 38);
    return true;
}

/* ============================================================================
   [5] GERENCIAMENTO DE STREAMS
============================================================================ */

int audio_server_open_stream(audio_server_t* server, uint32_t pid) {
    if (!server || !server->is_initialized) {
        as_str("[AS_OPEN] ERRO: servidor nao inicializado\n");
        return -1;
    }

    for (int i = 0; i < MAX_AUDIO_STREAMS; i++) {
        if (!server->streams[i].active) {
            server->streams[i].active       = true;
            server->streams[i].pid          = pid;
            server->streams[i].volume       = 100;
            server->streams[i].muted        = false;
            server->streams[i].rb_write_pos = 0;
            server->streams[i].rb_read_pos  = 0;

#if AS_DBG
            as_str("[AS_OPEN] pid=");
            as_num(pid);
            as_str(" -> slot ");
            as_num((uint32_t)i);
            as_str("\n");
#endif
            return i;
        }
    }

    as_str("[AS_OPEN] ERRO: sem slots livres\n");
    return -1;
}

void audio_server_close_stream(audio_server_t* server, int stream_id) {
    if (!server || stream_id < 0 || stream_id >= MAX_AUDIO_STREAMS) return;

#if AS_DBG
    as_str("[AS_CLOSE] slot ");
    as_num((uint32_t)stream_id);
    as_str(" pid=");
    as_num(server->streams[stream_id].pid);
    as_str("\n");
#endif

    server->streams[stream_id].active = false;
    server->streams[stream_id].pid    = 0;
}

/* ============================================================================
   [6] ESCRITA DE DADOS (RING 3 -> KERNEL)
   
   Copia primeiro para o buffer estático do kernel, depois enfileira
   no ring do stream. Devolve os bytes aceites — o Ring 3 reenvia o
   resto após sys_sleep (backpressure do template v3.0).
============================================================================ */

int audio_server_write(audio_server_t* server, int stream_id,
                       const void* user_buffer, uint32_t size_bytes) {
    if (!server || !server->is_initialized) return -1;
    if (stream_id < 0 || stream_id >= MAX_AUDIO_STREAMS) return -1;
    if (!user_buffer || size_bytes == 0 || (size_bytes & 3u) != 0) return -1;
    if (size_bytes > sizeof(k_write_temp)) return -1;

    audio_stream_t* s = &server->streams[stream_id];
    if (!s->active) return -1;

    g_dbg_write_calls++;

    memcpy(k_write_temp, user_buffer, size_bytes);

    uint32_t samples         = size_bytes / sizeof(int16_t);
    uint32_t written_samples = 0;

    for (uint32_t i = 0; i < samples; i++) {
        uint32_t next_pos = (s->rb_write_pos + 1u) % RB_TOTAL_SAMPLES;
        if (next_pos == s->rb_read_pos) break;   /* ring cheio */

        s->ring_buffer[s->rb_write_pos] = k_write_temp[i];
        s->rb_write_pos = next_pos;
        written_samples++;
    }

#if AS_DBG
    /* Só imprime de 64 em 64 chamadas para não inundar o log */
    if ((g_dbg_write_calls & 63u) == 1u) {
        as_str("[AS_WRITE] slot ");
        as_num((uint32_t)stream_id);
        as_str(" pedido=");
        as_num(size_bytes);
        as_str(" aceite=");
        as_num(written_samples * (uint32_t)sizeof(int16_t));
        as_str(" wpos=");
        as_num(s->rb_write_pos);
        as_str(" rpos=");
        as_num(s->rb_read_pos);
        as_str("\n");
    }
#endif

    return (int)(written_samples * sizeof(int16_t));
}

/* ============================================================================
   [7] MISTURA DE UMA METADE
   
   Função comum ao on_irq e ao refill. Recebe half_samples JÁ VALIDADO
   e limitado a MIXER_BUFFER_SIZE.
============================================================================ */

static void mix_into_mixer(audio_server_t* server, uint32_t half_samples) {
    /* [FIX 4] tecto explícito, independente do que o chamador passou */
    if (half_samples > MIXER_BUFFER_SIZE) half_samples = MIXER_BUFFER_SIZE;

    /* [FIX 5] limpa sempre o array inteiro, tamanho constante */
    memset(server->mixer_buffer, 0, sizeof(server->mixer_buffer));

    for (int i = 0; i < MAX_AUDIO_STREAMS; i++) {
        audio_stream_t* s = &server->streams[i];
        if (!s->active || s->muted) continue;

        uint32_t vol = s->volume;
        if (vol > 100u) vol = 100u;

        for (uint32_t j = 0; j < half_samples; j++) {
            int16_t sample = 0;
            if (s->rb_read_pos != s->rb_write_pos) {
                sample = s->ring_buffer[s->rb_read_pos];
                s->rb_read_pos = (s->rb_read_pos + 1u) % RB_TOTAL_SAMPLES;
            }

            int32_t mixed = (int32_t)server->mixer_buffer[j]
                          + ((int32_t)sample * (int32_t)vol) / 100;
            if (mixed >  32767) mixed =  32767;
            if (mixed < -32768) mixed = -32768;
            server->mixer_buffer[j] = (int16_t)mixed;
        }
    }
}

/* ============================================================================
   [8] REGRAVA UMA METADE DO BUFFER DMA
   
   half = 0 -> páginas 0..3   |   half = 1 -> páginas 4..7
   
   [FIX 2] Todas as validações antes de calcular tamanhos.
============================================================================ */

void audio_server_refill_half(audio_server_t* server, uint8_t half) {
    if (!server || !server->is_initialized) return;

    hda_dma_stream_t* d = server->dma_stream;

    /* guarda 1: o stream é utilizável? */
    if (!dma_sane(d, "refill")) return;

    /* guarda 2: o índice da metade é válido? */
    if (half >= 2) {
        as_str("[AS_REFILL] half invalido\n");
        g_dbg_guard_hits++;
        return;
    }

    /* guarda 3: o ponteiro de destino existe? */
    int16_t* target = dma_half_ptr(d, half);
    if (!target) {
        as_str("[AS_REFILL] target NULL para half=");
        as_num(half);
        as_str("\n");
        g_dbg_guard_hits++;
        return;
    }

    /* agora sim: aritmética segura */
    uint32_t half_frames  = d->pcm_buffer_size / (sizeof(int16_t) * SYS_CHANNELS * 2u);
    uint32_t half_samples = half_frames * SYS_CHANNELS;

    /* guarda 4: cabe no mixer e no destino? */
    if (half_samples == 0 || half_samples > MIXER_BUFFER_SIZE) {
        as_str("[AS_REFILL] half_samples fora do limite: ");
        as_num(half_samples);
        as_str(" (max ");
        as_num(MIXER_BUFFER_SIZE);
        as_str(")\n");
        g_dbg_guard_hits++;
        return;
    }

    g_dbg_refill_calls++;

    mix_into_mixer(server, half_samples);

    memcpy(target, server->mixer_buffer, half_samples * sizeof(int16_t));

    extern void hda_dma_sync_cache(void);
    hda_dma_sync_cache();

#if AS_DBG
    if ((g_dbg_refill_calls & 127u) == 1u) {
        as_str("[AS_REFILL] half=");
        as_num(half);
        as_str(" samples=");
        as_num(half_samples);
        as_str(" target=");
        as_hex((uint32_t)(uintptr_t)target);
        as_str(" total=");
        as_num(g_dbg_refill_calls);
        as_str("\n");
    }
#endif
}

/* ============================================================================
   [9] PRIME — preenche as duas metades antes do RUN
   
   NOTA: cada refill faz hda_dma_sync_cache() -> wbinvd. Duas vezes
   seguidas durante o boot causou Guru Meditation no VirtualBox.
   Por isso o kernel NÃO chama isto no arranque; fica disponível para
   ser chamado depois, com o sistema estável, se for necessário.
============================================================================ */

void audio_server_prime(audio_server_t* server) {
    if (!server || !server->is_initialized) return;

    as_str("[AS_PRIME] a preencher as duas metades\n");

    if (!dma_sane(server->dma_stream, "prime")) {
        as_str("[AS_PRIME] abortado: stream invalido\n");
        return;
    }

    audio_server_refill_half(server, 0);
    audio_server_refill_half(server, 1);

    as_str("[AS_PRIME] concluido\n");
}

/* ============================================================================
   [10] POLLING PERIÓDICO
   
   Chamado no loop do kernel e no início do SYS_AUDIO_WRITE.
   
   Se houve IRQ, regrava a metade que o hardware libertou. Se ainda
   não houve nenhuma IRQ (arranque, ou IRQ não configurada), alterna
   cegamente — comportamento de fallback do driver original.
============================================================================ */

void audio_server_poll(audio_server_t* server) {
    if (!server || !server->is_initialized || !server->dma_stream) return;

    hda_dma_stream_t* d = server->dma_stream;

    g_dbg_poll_calls++;

#if AS_DBG && AS_TRACE_POLL
    /* De 512 em 512 chamadas imprime o estado — apanha o momento em
       que pcm_buffer_size se corrompe, se isso acontecer a meio. */
    if ((g_dbg_poll_calls & 511u) == 1u) {
        as_str("[AS_POLL] chamada ");
        as_num(g_dbg_poll_calls);
        as_str(" guards=");
        as_num(g_dbg_guard_hits);
        as_str("\n");
        dbg_stream("trace periodico", d);
    }
#endif

    /* Volume de hardware pendente: aplica em contexto de kernel.
       Actualmente o set_volume é 100% software, portanto este ramo
       raramente dispara — mantido por compatibilidade. */
    if (server->volume_dirty && d->codec) {
        server->volume_dirty = false;
        hda_codec_set_volume(d->codec, server->pending_volume);
        as_str("[AS_POLL] volume de hardware aplicado\n");
    }

    /* [FIX 2] valida ANTES de olhar para is_running ou irq_count,
       porque esses campos podem estar corrompidos junto com o tamanho. */
    if (!dma_sane(d, "poll")) return;

    if (!d->is_running) return;

    if (d->irq_count > 0u) {
        /* Houve IRQ real: regrava só quando o hardware autoriza */
        if (d->refill_pending) {
            d->refill_pending = false;
            uint8_t idx = d->completed_index;
            if (idx < 2) {
                audio_server_refill_half(server, idx);
            } else {
                as_str("[AS_POLL] completed_index invalido: ");
                as_num(idx);
                as_str("\n");
                g_dbg_guard_hits++;
            }
        }
    } else {
        /* Fallback: nenhuma IRQ chegou ainda. Alterna as metades.
           Isto NÃO é sincronizado com o hardware — pode escrever na
           metade que ele está a ler. É o comportamento original. */
        uint8_t h = server->dma_use_second_half ? 1u : 0u;
        audio_server_refill_half(server, h);
        server->dma_use_second_half = !server->dma_use_second_half;
    }
}

/* ============================================================================
   [11] CALLBACK DE IRQ (mantido por compatibilidade)
   
   O driver actual usa o poll em vez deste callback. Se um dia a IRQ
   passar a chamar directamente, este caminho também está protegido.
============================================================================ */

void audio_server_on_irq(audio_server_t* server) {
    if (!server || !server->is_initialized || !server->dma_stream) return;

    hda_dma_stream_t* d = server->dma_stream;
    if (!dma_sane(d, "on_irq")) return;

    uint8_t h = server->dma_use_second_half ? 1u : 0u;
    audio_server_refill_half(server, h);
    server->dma_use_second_half = !server->dma_use_second_half;
}

/* ============================================================================
   [12] CONTROLE DE VOLUME — 100% SOFTWARE
   
   NENHUM verbo de hardware aqui. O ganho do codec fica no máximo
   (0xB07F aplicado no boot pelo hda_codec_init) e o mixer controla
   tudo por multiplicação das amostras.
   
   Isto elimina o Page Fault de CORB/MMIO quando a syscall corre com
   o CR3 do processo Ring 3, que não mapeia o BAR do HDA.
============================================================================ */

void audio_server_set_volume(audio_server_t* server, uint8_t percent, bool mute) {
    if (!server || !server->is_initialized) return;
    if (percent > 100u) percent = 100u;

    for (int i = 0; i < MAX_AUDIO_STREAMS; i++) {
        server->streams[i].volume = percent;
        server->streams[i].muted  = mute || (percent == 0u);
    }

#if AS_DBG
    as_str("[AS_VOL] ");
    as_num(percent);
    as_str("% mute=");
    as_num(mute ? 1u : 0u);
    as_str("\n");
#endif
}
