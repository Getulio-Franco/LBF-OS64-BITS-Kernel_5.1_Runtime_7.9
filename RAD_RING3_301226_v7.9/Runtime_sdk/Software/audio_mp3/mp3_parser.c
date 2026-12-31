/* ============================================================================
   MP3_PARSER.C — CONTENTOR MPEG AUDIO
   Projeto: AUDIO PLAYER LBF · modulo audio_mp3
   
   ---------------------------------------------------------------------------
   PAPEL
   ---------------------------------------------------------------------------
   Parsear o contentor: headers, indice de frames, Xing/VBRI, duracao.
   NAO descodifica audio (isso e o mp3_motor) e NAO desenha nada.
   
   ---------------------------------------------------------------------------
   PRINCIPIO: MINIMIZAR SYSCALLS
   ---------------------------------------------------------------------------
   sys_fat_read_at percorre a cadeia FAT a cada chamada. O custo e por
   CHAMADA, nao por byte. Lemos blocos de 256 KB e parseamos em memoria.
   Para um MP3 de 5 MB: ~20 leituras em vez de milhares.
   
   ---------------------------------------------------------------------------
   SINCRONIZACAO EM TRES NIVEIS
   ---------------------------------------------------------------------------
   O sync 0xFFE aparece por acaso dentro dos dados comprimidos.
     1. campos legais (bitrate != 0/15, rate != 3, layer != 0)
     2. tamanho calculado cabe no ficheiro
     3. no offset seguinte ha OUTRO header coerente
   So com os tres aceitamos.
   
   ---------------------------------------------------------------------------
   CONVENCAO DE LAYER
   ---------------------------------------------------------------------------
   Os bits crus codificam ao contrario (01=III, 11=I). Convertemos uma
   vez em mp3_parse_header: layer = 4 - layer_br. Assim coincide com o
   que o minimp3 reporta e as comparacoes funcionam sem conversoes
   espalhadas pelo codigo.
   
   ---------------------------------------------------------------------------
   CONSTANTES E TIPOS
   ---------------------------------------------------------------------------
   Vivem todos no mp3_parser.h. Este ficheiro nao redefine nada.
============================================================================ */

#include "mp3_parser.h"
#include "../system/string.h"
#include "../system/liblib.h"

/* ============================================================================
   [1] TABELAS DA ESPECIFICACAO
   
   ISO/IEC 11172-3 (MPEG1) e 13818-3 (MPEG2).
   Indexadas pelo campo cru do header. 0xFFFF marca entrada invalida.
============================================================================ */

static const uint16_t BR_M1_L1[16] = {
    0,32,64,96,128,160,192,224,256,288,320,352,384,416,448,0xFFFF
};
static const uint16_t BR_M1_L2[16] = {
    0,32,48,56,64,80,96,112,128,160,192,224,256,320,384,0xFFFF
};
static const uint16_t BR_M1_L3[16] = {
    0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0xFFFF
};
static const uint16_t BR_M2_L1[16] = {
    0,32,48,56,64,80,96,112,128,144,160,176,192,224,256,0xFFFF
};
static const uint16_t BR_M2_L23[16] = {
    0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0xFFFF
};

/* sample rate por versao. indice 3 = reservado */
static const uint32_t SR_TAB[4][3] = {
    { 11025, 12000,  8000 },   /* MPEG2.5 */
    {     0,     0,     0 },   /* reservado */
    { 22050, 24000, 16000 },   /* MPEG2 */
    { 44100, 48000, 32000 }    /* MPEG1 */
};

/* samples por frame de Layer III, por versao */
static const uint16_t SPF_L3[4] = {
    576,    /* MPEG2.5 */
    0,      /* reservado */
    576,    /* MPEG2 */
    1152    /* MPEG1 */
};

/* ============================================================================
   [2] BUFFER E CONTADORES
============================================================================ */

#define MP3_BLOCO       (256u*1024u)
#define MP3_HDR_BLOCO   (64u*1024u)

