/**
 * ============================================================================
 * HDA_CODEC.C — DESCOBERTA E CONFIGURACAO DO CODEC INTEL HDA
 * LBF-OS64  |  v2.0
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * [FIX 2.0-A] CONNECTION LIST COM LONG FORM
 * ---------------------------------------------------------------------------
 * O parametro CONN_LIST devolve:
 *     bit 7    = long form (entradas de 32 bits em vez de 8)
 *     bits 6:0 = quantidade de entradas
 *
 * O codigo antigo fazia apenas (resp & 0xFF), ignorando o bit 7, e lia
 * sempre 4 bytes como se fossem 4 nodes de 8 bits. Com listas longas
 * os nodes eram interpretados errados e o PIN podia ficar ligado a
 * um widget que nao e o DAC.
 *
 * Agora detecta o formato e le correctamente. Tambem percorre TODAS as
 * entradas (em grupos de 4 ou 1, conforme o formato) em vez de so as
 * primeiras 4.
 *
 * ---------------------------------------------------------------------------
 * [FIX 2.0-B] FALLBACK DO PIN FICA VISIVEL
 * ---------------------------------------------------------------------------
 * Se nenhum PIN com capacidade de saida fosse encontrado, o codigo
 * inventava: pin_node = dac_node + 1. Esse node pode ser um mixer, um
 * selector, ou nem existir — os verbs iam para o sitio errado e
 * falhavam silenciosamente.
 *
 * Mantido por compatibilidade (alguns codecs reportam mal os caps),
 * mas agora marca pin_foi_inventado e avisa no log.
 *
 * ---------------------------------------------------------------------------
 * [FIX 2.0-C] VERIFICACAO POR LEITURA DE VOLTA
 * ---------------------------------------------------------------------------
 * Cada configuracao critica e confirmada com o verbo GET correspondente:
 *     SET_POWER_STATE  -> GET_POWER_STATE
 *     SET_PIN_CTL      -> GET_PIN_CTL
 *     SET_CONNECT      -> GET_CONN_SEL
 *     SET_FORMAT       -> GET_FORMAT
 *     SET_STREAM       -> GET_STREAM
 *
 * Se o valor lido diferir do escrito, o log diz. Antes escreviamos e
 * assumiamos sucesso — foi por isso que o problema do DMA demorou a
 * ser localizado.
 *
 * ---------------------------------------------------------------------------
 * [FIX 2.0-D] PROCURA DO PIN PREFERE O QUE ESTA LIGADO AO DAC
 * ---------------------------------------------------------------------------
 * O codigo escolhia o PRIMEIRO PIN com bit OUT. Num codec com varios
 * jacks (headphone, line-out, speaker) isso podia escolher um que nao
 * tem o nosso DAC na lista de conexoes.
 *
 * Agora guarda todos os candidatos e prefere aquele cuja connection
 * list contem o DAC escolhido. Se nenhum tiver, usa o primeiro e avisa.
 *
 * ---------------------------------------------------------------------------
 * MANTIDO
 * ---------------------------------------------------------------------------
 * Sequencia: vendor -> AFG -> widgets -> D0 -> PIN OUT -> EAPD ->
 *            connection select -> amplificadores.
 * Formato 48 kHz / 16-bit / stereo (0x0011).
 * Ganho 0..127 mapeado de 0..100%.
 * ============================================================================
 */

#include "hda_codec.h"
#include "util/sysutils.h"
#include "drivers/proc.h"

/* ============================================================================
   [1] HELPERS DE DIAGNOSTICO
   
   Locais, sem depender de util/string para formatar. Assim funcionam
   mesmo que esse modulo esteja com problemas.
============================================================================ */

#if HDA_CODEC_DBG

static void cd_str(const char* s) {
    vga_print_string((char*)s, 0, 38);
}