static uint8_t g_blk[MP3_BLOCO] __attribute__((aligned(16)));

static uint32_t g_nleit=0;
static uint64_t g_nlidos=0;

static int ler(const char* nome,void* buf,uint32_t n,uint32_t off){
    if(n==0) return 1;
    g_nleit++;
    g_nlidos+=n;
    return (sys_fat_read_at(nome,(uint8_t*)buf,n,off)==0);
}

static uint32_t be32(const uint8_t* p){
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
           ((uint32_t)p[2]<<8)|p[3];
}

/* ============================================================================
   [3] PARSE DO HEADER
   
   FREE FORMAT: bitrate_idx == 0 significa que o tamanho nao esta no
   header e tem de ser deduzido por procura de syncs consecutivos.
   O minimp3 suporta-o, mas este parser nao — recusamos. E raro em
   ficheiros reais e o indice ficaria pouco fiavel sem essa deducao.
============================================================================ */

uint32_t mp3_parse_header(const uint8_t h[4], mp3_hdr_t* out){
    if(!h || !out) return 0;
    memset(out, 0, sizeof(mp3_hdr_t));

    /* ---- sync: 11 bits todos a 1 ---- */
    if(h[0] != 0xFF) return 0;
    if((h[1] & 0xE0) != 0xE0) return 0;

    /* ---- campos crus ---- */
    uint8_t ver      = (h[1] >> 3) & 0x03;
    uint8_t layer_br = (h[1] >> 1) & 0x03;   /* 01=III 10=II 11=I */
    uint8_t prot     = (h[1] & 0x01);        /* 0 = tem CRC de 2 bytes */
    uint8_t br_i     = (h[2] >> 4) & 0x0F;
    uint8_t sr_i     = (h[2] >> 2) & 0x03;
    uint8_t pad      = (h[2] >> 1) & 0x01;
    uint8_t modo     = (h[3] >> 6) & 0x03;
    uint8_t mext     = (h[3] >> 4) & 0x03;

    /* ---- rejeita valores reservados ---- */
    if(ver == MP3_VER_RESERV) return 0;
    if(layer_br == 0) return 0;
    if(sr_i == 3) return 0;
    if(br_i == 15) return 0;
    if(br_i == 0) return 0;      /* free format */

    /* ---- layer em numero humano, igual ao minimp3 ---- */
    uint8_t layer = (uint8_t)(4 - layer_br);

    uint32_t rate = SR_TAB[ver][sr_i];
    if(rate == 0) return 0;

    /* ---- bitrate pela tabela correcta (versao + layer) ---- */
    uint16_t br;
    if(ver == MP3_VER_1){
        if(layer == MP3_LAYER_I)       br = BR_M1_L1[br_i];
        else if(layer == MP3_LAYER_II) br = BR_M1_L2[br_i];
        else                           br = BR_M1_L3[br_i];
    } else {
        if(layer == MP3_LAYER_I)       br = BR_M2_L1[br_i];
        else                           br = BR_M2_L23[br_i];
    }
    if(br == 0 || br == 0xFFFF) return 0;

    /* ---- amostras por frame ----
       Layer I:   384 sempre
       Layer II:  1152 sempre
       Layer III: 1152 em MPEG1, 576 em MPEG2/2.5 */
    uint16_t spf;
    if(layer == MP3_LAYER_I)        spf = 384;
    else if(layer == MP3_LAYER_II)  spf = 1152;
    else                            spf = SPF_L3[ver];
    if(spf == 0) return 0;

    /* ---- tamanho total do frame, header incluido ----
       Layer I: slot de 4 bytes. Layer II/III: slot de 1 byte. */
    uint32_t bytes;
    if(layer == MP3_LAYER_I){
        bytes = ((12u * (uint32_t)br * 1000u) / rate + pad) * 4u;
    } else {
        uint32_t coef = (uint32_t)spf / 8u;   /* 144 ou 72 */
        bytes = (coef * (uint32_t)br * 1000u) / rate + pad;
    }
    if(bytes < 4) return 0;

    /* sanidade: o maximo legal em Layer III e 320 kbps a 32 kHz = 1440 B.
       Layer I a 448 kbps / 32 kHz chega a 1728. Margem folgada. */
    if(bytes > 4096) return 0;

    out->versao            = ver;
    out->layer             = layer;
    out->modo_canais       = modo;
    out->mode_ext          = mext;
    out->canais            = (modo == MP3_CH_MONO) ? 1 : 2;
    out->padding           = pad;
    out->tem_crc           = (prot == 0) ? 1 : 0;
    out->bitrate_kbps      = br;
    out->sample_rate       = rate;
    out->samples_por_frame = spf;
    out->frame_bytes       = bytes;
    return bytes;
}