static void cd_num(uint32_t v) {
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

static void cd_hex(uint32_t v) {
    static const char hx[] = "0123456789ABCDEF";
    char b[12];
    b[0] = '0'; b[1] = 'x';
    for (int k = 0; k < 8; k++) b[2+k] = hx[(v >> ((7-k)*4)) & 0xF];
    b[10] = '\0';
    vga_print_string(b, 0, 38);
}

#else
#define cd_str(x)  ((void)0)
#define cd_num(x)  ((void)0)
#define cd_hex(x)  ((void)0)
#endif

/* ============================================================================
   [2] CONSTRUCAO E ENVIO DE VERBOS
============================================================================ */

uint32_t hda_make_verb(uint32_t node, uint32_t verb, uint32_t payload) {
    uint32_t n = (node & 0x7Fu) << 20;

    if (verb <= 0xFu) {
        /* formato de 4 bits: payload de 16 bits */
        return n | ((verb & 0x0Fu) << 16) | (payload & 0xFFFFu);
    }
    /* formato de 12 bits: payload de 8 bits */
    return n | ((verb & 0xFFFu) << 8) | (payload & 0xFFu);
}

/* Envia um verbo SET e conta para estatistica. */
static bool cd_set(hda_codec_t* c, uint8_t node, uint32_t verb, uint32_t payload) {
    uint32_t dummy = 0;
    c->verbs_enviados++;
    bool ok = hda_send_verb(c->ring, c->codec_addr,
                            hda_make_verb(node, verb, payload), &dummy);
    if (!ok) c->verbs_falhados++;
    return ok;
}

/* Envia um verbo GET e devolve a resposta. 0xFFFFFFFF em falha. */
static uint32_t cd_get(hda_codec_t* c, uint8_t node, uint32_t verb, uint32_t payload) {
    uint32_t resp = 0;
    c->verbs_enviados++;
    if (!hda_send_verb(c->ring, c->codec_addr,
                       hda_make_verb(node, verb, payload), &resp)) {
        c->verbs_falhados++;
        return 0xFFFFFFFFu;
    }
    return resp;
}

/* GET_PARAMETER no node 0 (root) ou num widget. */
static uint32_t hda_get_param(hda_corb_rirb_t* ring, uint8_t cad,
                              uint8_t node, uint8_t param) {
    uint32_t response = 0;
    if (!hda_send_verb(ring, cad, hda_make_verb(node, HDA_VERB_GET_PARAM, param),
                       &response)) {
        return 0xFFFFFFFFu;
    }
    return response;
}

/* ============================================================================
   [3] CONNECTION LIST
   
   [FIX 2.0-A] Trata o bit 7 (long form) e percorre todas as entradas.
   
   Formato curto: cada GET devolve 4 nodes de 8 bits.
   Formato longo: cada GET devolve 1 node de 32 bits (com flags nos
                  bits superiores, o node esta em [7:0]).
============================================================================ */

#define MAX_PIN_CANDIDATOS 8

typedef struct {
    uint8_t node;
    uint8_t idx_do_dac;      /* indice na lista onde o DAC aparece, -1 se ausente */
    uint8_t total_conn;
    bool    tem_dac;
} pin_candidato_t;

/* Devolve o indice do DAC na connection list do PIN, ou -1. */
static int cd_find_dac_in_conn(hda_codec_t* c, uint8_t pin, uint8_t dac,
                               uint8_t* out_total) {
    uint32_t len = cd_get(c, pin, HDA_VERB_GET_PARAM, HDA_PAR_CONN_LIST);
    if (len == 0xFFFFFFFFu) return -1;

    bool     longa = (len & 0x80u) != 0;
    uint32_t count = len & 0x7Fu;
    if (out_total) *out_total = (uint8_t)count;

    if (count == 0) return -1;

#if HDA_CODEC_DBG
    cd_str("    pin ");
    cd_num(pin);
    cd_str(" conn_list: ");
    cd_num(count);
    cd_str(longa ? " entradas (long form)\n" : " entradas (short form)\n");
#endif

    if (longa) {
        /* uma entrada por verbo */
        for (uint32_t i = 0; i < count && i < 64u; i++) {
            uint32_t e = cd_get(c, pin, HDA_VERB_GET_CONNECT, i);
            if (e == 0xFFFFFFFFu) continue;
            uint8_t node = (uint8_t)(e & 0xFFu);
#if HDA_CODEC_VERBOSE
            cd_str("      [");
            cd_num(i);
            cd_str("] = ");
            cd_num(node);
            cd_str("\n");
#endif
            if (node == dac) return (int)i;
        }
    } else {
        /* quatro entradas por verbo */
        for (uint32_t base = 0; base < count; base += 4u) {
            uint32_t e = cd_get(c, pin, HDA_VERB_GET_CONNECT, base);
            if (e == 0xFFFFFFFFu) continue;
            for (uint32_t k = 0; k < 4u && (base + k) < count; k++) {
                uint8_t node = (uint8_t)((e >> (k * 8u)) & 0xFFu);
#if HDA_CODEC_VERBOSE
                cd_str("      [");
                cd_num(base + k);
                cd_str("] = ");
                cd_num(node);
                cd_str("\n");
#endif
                if (node == dac) return (int)(base + k);
            }
        }
    }
    return -1;
}

/* ============================================================================
   [4] INICIALIZACAO — DESCOBERTA E CONFIGURACAO
============================================================================ */

bool hda_codec_init(hda_codec_t* c, hda_corb_rirb_t* ring, uint8_t cad) {
    if (!c || !ring || !ring->is_initialized) {
        cd_str("[CODEC] parametros invalidos\n");
        return false;
    }

    /* zera tudo, incluindo os contadores de diagnostico */
    c->ring             = ring;
    c->codec_addr       = cad;
    c->vendor_id        = 0;
    c->afg_node         = 0;
    c->dac_node         = 0;
    c->pin_node         = 0;
    c->is_initialized   = false;
    c->widgets_varridos = 0;
    c->dacs_encontrados = 0;
    c->pins_saida       = 0;
    c->conn_index_usado = 0;
    c->pin_foi_inventado= false;
    c->eapd_aplicado    = false;
    c->volume_actual    = 0;
    c->verbs_enviados   = 0;
    c->verbs_falhados   = 0;

    cd_str("[CODEC] ---- init no CAD ");
    cd_num(cad);
    cd_str(" ----\n");

    /* ================================================================
       PASSO 1: handshake do vendor ID
    ================================================================ */
    cd_str("[CODEC 1] vendor ID (handshake)\n");
    uint32_t vendor = 0;
    for (int attempt = 0; attempt < 5; attempt++) {
        vendor = hda_get_param(ring, cad, 0, HDA_PAR_VENDOR_ID);
        if (vendor != 0 && vendor != 0xFFFFFFFFu) break;
        cd_str("  tentativa ");
        cd_num((uint32_t)(attempt + 1));
        cd_str(" falhou, a repetir\n");
        sys_sleep(10);
    }
    if (vendor == 0xFFFFFFFFu || vendor == 0) {
        cd_str("[CODEC 1] FALHOU: codec nao responde\n");
        return false;
    }
    c->vendor_id = vendor;
    cd_str("  vendor=");
    cd_hex(vendor);
    cd_str("  OK\n");

    /* ================================================================
       PASSO 2: descobrir o AFG
    ================================================================ */
    cd_str("[CODEC 2] procurar Audio Function Group\n");
    uint32_t nc = hda_get_param(ring, cad, 0, HDA_PAR_NODE_COUNT);
    if (nc == 0xFFFFFFFFu) {
        cd_str("[CODEC 2] FALHOU: NODE_COUNT do root\n");
        return false;
    }

    uint8_t start = (uint8_t)((nc >> 16) & 0xFFu);
    uint8_t total = (uint8_t)(nc & 0xFFu);
    cd_str("  root: start=");
    cd_num(start);
    cd_str(" count=");
    cd_num(total);
    cd_str("\n");

    for (uint8_t i = 0; i < total; i++) {
        uint8_t nid = (uint8_t)(start + i);
        uint32_t fg = hda_get_param(ring, cad, nid, HDA_PAR_FG_TYPE);
        if (fg == 0xFFFFFFFFu) continue;
        uint8_t tipo = (uint8_t)(fg & 0x7Fu);
#if HDA_CODEC_VERBOSE
        cd_str("  node ");
        cd_num(nid);
        cd_str(" fg_type=");
        cd_num(tipo);
        cd_str("\n");
#endif
        if (tipo == 0x01u) { c->afg_node = nid; break; }
    }
    if (c->afg_node == 0) {
        cd_str("[CODEC 2] FALHOU: nenhum AFG\n");
        return false;
    }
    cd_str("  AFG=");
    cd_num(c->afg_node);
    cd_str("  OK\n");

    /* ================================================================
       PASSO 3: varrer widgets
       
       [FIX 2.0-D] Guarda todos os PINs com saida e prefere o que tem
       o DAC na sua connection list.
    ================================================================ */
    cd_str("[CODEC 3] varrer widgets do AFG\n");
    uint32_t an = hda_get_param(ring, cad, c->afg_node, HDA_PAR_NODE_COUNT);
    if (an == 0xFFFFFFFFu) {
        cd_str("[CODEC 3] FALHOU: NODE_COUNT do AFG\n");
        return false;
    }

    uint8_t w_start = (uint8_t)((an >> 16) & 0xFFu);
    uint8_t w_count = (uint8_t)(an & 0xFFu);
    cd_str("  widgets: start=");
    cd_num(w_start);
    cd_str(" count=");
    cd_num(w_count);
    cd_str("\n");

    pin_candidato_t cand[MAX_PIN_CANDIDATOS];
    int n_cand = 0;
    uint8_t primeiro_dac = 0;

    for (uint8_t i = 0; i < w_count; i++) {
        uint8_t wid = (uint8_t)(w_start + i);
        uint32_t wcaps = hda_get_param(ring, cad, wid, HDA_PAR_WIDGET_CAP);
        if (wcaps == 0xFFFFFFFFu) continue;

        c->widgets_varridos++;
        uint8_t wtype = (uint8_t)((wcaps >> 20) & 0xFu);

#if HDA_CODEC_VERBOSE
        cd_str("    widget ");
        cd_num(wid);
        cd_str(" type=");
        cd_num(wtype);
        cd_str(" caps=");
        cd_hex(wcaps);
        cd_str("\n");
#endif

        if (wtype == WIDGET_TYPE_AUDIO_OUTPUT) {
            c->dacs_encontrados++;
            if (primeiro_dac == 0) primeiro_dac = wid;
        }
        else if (wtype == WIDGET_TYPE_PIN_COMPLEX) {
            uint32_t pcap = hda_get_param(ring, cad, wid, HDA_PAR_PIN_CAP);
            if (pcap == 0xFFFFFFFFu) continue;
            if (!(pcap & PIN_CAP_OUTPUT)) continue;

            c->pins_saida++;
            if (n_cand < MAX_PIN_CANDIDATOS) {
                cand[n_cand].node       = wid;
                cand[n_cand].tem_dac    = false;
                cand[n_cand].idx_do_dac = 0;
                cand[n_cand].total_conn = 0;
                n_cand++;
            }
        }
    }

    cd_str("  varridos=");
    cd_num(c->widgets_varridos);
    cd_str(" DACs=");
    cd_num(c->dacs_encontrados);
    cd_str(" PINs c/ saida=");
    cd_num(c->pins_saida);
    cd_str("\n");

    if (primeiro_dac == 0) {
        cd_str("[CODEC 3] FALHOU: nenhum Audio Output (DAC)\n");
        return false;
    }
    c->dac_node = primeiro_dac;
    cd_str("  DAC escolhido=");
    cd_num(c->dac_node);
    cd_str("\n");

    /* ---- escolher o PIN que esta ligado ao DAC ---- */
    if (n_cand == 0) {
        /* [FIX 2.0-B] fallback visivel */
        c->pin_node = (uint8_t)(c->dac_node + 1);
        c->pin_foi_inventado = true;
        cd_str("  AVISO: nenhum PIN com saida. A usar dac+1=");
        cd_num(c->pin_node);
        cd_str(" (pode nao existir!)\n");
    } else {
        cd_str("  a verificar qual PIN escuta o DAC ");
        cd_num(c->dac_node);
        cd_str("\n");

        int melhor = -1;
        for (int k = 0; k < n_cand; k++) {
            uint8_t tot = 0;
            int idx = cd_find_dac_in_conn(c, cand[k].node, c->dac_node, &tot);
            cand[k].total_conn = tot;
            if (idx >= 0) {
                cand[k].tem_dac    = true;
                cand[k].idx_do_dac = (uint8_t)idx;
                if (melhor < 0) melhor = k;
                cd_str("    pin ");
                cd_num(cand[k].node);
                cd_str(" TEM o DAC no indice ");
                cd_num((uint32_t)idx);
                cd_str("\n");
            } else {
                cd_str("    pin ");
                cd_num(cand[k].node);
                cd_str(" nao tem o DAC\n");
            }
        }

        if (melhor >= 0) {
            c->pin_node         = cand[melhor].node;
            c->conn_index_usado = cand[melhor].idx_do_dac;
            cd_str("  PIN escolhido=");
            cd_num(c->pin_node);
            cd_str(" conn_idx=");
            cd_num(c->conn_index_usado);
            cd_str("  OK\n");
        } else {
            c->pin_node         = cand[0].node;
            c->conn_index_usado = 0;
            cd_str("  AVISO: nenhum PIN lista o DAC. A usar o primeiro=");
            cd_num(c->pin_node);
            cd_str(" idx=0\n");
        }
    }

    /* ================================================================
       PASSO 4: power state D0
    ================================================================ */
    cd_str("[CODEC 4] power state D0\n");
    cd_set(c, c->afg_node, HDA_VERB_SET_POWER_STATE, 0x00);
    cd_set(c, c->dac_node, HDA_VERB_SET_POWER_STATE, 0x00);
    cd_set(c, c->pin_node, HDA_VERB_SET_POWER_STATE, 0x00);
    sys_sleep(10);

#if HDA_CODEC_VERIFY
    {
        uint32_t pa = cd_get(c, c->afg_node, HDA_VERB_GET_POWER, 0);
        uint32_t pd = cd_get(c, c->dac_node, HDA_VERB_GET_POWER, 0);
        uint32_t pp = cd_get(c, c->pin_node, HDA_VERB_GET_POWER, 0);
        cd_str("  power lido: afg=");
        cd_hex(pa);
        cd_str(" dac=");
        cd_hex(pd);
        cd_str(" pin=");
        cd_hex(pp);
        cd_str(((pa & 0xFu) == 0 && (pd & 0xFu) == 0 && (pp & 0xFu) == 0)
               ? "  D0 OK\n" : "  >>> NAO ESTA EM D0\n");
    }
#endif

    /* ================================================================
       PASSO 5: PIN widget control — OUT enable
    ================================================================ */
    cd_str("[CODEC 5] PIN OUT enable\n");
    cd_set(c, c->pin_node, HDA_VERB_SET_PIN_CTL, PIN_CTL_OUT_ENABLE);

#if HDA_CODEC_VERIFY
    {
        uint32_t pc = cd_get(c, c->pin_node, HDA_VERB_GET_PIN_CTL, 0);
        cd_str("  pin_ctl lido=");
        cd_hex(pc);
        cd_str(" OUT=");
        cd_num((pc >> 6) & 1u);
        cd_str((pc & PIN_CTL_OUT_ENABLE) ? "  OK\n" : "  >>> OUT DESLIGADO\n");
    }
#endif

    /* ---- EAPD: amplificador externo, se existir ---- */
    {
        uint32_t pcap = hda_get_param(ring, cad, c->pin_node, HDA_PAR_PIN_CAP);
        if (pcap != 0xFFFFFFFFu && (pcap & PIN_CAP_EAPD)) {
            cd_set(c, c->pin_node, HDA_VERB_SET_EAPD, 0x02);
            c->eapd_aplicado = true;
            cd_str("  EAPD ligado (amplificador externo)\n");
        } else {
            cd_str("  sem EAPD neste PIN\n");
        }
    }

    /* ================================================================
       PASSO 6: connection select
    ================================================================ */
    cd_str("[CODEC 6] PIN connection select\n");
    cd_set(c, c->pin_node, HDA_VERB_SET_CONNECT, c->conn_index_usado);

#if HDA_CODEC_VERIFY
    {
        uint32_t sel = cd_get(c, c->pin_node, HDA_VERB_GET_CONN_SEL, 0);
        cd_str("  conn_sel lido=");
        cd_num(sel & 0xFFu);
        cd_str(" esperado=");
        cd_num(c->conn_index_usado);
        cd_str(((sel & 0xFFu) == c->conn_index_usado) ? "  OK\n" : "  >>> DIFERE\n");
    }
#endif

    /* ================================================================
       PASSO 7: amplificadores unmute a 100%
    ================================================================ */
    cd_str("[CODEC 7] amplificadores\n");
    c->is_initialized = true;      /* set_volume exige isto */
    hda_codec_set_volume(c, 100);

    cd_str("[CODEC] init concluido: verbs=");
    cd_num(c->verbs_enviados);
    cd_str(" falhados=");
    cd_num(c->verbs_falhados);
    cd_str("\n");

    return true;
}

/* ============================================================================
   [5] LIGAR O DAC AO STREAM DMA
   
   Chamado pelo hda_dma_init. Sem isto o conversor nao sabe de que
   stream ler — o DMA corre mas o codec ignora e nao sai som.
============================================================================ */

bool hda_setup_dac_stream(hda_codec_t* c, uint8_t stream_id, uint16_t format) {
    if (!c || !c->ring || !c->is_initialized) {
        cd_str("[CODEC_STREAM] codec nao inicializado\n");
        return false;
    }
    if (stream_id == 0 || stream_id > 0x0Fu) {
        cd_str("[CODEC_STREAM] stream_id invalido: ");
        cd_num(stream_id);
        cd_str(" (valido 1..15)\n");
        return false;
    }

    cd_str("[CODEC_STREAM] DAC ");
    cd_num(c->dac_node);
    cd_str(" <- stream ");
    cd_num(stream_id);
    cd_str(" fmt=");
    cd_hex(format);
    cd_str("\n");

    /* formato */
    if (!cd_set(c, c->dac_node, HDA_VERB_SET_FORMAT, format)) {
        cd_str("[CODEC_STREAM] FALHOU: SET_FORMAT\n");
        return false;
    }

    /* stream tag no nibble alto, canal 0 no baixo */
    uint32_t payload = ((uint32_t)(stream_id & 0x0Fu) << 4);
    if (!cd_set(c, c->dac_node, HDA_VERB_SET_STREAM, payload)) {
        cd_str("[CODEC_STREAM] FALHOU: SET_STREAM\n");
        return false;
    }

#if HDA_CODEC_VERIFY
    {
        uint32_t fmt = cd_get(c, c->dac_node, HDA_VERB_GET_FORMAT, 0);
        uint32_t sc  = cd_get(c, c->dac_node, HDA_VERB_GET_STREAM, 0);

        cd_str("  format lido=");
        cd_hex(fmt);
        cd_str(((fmt & 0xFFFFu) == format) ? "  OK\n" : "  >>> DIFERE\n");

        cd_str("  stream_channel lido=");
        cd_hex(sc);
        cd_str(" stream=");
        cd_num((sc >> 4) & 0xFu);
        cd_str(" ch=");
        cd_num(sc & 0xFu);
        cd_str((((sc >> 4) & 0xFu) == stream_id) ? "  OK\n" : "  >>> SEM STREAM\n");
    }
#endif

    return true;
}

/* ============================================================================
   [6] VOLUME NOS AMPLIFICADORES
   
   Payload 0xB000 = SET_OUTPUT | SET_LEFT | SET_RIGHT.
   Ganho em 7 bits (0..127), mute no bit 7.
   
   Aplicado ao DAC e ao PIN — ambos tem amplificador na maioria dos
   codecs, e qualquer um deles em mute silencia a saida.
============================================================================ */

void hda_codec_set_volume(hda_codec_t* c, uint8_t percent) {
    if (!c || !c->ring) return;
    if (percent > 100u) percent = 100u;

    uint32_t gain = ((uint32_t)percent * 127u) / 100u;
    uint32_t payload = AMP_PAYLOAD_BOTH_OUT | (gain & AMP_GAIN_MASK);

    /* Se percent for 0, aplica mute explicito em vez de ganho 0.
       Alguns codecs tratam ganho 0 como -inf dB mas continuam a passar
       ruido de fundo; o mute corta de verdade. */
    if (percent == 0) payload |= AMP_MUTE;

    cd_str("[CODEC_VOL] ");
    cd_num(percent);
    cd_str("% gain=");
    cd_num(gain);
    cd_str(" payload=");
    cd_hex(payload);
    cd_str("\n");

    if (!cd_set(c, c->dac_node, HDA_VERB_SET_AMP_GAIN, payload))
        cd_str("  AVISO: SET_AMP no DAC falhou\n");

    if (!cd_set(c, c->pin_node, HDA_VERB_SET_AMP_GAIN, payload))
        cd_str("  AVISO: SET_AMP no PIN falhou\n");

    c->volume_actual = percent;
}

/* ============================================================================
   [7] DUMP PARA DIAGNOSTICO EXTERNO
============================================================================ */

void hda_codec_dump(const hda_codec_t* c, const char* momento) {
#if HDA_CODEC_DBG
    cd_str("[CODEC_DUMP] ---- ");
    cd_str(momento ? momento : "");
    cd_str(" ----\n");

    if (!c) { cd_str("  codec=NULL\n"); return; }

    cd_str("  CAD=");        cd_num(c->codec_addr);
    cd_str(" vendor=");      cd_hex(c->vendor_id);
    cd_str(" init=");        cd_num(c->is_initialized ? 1u : 0u);
    cd_str("\n");

    cd_str("  afg=");        cd_num(c->afg_node);
    cd_str(" dac=");         cd_num(c->dac_node);
    cd_str(" pin=");         cd_num(c->pin_node);
    cd_str(c->pin_foi_inventado ? "  (PIN INVENTADO!)\n" : "\n");

    cd_str("  widgets=");    cd_num(c->widgets_varridos);
    cd_str(" dacs=");        cd_num(c->dacs_encontrados);
    cd_str(" pins_out=");    cd_num(c->pins_saida);
    cd_str(" conn_idx=");    cd_num(c->conn_index_usado);
    cd_str("\n");

    cd_str("  eapd=");       cd_num(c->eapd_aplicado ? 1u : 0u);
    cd_str(" vol=");         cd_num(c->volume_actual);
    cd_str(" verbs=");       cd_num(c->verbs_enviados);
    cd_str(" falhas=");      cd_num(c->verbs_falhados);
    cd_str("\n");

    if (c->is_initialized && c->ring) {
        hda_codec_t* m = (hda_codec_t*)c;
        uint32_t sc  = cd_get(m, c->dac_node, HDA_VERB_GET_STREAM, 0);
        uint32_t fmt = cd_get(m, c->dac_node, HDA_VERB_GET_FORMAT, 0);
        uint32_t pc  = cd_get(m, c->pin_node, HDA_VERB_GET_PIN_CTL, 0);
        uint32_t sel = cd_get(m, c->pin_node, HDA_VERB_GET_CONN_SEL, 0);

        cd_str("  HW: stream=");  cd_num((sc >> 4) & 0xFu);
        cd_str(" fmt=");          cd_hex(fmt & 0xFFFFu);
        cd_str(" pin_out=");      cd_num((pc >> 6) & 1u);
        cd_str(" conn_sel=");     cd_num(sel & 0xFFu);
        cd_str("\n");
    }
#else
    (void)c; (void)momento;
#endif
}