const char* mp3_canais_str(uint8_t modo){
    switch(modo){
        case MP3_CH_STEREO: return "stereo";
        case MP3_CH_JOINT:  return "joint stereo";
        case MP3_CH_DUAL:   return "dual channel";
        case MP3_CH_MONO:   return "mono";
        default:            return "?";
    }
}

void mp3_versao_str(const mp3_info_t* info,char* out,uint32_t cap){
    if(!out||cap==0) return;
    out[0]='\0';
    if(!info) return;

    const char* v;
    switch(info->versao){
        case MP3_VER_1:   v="MPEG1"; break;
        case MP3_VER_2:   v="MPEG2"; break;
        case MP3_VER_2_5: v="MPEG2.5"; break;
        default:          v="MPEG?"; break;
    }
    const char* l;
    switch(info->layer){
        case MP3_LAYER_I:   l=" Layer I"; break;
        case MP3_LAYER_II:  l=" Layer II"; break;
        case MP3_LAYER_III: l=" Layer III"; break;
        default:            l=" Layer ?"; break;
    }
    strncpy(out,v,cap-1); out[cap-1]='\0';
    strncat(out,l,cap-strlen(out)-1);
}

/* ============================================================================
   [4] ID3v2
   
   Header de 10 bytes: "ID3", versao(2), flags(1), tamanho synchsafe(4).
   synchsafe: cada byte usa so 7 bits, para nunca conter 0xFF que
   parecesse sync de frame.
============================================================================ */

static uint32_t id3v2_tamanho(const uint8_t* h,int* out_footer){
    if(h[0]!='I'||h[1]!='D'||h[2]!='3') return 0;
    /* bit 7 activo em qualquer byte do tamanho = nao e synchsafe valido */
    if((h[6]|h[7]|h[8]|h[9])&0x80) return 0;
    uint32_t s = ((uint32_t)h[6]<<21)|((uint32_t)h[7]<<14)|
                 ((uint32_t)h[8]<< 7)|((uint32_t)h[9]);
    int footer = (h[5]&0x10)?1:0;
    if(out_footer)*out_footer=footer;
    return 10u + s + (footer?10u:0u);
}

/* ============================================================================
   [5] XING / VBRI / LAME
   
   Posicao do Xing logo apos o side info:
     MPEG1  stereo 32   mono 17
     MPEG2+ stereo 17   mono  9
============================================================================ */

static uint32_t xing_offset(const mp3_hdr_t* h){
    int mono = (h->modo_canais==MP3_CH_MONO);
    if(h->versao==MP3_VER_1) return mono?17u:32u;
    return mono?9u:17u;
}

static void parse_xing(mp3_info_t* info,const uint8_t* frame,uint32_t fn,
                       const mp3_hdr_t* h){
    uint32_t xo = 4u + xing_offset(h);
    if(xo+12>fn) return;

    const uint8_t* p = frame+xo;
    int is_xing = (p[0]=='X'&&p[1]=='i'&&p[2]=='n'&&p[3]=='g');
    int is_info = (p[0]=='I'&&p[1]=='n'&&p[2]=='f'&&p[3]=='o');
    if(!is_xing && !is_info) return;

    info->xing_presente=1;
    if(is_xing) info->vbr=1;   /* "Info" indica CBR mas traz contadores uteis */

    uint32_t flags = be32(p+4);
    uint32_t off = 8;
    uint32_t disp = fn-xo;

    if(flags&0x01){                      /* frames */
        if(off+4>disp) return;
        info->xing_frames = be32(p+off); off+=4;
    }
    if(flags&0x02){                      /* bytes */
        if(off+4>disp) return;
        info->xing_bytes = be32(p+off); off+=4;
    }
    if(flags&0x04){                      /* TOC: 100 entradas de 1 byte */
        if(off+100>disp) return;
        for(int i=0;i<100;i++) info->xing_toc[i]=p[off+i];
        info->xing_toc_valido=1;
        off+=100;
    }
    if(flags&0x08){                      /* quality indicator, ignorado */
        if(off+4>disp) return;
        off+=4;
    }

    /* extensao LAME/Lavc: delay e padding, para cortar o silencio que
       o encoder acrescenta. Estrutura identica nos dois. */
    if(off+36<=disp && p[off]!=0){
        const uint8_t* t = p+off+21;
        uint32_t delay   = ((uint32_t)t[0]<<4)|(t[1]>>4);
        uint32_t padding = (((uint32_t)t[1]&0x0F)<<8)|t[2];
        info->encoder_delay   = delay + 529u;   /* 528+1 de latencia fixa */
        info->encoder_padding = (padding>529u)?(padding-529u):0u;
    }
}

static void parse_vbri(mp3_info_t* info,const uint8_t* frame,uint32_t fn){
    uint32_t vo=4u+32u;
    if(vo+26>fn) return;
    const uint8_t* p=frame+vo;
    if(!(p[0]=='V'&&p[1]=='B'&&p[2]=='R'&&p[3]=='I')) return;

    info->xing_presente=1;
    info->vbr=1;
    info->xing_bytes  = be32(p+14);
    info->xing_frames = be32(p+18);
    /* TOC do VBRI tem outro formato; o seek usa interpolacao linear */
}

/* ============================================================================
   [6] mp3_open
   
   'base' guarda o offset do bloco no ficheiro. Quando relemos um bloco
   maior a partir de um candidato, pos volta a 0 mas base passa a ser
   o offset absoluto desse candidato. audio_off = base + pos.
============================================================================ */

int mp3_open(const char* nome,mp3_info_t* info){
    if(!nome||!info) return 0;
    memset(info,0,sizeof(mp3_info_t));
    g_nleit=0; g_nlidos=0;

    file_info_t fi;
    if(sys_fat_stat(nome,&fi)!=0) return 0;
    if(fi.size<128) return 0;
    info->ficheiro_size=fi.size;

    uint32_t n=fi.size;
    if(n>MP3_HDR_BLOCO) n=MP3_HDR_BLOCO;
    if(!ler(nome,g_blk,n,0)) return 0;

    uint32_t base=0;    /* offset do bloco no ficheiro */
    uint32_t pos=0;     /* posicao dentro do bloco */

    /* ---- ID3v2 ---- */
    if(n>=10 && g_blk[0]=='I' && g_blk[1]=='D' && g_blk[2]=='3'){
        int footer=0;
        uint32_t total=id3v2_tamanho(g_blk,&footer);
        if(total>0 && total<fi.size){
            info->id3v2_presente=1;
            info->id3v2_off=0;
            info->id3v2_size=total-10u-(footer?10u:0u);
            if(total<n){
                pos=total;
            } else {
                /* tag maior que o bloco: rele a partir do fim dela */
                uint32_t resto=fi.size-total;
                if(resto>MP3_BLOCO) resto=MP3_BLOCO;
                if(!ler(nome,g_blk,resto,total)) return 0;
                base=total; pos=0; n=resto;
            }
        }
    }

    /* ---- primeiro frame valido ---- */
    mp3_hdr_t h1,h2;
    uint32_t primeiro_abs=0;
    int achou=0;
    uint32_t rejeitados=0;
    uint32_t guarda=0;

    while(pos+8<=n && guarda<200000){
        guarda++;
        uint32_t sz=mp3_parse_header(g_blk+pos,&h1);
        if(sz==0){ pos++; rejeitados++; continue; }

        uint32_t abs_pos = base+pos;

        /* o frame + o header seguinte cabem no bloco? */
        if(pos+sz+4>n){
            uint32_t need=sz+8;
            if(need>MP3_BLOCO){ pos++; rejeitados++; continue; }
            if(abs_pos+need>fi.size){ pos++; rejeitados++; continue; }
            if(!ler(nome,g_blk,need,abs_pos)) break;
            base=abs_pos; pos=0; n=need;
            continue;
        }

        uint32_t sz2=mp3_parse_header(g_blk+pos+sz,&h2);
        if(sz2==0){ pos++; rejeitados++; continue; }
        if(h2.versao!=h1.versao || h2.layer!=h1.layer ||
           h2.sample_rate!=h1.sample_rate){
            pos++; rejeitados++; continue;
        }

        primeiro_abs=abs_pos;
        achou=1;
        break;
    }

    if(!achou){
        info->frames_rejeitados=rejeitados;
        return 0;
    }

    info->versao            = h1.versao;
    info->layer             = h1.layer;
    info->modo_canais       = h1.modo_canais;
    info->mode_ext          = h1.mode_ext;
    info->canais            = h1.canais;
    info->bitrate_kbps      = h1.bitrate_kbps;
    info->sample_rate       = h1.sample_rate;
    info->samples_por_frame = h1.samples_por_frame;
    info->tem_crc           = h1.tem_crc;
    info->audio_off         = primeiro_abs;

    /* ---- Xing / VBRI ---- */
    if(pos+h1.frame_bytes<=n){
        parse_xing(info,g_blk+pos,h1.frame_bytes,&h1);
        if(!info->xing_presente)
            parse_vbri(info,g_blk+pos,h1.frame_bytes);
    }

    /* ---- ID3v1 ---- */
    if(fi.size>=128){
        uint8_t tag[3];
        if(ler(nome,tag,3,fi.size-128)){
            if(tag[0]=='T'&&tag[1]=='A'&&tag[2]=='G')
                info->id3v1_presente=1;
        }
    }

    /* ---- estimativa inicial de duracao ----
       Com Xing temos o numero exacto de frames. Sem ele, estimamos
       pelos bytes e o bitrate do primeiro frame (aproximado em VBR). */
    uint32_t audio_fim = fi.size - (info->id3v1_presente?128u:0u);
    if(audio_fim>primeiro_abs) info->audio_bytes = audio_fim-primeiro_abs;

    if(info->xing_frames>0){
        info->n_frames=info->xing_frames;
        uint64_t amostras=(uint64_t)info->n_frames*info->samples_por_frame;
        if(amostras>info->encoder_delay)   amostras-=info->encoder_delay;
        if(amostras>info->encoder_padding) amostras-=info->encoder_padding;
        info->duracao_ms=(uint32_t)((amostras*1000ULL)/info->sample_rate);
    } else if(info->bitrate_kbps>0){
        /* bits / kbps = ms  (porque kbps = 1000 bits/s) */
        uint64_t bits=(uint64_t)info->audio_bytes*8ULL;
        info->duracao_ms=(uint32_t)(bits/(uint64_t)info->bitrate_kbps);

        /* bytes por frame, em 64 bits para nao truncar a meio */
        uint64_t bpf=((uint64_t)info->samples_por_frame*
                      (uint64_t)info->bitrate_kbps*1000ULL)/
                     (8ULL*info->sample_rate);
        if(bpf>0) info->n_frames=(uint32_t)(info->audio_bytes/bpf);
    }

    /* bitrate medio = bytes*8 / duracao_ms  (da kbps directamente) */
    if(info->duracao_ms>0 && info->audio_bytes>0){
        info->bitrate_medio=(uint32_t)(((uint64_t)info->audio_bytes*8ULL)/
                                       (uint64_t)info->duracao_ms);
    } else {
        info->bitrate_medio=info->bitrate_kbps;
    }

    info->n_leituras=g_nleit;
    info->bytes_lidos=g_nlidos;
    info->frames_rejeitados=rejeitados;
    return 1;
}

/* ============================================================================
   [7] INDICE
   
   ---------------------------------------------------------------------------
   ESTRATEGIA
   ---------------------------------------------------------------------------
   Os frames sao contiguos e o tamanho esta no header. Lemos o header,
   calculamos o tamanho, saltamos para o seguinte. So ressyncamos se um
   header falhar — comum em ficheiros com lixo entre frames.
   
   ---------------------------------------------------------------------------
   PROTECCOES
   ---------------------------------------------------------------------------
   n validado antes de qualquer acesso a frame[]. Um n corrompido fazia
   frame[n-1] aceder memoria muito acima da estrutura.
   
   Progresso garantido: se um bloco nao consumir nada, forcamos releitura
   a partir de pos; se ainda assim nao houver progresso, paramos.
   
   Frame truncado no fim nao e contado: ficheiros cortados a meio tem
   um ultimo frame incompleto que nao deve entrar no indice.
============================================================================ */

int mp3_build_index(const char* nome,mp3_info_t* info,mp3_index_t* idx){
    if(!nome||!info||!idx) return 0;

    /* so o contador precisa de zero: as entradas sao preenchidas antes
       de serem lidas. Evita um memset de 120 KB desnecessario. */
    idx->n = 0;

    g_nleit=0; g_nlidos=0;

    /* parametros minimos para poder calcular seja o que for */
    if(info->sample_rate==0 || info->samples_por_frame==0) return 0;
    if(info->ficheiro_size<128) return 0;

    uint32_t audio_fim = info->ficheiro_size - (info->id3v1_presente?128u:0u);
    if(info->audio_off >= audio_fim) return 0;

    uint32_t pos = info->audio_off;

    uint32_t base=0, resto=0;
    uint32_t guarda=0;
    uint32_t bitrate_soma=0, bitrate_n=0;
    uint16_t br_ant=0;
    uint32_t rejeitados=0;
    int      sem_progresso=0;

    while(pos<audio_fim && idx->n<MP3_MAX_FRAMES){
        if(++guarda>500000) break;

        uint32_t falta_total = audio_fim-pos;

        /* ---- garante um bloco a partir de 'pos' ---- */
        if(resto<8 || base!=pos){
            uint32_t n=falta_total;
            if(n>MP3_BLOCO) n=MP3_BLOCO;
            if(n<4) break;
            if(!ler(nome,g_blk,n,pos)) break;
            base=pos; resto=n;
        }

        uint32_t off=0;
        uint32_t g2=0;

        while(off+4<=resto && idx->n<MP3_MAX_FRAMES){
            if(++g2>200000) break;

            mp3_hdr_t h;
            uint32_t sz=mp3_parse_header(g_blk+off,&h);

            if(sz==0){ off++; rejeitados++; continue; }

            /* coerencia com o formato detectado no mp3_open */
            if(h.versao!=info->versao || h.layer!=info->layer ||
               h.sample_rate!=info->sample_rate){
                off++; rejeitados++; continue;
            }

            /* ---- o frame cabe no bloco? ---- */
            if(off+sz>resto){
                /* truncado no fim do ficheiro: nao contamos este frame */
                if(pos+off+sz>audio_fim){
                    off=resto;
                    break;
                }
                /* cabe no ficheiro mas nao no bloco: sai para reler
                   a partir do inicio deste frame */
                break;
            }

            /* ---- confirmacao com o header seguinte ----
               Se estiver dentro do bloco, verificamos ja. Se estiver
               fora, aceitamos: o proximo bloco confirma. */
            if(off+sz+4<=resto){
                mp3_hdr_t h2;
                uint32_t sz2=mp3_parse_header(g_blk+off+sz,&h2);
                if(sz2==0 || h2.versao!=h.versao ||
                   h2.layer!=h.layer || h2.sample_rate!=h.sample_rate){
                    off++; rejeitados++; continue;
                }
            }

            /* ---- aceite ---- */
            idx->frame[idx->n].off  = pos+off;
            idx->frame[idx->n].size = sz;
            idx->n++;

            bitrate_soma += h.bitrate_kbps;
            bitrate_n++;
            if(br_ant!=0 && h.bitrate_kbps!=br_ant) info->vbr=1;
            br_ant=h.bitrate_kbps;

            off += sz;
        }

        /* ---- progresso ---- */
        if(off==0){
            if(sem_progresso) break;
            sem_progresso=1;
            resto=0;          /* forca releitura a partir de pos */
            continue;
        }
        sem_progresso=0;

        pos   += off;
        resto -= off;
        base   = pos;

        /* sobra curta demais para conter um frame: forca nova leitura */
        if(resto<1500) resto=0;
    }

    /* ---- validacao antes de qualquer acesso a frame[] ---- */
    if(idx->n==0 || idx->n>MP3_MAX_FRAMES){
        idx->n=0;
        return 0;
    }

    info->n_frames=idx->n;

    /* duracao: amostras totais menos o delay/padding do encoder */
    {
        uint64_t amostras=(uint64_t)idx->n*info->samples_por_frame;
        if(amostras>info->encoder_delay)   amostras-=info->encoder_delay;
        if(amostras>info->encoder_padding) amostras-=info->encoder_padding;
        info->duracao_ms=(uint32_t)((amostras*1000ULL)/info->sample_rate);
    }

    if(bitrate_n>0) info->bitrate_medio=bitrate_soma/bitrate_n;

    /* bytes de audio efectivos: do primeiro ao fim do ultimo frame */
    {
        uint32_t ult=idx->n-1;
        uint32_t fim=idx->frame[ult].off+idx->frame[ult].size;
        info->audio_bytes=(fim>info->audio_off)?(fim-info->audio_off):0;
    }

    info->n_leituras=g_nleit;
    info->bytes_lidos=g_nlidos;
    info->frames_rejeitados=rejeitados;
    return 1;
}

/* ============================================================================
   [8] SEEK
============================================================================ */

uint32_t mp3_tempo_do_frame(const mp3_info_t* info,uint32_t frame){
    if(!info||info->sample_rate==0) return 0;
    return (uint32_t)(((uint64_t)frame*info->samples_por_frame*1000ULL)
                     / info->sample_rate);
}

uint32_t mp3_frame_do_tempo(const mp3_info_t* info,const mp3_index_t* idx,
                            uint32_t ms){
    if(!info||info->n_frames==0) return 0;

    /* TOC do Xing: cada entrada e a posicao em % do ficheiro para
       cada 1% da duracao. Convertemos para indice de frame. */
    if(info->xing_toc_valido && info->duracao_ms>0 && idx && idx->n>0){
        uint32_t pct=(uint32_t)(((uint64_t)ms*100ULL)/info->duracao_ms);
        if(pct>99) pct=99;
        uint32_t bp=info->xing_toc[pct];
        uint64_t alvo=((uint64_t)bp*info->audio_bytes)/256ULL;
        uint32_t alvo_off=info->audio_off+(uint32_t)alvo;

        uint32_t lo=0, hi=idx->n;
        while(lo<hi){
            uint32_t mid=(lo+hi)/2;
            if(idx->frame[mid].off<alvo_off) lo=mid+1;
            else hi=mid;
        }
        if(lo>0) lo--;
        if(lo>=idx->n) lo=idx->n-1;
        return lo;
    }

    /* sem TOC: interpolacao linear. Exacto em CBR, aproximado em VBR. */
    if(info->duracao_ms==0) return 0;
    uint64_t f=((uint64_t)ms*info->n_frames)/info->duracao_ms;
    if(f>=info->n_frames) f=info->n_frames-1;
    return (uint32_t)f;
}
