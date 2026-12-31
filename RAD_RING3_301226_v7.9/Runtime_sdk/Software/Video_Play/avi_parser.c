/* ============================================================================
   AVI_PARSER.C — LEITOR DE CONTENTOR AVI (RIFF)
   LBF-OS64  |  v2.0
   
   ---------------------------------------------------------------------------
   PRINCIPIO: MINIMIZAR SYSCALLS
   ---------------------------------------------------------------------------
   sys_fat_read_at percorre a cadeia FAT desde o inicio a cada chamada.
   O custo e por CHAMADA. Portanto:
   
     ERRADO: 1000 leituras de 8 bytes
     CERTO:  4 leituras de 256 KB
   
   Todo o parseamento acontece em memoria sobre blocos grandes.
   
   ---------------------------------------------------------------------------
   ESTRATEGIA POR FASE
   ---------------------------------------------------------------------------
   HEADERS   le 64 KB do inicio, percorre RIFF/LIST/avih/strl em memoria.
             Se o hdrl for maior, le mais um bloco.
   
   IDX1      le em blocos de 64 KB. Descobre a base dos offsets por
             amostragem contra um bloco do movi ja em memoria.
             SEM validacao por entrada — era isso que fazia 1000 chamadas.
   
   MOVI      percorre sequencialmente em blocos de 256 KB. Parseia os
             headers em memoria E copia os payloads para os buffers
             do caller. Indexacao e carga numa so passagem.
   
   ---------------------------------------------------------------------------
   TRATAMENTO DE CHUNKS QUE ATRAVESSAM O BLOCO
   ---------------------------------------------------------------------------
   Um chunk pode comecar perto do fim do buffer e continuar no proximo.
   Guardamos os bytes parciais num buffer de sobreposicao e completamos
   na leitura seguinte. Assim nenhum payload e copiado em duas partes
   desalinhadas.
============================================================================ */

#include "avi_parser.h"
#include "../system/string.h"
#include "../system/liblib.h"
#include "../system/graphics.h"

/* ============================================================================
   [1] BUFFERS E CONTADORES
   
   Static: nunca na pilha. O bloco grande e reutilizado entre fases.
============================================================================ */

#define AVI_BLOCO       (256u*1024u)
#define AVI_HDR_BLOCO   (64u*1024u)

static uint8_t g_blk[AVI_BLOCO] __attribute__((aligned(16)));

/* contadores de diagnostico, por operacao */
static uint32_t g_nleit=0;
static uint64_t g_nlidos=0;

/* ============================================================================
   [2] HELPERS
============================================================================ */

static uint32_t rd32(const uint8_t* p){
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|
           ((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static uint16_t rd16(const uint8_t* p){
    return (uint16_t)((uint32_t)p[0]|((uint32_t)p[1]<<8));
}
static int tag4(const uint8_t* p,const char* t){
    return p[0]==(uint8_t)t[0]&&p[1]==(uint8_t)t[1]&&
           p[2]==(uint8_t)t[2]&&p[3]==(uint8_t)t[3];
}

void avi_fourcc_str(uint32_t fcc,char* out){
    out[0]=(char)(fcc&0xFF);
    out[1]=(char)((fcc>>8)&0xFF);
    out[2]=(char)((fcc>>16)&0xFF);
    out[3]=(char)((fcc>>24)&0xFF);
    out[4]='\0';
    for(int i=0;i<4;i++) if(out[i]<32||out[i]>126) out[i]='.';
}

static int ler(const char* nome,void* buf,uint32_t n,uint32_t off){
    if(n==0) return 1;
    g_nleit++;
    g_nlidos+=n;
    return (sys_fat_read_at(nome,(uint8_t*)buf,n,off)==0);
}

static int fourcc_plausivel(uint32_t f){
    char d0=(char)(f&0xFF), d1=(char)((f>>8)&0xFF);
    char t0=(char)((f>>16)&0xFF), t1=(char)((f>>24)&0xFF);
    if(d0<'0'||d0>'9'||d1<'0'||d1>'9') return 0;
    if(t0=='d'&&(t1=='c'||t1=='b')) return 1;
    if(t0=='w'&&t1=='b') return 1;
    if(t0=='p'&&t1=='c') return 1;
    return 0;
}
static int fourcc_faixa(uint32_t f){
    char d0=(char)(f&0xFF), d1=(char)((f>>8)&0xFF);
    if(d0<'0'||d0>'9'||d1<'0'||d1>'9') return -1;
    return (d0-'0')*10+(d1-'0');
}

/* ============================================================================
   [3] PARSE DOS HEADERS EM MEMORIA
============================================================================ */

typedef struct {
    avi_info_t* info;
    int         strl_idx;
    uint32_t    strh_tipo;
    int         achou_avih;
} hctx_t;

static void p_avih(hctx_t* c,const uint8_t* p,uint32_t sz){
    if(sz<40) return;
    avi_info_t* i=c->info;
    i->us_por_frame=rd32(p+0);
    i->total_frames=rd32(p+16);
    i->largura     =rd32(p+32);
    i->altura      =rd32(p+36);
    if(i->us_por_frame>0)
        i->fps_x100=(uint32_t)(100000000ULL/i->us_por_frame);
    c->achou_avih=1;
}

static void p_strh(hctx_t* c,const uint8_t* p,uint32_t sz){
    if(sz<36) return;
    uint32_t tipo=rd32(p+0), fcc=rd32(p+4);
    c->strh_tipo=tipo;
    avi_info_t* i=c->info;

    if(tipo==AVI_TYPE_VIDS && !i->video_ok){
        i->video_fourcc=fcc;
        i->video_stream_idx=(uint32_t)c->strl_idx;
        i->video_ok=1;
        uint32_t scale=rd32(p+20), rate=rd32(p+24);
        if(i->us_por_frame==0 && rate>0 && scale>0){
            i->us_por_frame=(uint32_t)(((uint64_t)scale*1000000ULL)/rate);
            i->fps_x100=(uint32_t)(((uint64_t)rate*100ULL)/scale);
        }
        if(i->total_frames==0) i->total_frames=rd32(p+32);
    }
    else if(tipo==AVI_TYPE_AUDS && !i->audio_ok){
        i->audio_stream_idx=(uint32_t)c->strl_idx;
        i->audio_ok=1;
    }
}

static void p_strf(hctx_t* c,const uint8_t* p,uint32_t sz){
    avi_info_t* i=c->info;
    if(c->strh_tipo==AVI_TYPE_VIDS){
        if(sz<20) return;
        i->video_bits=rd16(p+14);
        if(i->largura==0) i->largura=rd32(p+4);
        if(i->altura==0){
            uint32_t h=rd32(p+8);
            if(h&0x80000000u) h=(uint32_t)(-(int32_t)h);
            i->altura=h;
        }
        if(i->video_fourcc==0) i->video_fourcc=rd32(p+16);
    }
    else if(c->strh_tipo==AVI_TYPE_AUDS){
        if(sz<16) return;
        i->audio_formato    =rd16(p+0);
        i->audio_canais     =rd16(p+2);
        i->audio_rate       =rd32(p+4);
        i->audio_bytes_sec  =rd32(p+8);
        i->audio_block_align=rd16(p+12);
        i->audio_bits       =rd16(p+14);
        if(i->audio_formato==0xFFFE && sz>=26)
            i->audio_formato=rd16(p+24);
        i->audio_pcm=(i->audio_formato==1 &&
                      (i->audio_bits==8||i->audio_bits==16) &&
                      i->audio_canais>=1 && i->audio_canais<=2 &&
                      i->audio_rate>=4000 && i->audio_rate<=192000);
        if(i->audio_bytes_sec==0 && i->audio_rate>0 && i->audio_block_align>0)
            i->audio_bytes_sec=i->audio_rate*i->audio_block_align;
    }
}

/* percorre uma LIST strl em memoria */
static void p_strl(hctx_t* c,const uint8_t* b,uint32_t n){
    uint32_t off=0;
    int guarda=0;
    c->strh_tipo=0;
    while(off+8<=n && guarda<32){
        guarda++;
        uint32_t sz=rd32(b+off+4);
        uint32_t corpo=off+8;
        if(corpo+sz>n) sz=n-corpo;

        if(tag4(b+off,"strh")) p_strh(c,b+corpo,sz);
        else if(tag4(b+off,"strf")) p_strf(c,b+corpo,sz);

        uint32_t av=sz+(sz&1u);
        if(av<1) break;
        uint32_t nx=corpo+av;
        if(nx<=off) break;
        off=nx;
    }
    c->strl_idx++;
}

/* percorre a LIST hdrl em memoria */
static void p_hdrl(hctx_t* c,const uint8_t* b,uint32_t n){
    uint32_t off=0;
    int guarda=0;
    while(off+8<=n && guarda<64){
        guarda++;
        uint32_t sz=rd32(b+off+4);
        uint32_t corpo=off+8;
        if(corpo+sz>n) sz=n-corpo;

        if(tag4(b+off,"avih")){
            p_avih(c,b+corpo,sz);
        }
        else if(tag4(b+off,"LIST") && sz>=4){
            if(tag4(b+corpo,"strl"))
                p_strl(c,b+corpo+4,sz-4);
        }

        uint32_t av=sz+(sz&1u);
        if(av<1) break;
        uint32_t nx=corpo+av;
        if(nx<=off) break;
        off=nx;
    }
}

/* ============================================================================
   [4] avi_open — headers num bloco
============================================================================ */

int avi_open(const char* nome,avi_info_t* info){
    if(!nome||!info) return 0;
    memset(info,0,sizeof(avi_info_t));
    g_nleit=0; g_nlidos=0;

    file_info_t fi;
    if(sys_fat_stat(nome,&fi)!=0) return 0;
    if(fi.size<64) return 0;
    info->ficheiro_size=fi.size;

    /* le os primeiros 64 KB: contem RIFF, hdrl e o inicio do movi */
    uint32_t n=fi.size;
    if(n>AVI_HDR_BLOCO) n=AVI_HDR_BLOCO;
    if(!ler(nome,g_blk,n,0)) return 0;

    if(!tag4(g_blk,"RIFF")||!tag4(g_blk+8,"AVI ")) return 0;

    uint32_t fim=rd32(g_blk+4)+8;
    if(fim<8||fim>fi.size) fim=fi.size;

    hctx_t ctx;
    memset(&ctx,0,sizeof(ctx));
    ctx.info=info;

    uint32_t off=12;
    int guarda=0;
    int achou_movi=0;

    while(off+8<=n && guarda<64){
        guarda++;
        uint32_t sz=rd32(g_blk+off+4);
        uint32_t corpo=off+8;

        if(tag4(g_blk+off,"LIST") && sz>=4){
            if(tag4(g_blk+corpo,"hdrl")){
                uint32_t hn=sz-4;
                if(corpo+4+hn>n) hn=n-(corpo+4);
                p_hdrl(&ctx,g_blk+corpo+4,hn);
            }
            else if(tag4(g_blk+corpo,"movi") && !achou_movi){
                info->movi_off=corpo+4;
                info->movi_size=(sz>=4)?(sz-4):0;
                /* limita ao ficheiro real */
                if(info->movi_off+info->movi_size>fi.size)
                    info->movi_size=fi.size-info->movi_off;
                achou_movi=1;
            }
        }

        uint32_t av=sz+(sz&1u);
        if(av<1) break;
        uint32_t nx=corpo+av;
        if(nx<=off) break;
        off=nx;

        if(ctx.achou_avih && achou_movi && info->video_ok) break;
    }

    if(!info->video_ok||!achou_movi) return 0;
    if(info->movi_size==0) return 0;
    if(info->largura==0||info->altura==0) return 0;
    if(info->us_por_frame==0) info->us_por_frame=66667;
    if(info->fps_x100==0)
        info->fps_x100=(uint32_t)(100000000ULL/info->us_por_frame);

    info->n_leituras=g_nleit;
    info->bytes_lidos=g_nlidos;
    return 1;
}

/* ============================================================================
   [5] IDX1 — localizar e ler em blocos
============================================================================ */

/* procura o idx1. Esta normalmente no fim; procuramos de tras para
   a frente em blocos, o que evita percorrer o movi todo. */
static uint32_t achar_idx1(const char* nome,const avi_info_t* info,uint32_t* out_sz){
    uint8_t ch[8];
    uint32_t off=12, fim=info->ficheiro_size;
    int guarda=0;

    while(off+8<=fim && guarda<256){
        guarda++;
        if(!ler(nome,ch,8,off)) break;
        uint32_t sz=rd32(ch+4);
        if(tag4(ch,"idx1")){
            if(off+8+sz>fim) sz=fim-(off+8);
            *out_sz=sz;
            return off+8;
        }
        uint32_t av=sz+(sz&1u);
        if(av<1) break;
        uint32_t nx=off+8+av;
        if(nx<=off) break;
        off=nx;
    }
    *out_sz=0;
    return 0;
}

/* descobre a base dos offsets: le UM bloco do movi e testa em memoria */
static uint32_t descobrir_base(const char* nome,const avi_info_t* info,
                               uint32_t corpo,uint32_t size){
    uint32_t bases[3];
    bases[0]=info->movi_off-4;
    bases[1]=info->movi_off;
    bases[2]=0;

    /* primeiras 32 entradas do idx1: uma leitura de 512 bytes */
    uint8_t e[512];
    uint32_t n=size/16;
    if(n>32) n=32;
    if(n==0) return bases[0];
    if(!ler(nome,e,n*16,corpo)) return bases[0];

    /* primeiros 64 KB do movi: uma leitura */
    uint32_t jn=info->movi_size;
    if(jn>AVI_HDR_BLOCO) jn=AVI_HDR_BLOCO;
    if(!ler(nome,g_blk,jn,info->movi_off)) return bases[0];

    int melhor=-1;
    uint32_t mb=bases[0];

    for(int b=0;b<3;b++){
        int ok=0;
        for(uint32_t k=0;k<n;k++){
            uint32_t fcc=rd32(e+k*16+0);
            uint32_t o  =rd32(e+k*16+8);
            uint32_t s  =rd32(e+k*16+12);
            if(s==0||s>info->movi_size) continue;
            if(!fourcc_plausivel(fcc)) continue;

            uint64_t abs=(uint64_t)bases[b]+o;
            if(abs<info->movi_off) continue;
            uint64_t rel=abs-info->movi_off;
            if(rel+8>jn) continue;

            const uint8_t* h=g_blk+rel;
            if(rd32(h)==fcc && rd32(h+4)==s) ok++;
        }
        if(ok>melhor){ melhor=ok; mb=bases[b]; }
    }
    return mb;
}

static void idx_add(avi_index_t* idx,const avi_info_t* info,
                    uint32_t fcc,uint32_t off,uint32_t size){
    int faixa=fourcc_faixa(fcc);
    if(faixa<0) return;
    if(faixa==(int)info->video_stream_idx){
        if(idx->n_video<AVI_MAX_FRAMES){
            idx->video[idx->n_video].off=off;
            idx->video[idx->n_video].size=size;
            idx->n_video++;
            idx->video_bytes_total+=size;
        }
    }
    else if(info->audio_ok && faixa==(int)info->audio_stream_idx){
        if(idx->n_audio<AVI_MAX_AUDIO){
            idx->audio[idx->n_audio].off=off;
            idx->audio[idx->n_audio].size=size;
            idx->n_audio++;
            idx->audio_bytes_total+=size;
        }
    }
}

/* le o idx1 em blocos de 64 KB, SEM validacao por entrada */
static int build_idx1(const char* nome,const avi_info_t* info,
                      avi_index_t* idx,uint32_t corpo,uint32_t size){
    if(size<16) return 0;
    uint32_t base=descobrir_base(nome,info,corpo,size);

    uint32_t total=size/16;
    uint32_t feitas=0;
    const uint32_t POR_BLOCO=4096;   /* 64 KB / 16 */

    while(feitas<total){
        uint32_t n=total-feitas;
        if(n>POR_BLOCO) n=POR_BLOCO;
        uint32_t bytes=n*16;
        if(!ler(nome,g_blk,bytes,corpo+feitas*16)) break;

        for(uint32_t k=0;k<n;k++){
            const uint8_t* p=g_blk+k*16;
            uint32_t fcc=rd32(p+0);
            uint32_t o  =rd32(p+8);
            uint32_t s  =rd32(p+12);
            if(s==0||s>info->movi_size) continue;
            if(!fourcc_plausivel(fcc)) continue;
            uint64_t pos=(uint64_t)base+o;
            if(pos+8+s>info->ficheiro_size) continue;
            idx_add(idx,info,fcc,(uint32_t)pos+8,s);
        }
        feitas+=n;
    }
    return (idx->n_video>0);
}

/* ============================================================================
   [6] PERCURSO DO MOVI EM BLOCOS — indexa e copia
   
   ---------------------------------------------------------------------------
   Este e o coracao da v2.0.
   
   Le 256 KB de cada vez. Dentro do bloco percorre os headers de chunk
   em memoria. Quando encontra video ou audio, copia o payload para o
   buffer do caller e regista no indice.
   
   Chunks que atravessam o fim do bloco: o pedaco parcial fica no fim
   do buffer e e completado no inicio do proximo (memmove do resto).
   
   Assim cada byte do ficheiro e lido UMA vez, e cada payload e copiado
   UMA vez. Zero releituras.
============================================================================ */

static int percorrer_movi(const char* nome,avi_info_t* info,
                          avi_index_t* idx,avi_destino_t* dst){
    uint32_t base=info->movi_off;
    uint32_t fim =base+info->movi_size;

    uint32_t pos=base;      /* posicao no ficheiro do inicio do bloco */
    uint32_t resto=0;       /* bytes validos ainda nao processados no buffer */
    int guarda=0;

    while(pos<fim || resto>0){
        if(++guarda>200000) break;

        /* move o resto para o inicio do buffer */
        if(resto>0 && pos>base){
            /* o resto ja esta no inicio? nao: estava em g_blk+consumido.
               Usamos sempre o inicio, portanto o memmove foi feito no fim
               da iteracao anterior. */
        }

        /* completa o bloco */
        uint32_t espaco=AVI_BLOCO-resto;
        uint32_t falta=(fim>pos)?(fim-pos):0;
        uint32_t n=(falta<espaco)?falta:espaco;

        if(n>0){
            if(!ler(nome,g_blk+resto,n,pos)) break;
            pos+=n;
            resto+=n;
        }
        if(resto<8) break;

        /* percorre os chunks dentro do bloco */
        uint32_t off=0;
        int g2=0;
        while(off+8<=resto){
            if(++g2>200000) break;

            uint32_t fcc=rd32(g_blk+off);
            uint32_t sz =rd32(g_blk+off+4);

            /* LIST: entra saltando tag+size+tipo */
            if(tag4(g_blk+off,"LIST")){
                if(off+12>resto) break;
                off+=12;
                continue;
            }
            /* JUNK: salta */
            if(tag4(g_blk+off,"JUNK")){
                uint32_t av=sz+(sz&1u);
                if(off+8+av>resto) break;
                off+=8+av;
                continue;
            }

            if(sz==0) break;
            uint32_t av=sz+(sz&1u);
            uint32_t corpo=off+8;

            /* o chunk cabe inteiro no bloco? */
            if(corpo+sz>resto){
                /* nao: precisamos de mais dados. Se ja lemos tudo do
                   ficheiro, o chunk esta truncado — paramos. */
                if(pos>=fim) break;
                break;   /* sai para ler mais */
            }

            if(fourcc_plausivel(fcc)){
                int faixa=fourcc_faixa(fcc);
                uint32_t abs_off=pos-resto+corpo;

                if(faixa==(int)info->video_stream_idx){
                    if(idx->n_video<AVI_MAX_FRAMES){
                        uint32_t vi=idx->n_video;
                        idx->video[vi].off=abs_off;
                        idx->video[vi].size=sz;
                        idx->video_bytes_total+=sz;

                        if(dst && dst->vram &&
                           dst->vram_usado+sz<=dst->vram_cap){
                            dst->vframe_off[vi]=dst->vram_usado;
                            memcpy(dst->vram+dst->vram_usado,
                                   g_blk+corpo,sz);
                            dst->vram_usado+=sz;
                        }
                        idx->n_video++;
                    }
                }
                else if(info->audio_ok &&
                        faixa==(int)info->audio_stream_idx){
                    if(idx->n_audio<AVI_MAX_AUDIO){
                        uint32_t ai=idx->n_audio;
                        idx->audio[ai].off=abs_off;
                        idx->audio[ai].size=sz;
                        idx->audio_bytes_total+=sz;

                        if(dst && dst->aram &&
                           dst->aram_usado+sz<=dst->aram_cap){
                            memcpy(dst->aram+dst->aram_usado,
                                   g_blk+corpo,sz);
                            dst->aram_usado+=sz;
                        }
                        idx->n_audio++;
                    }
                }
            }

            off=corpo+av;
        }

        /* guarda o que sobrou para o proximo bloco */
        uint32_t sobra=resto-off;
        if(sobra>0 && off>0) memmove(g_blk,g_blk+off,sobra);
        resto=sobra;

        if(pos>=fim && sobra<8) break;
        if(n==0 && sobra==resto) break;   /* sem progresso */
    }

    return (idx->n_video>0);
}

/* ============================================================================
   [7] API PUBLICA
============================================================================ */

int avi_build_index(const char* nome,const avi_info_t* info,avi_index_t* idx){
    if(!nome||!info||!idx) return 0;
    memset(idx,0,sizeof(avi_index_t));
    g_nleit=0; g_nlidos=0;

    uint32_t isz=0;
    uint32_t icorpo=achar_idx1(nome,info,&isz);

    int ok=0;
    if(icorpo && isz>=16)
        ok=build_idx1(nome,info,idx,icorpo,isz);

    if(!ok){
        memset(idx,0,sizeof(avi_index_t));
        ok=percorrer_movi(nome,(avi_info_t*)info,idx,NULL);
    }
    if(!ok) return 0;

    if(info->audio_ok && info->audio_bytes_sec>0)
        idx->audio_ms_total=(uint32_t)((idx->audio_bytes_total*1000ULL)
                                      /info->audio_bytes_sec);
    return 1;
}

int avi_calcular_tamanhos(const char* nome,const avi_info_t* info,
                          uint64_t* out_video,uint64_t* out_audio){
    if(out_video)*out_video=0;
    if(out_audio)*out_audio=0;
    if(!nome||!info) return 0;

    uint32_t isz=0;
    uint32_t icorpo=achar_idx1(nome,info,&isz);
    if(!icorpo||isz<16) return 0;

    uint32_t base=descobrir_base(nome,info,icorpo,isz);
    (void)base;

    uint32_t total=isz/16, feitas=0;
    const uint32_t PB=4096;
    uint64_t vt=0, at=0;

    while(feitas<total){
        uint32_t n=total-feitas;
        if(n>PB)n=PB;
        if(!ler(nome,g_blk,n*16,icorpo+feitas*16)) break;
        for(uint32_t k=0;k<n;k++){
            const uint8_t* p=g_blk+k*16;
            uint32_t fcc=rd32(p+0), s=rd32(p+12);
            if(s==0) continue;
            int f=fourcc_faixa(fcc);
            if(f==(int)info->video_stream_idx) vt+=s;
            else if(info->audio_ok && f==(int)info->audio_stream_idx) at+=s;
        }
        feitas+=n;
    }
    if(out_video)*out_video=vt;
    if(out_audio)*out_audio=at;
    return 1;
}

int avi_carregar_tudo(const char* nome,avi_info_t* info,
                      avi_index_t* idx,avi_destino_t* dst){
    if(!nome||!info||!idx) return 0;
    memset(idx,0,sizeof(avi_index_t));
    if(dst){
        dst->vram_usado=0;
        dst->aram_usado=0;
    }
    g_nleit=0; g_nlidos=0;

    /* Uma unica passagem pelo movi: indexa E copia.
       Nao usamos o idx1 aqui — percorrer o movi da os mesmos dados
       e evita a fase separada de indexacao. */
    int ok=percorrer_movi(nome,info,idx,dst);
    if(!ok) return 0;

    if(info->audio_ok && info->audio_bytes_sec>0)
        idx->audio_ms_total=(uint32_t)((idx->audio_bytes_total*1000ULL)
                                      /info->audio_bytes_sec);

    info->n_leituras=g_nleit;
    info->bytes_lidos=g_nlidos;
    return 1;
}

int avi_primeiros_bytes(const char* nome,const avi_index_t* idx,uint8_t* out4){
    if(!nome||!idx||!out4) return 0;
    if(idx->n_video==0||idx->video[0].size<4) return 0;
    return ler(nome,out4,4,idx->video[0].off);
}

/* ============================================================================
   [8] DUMP
============================================================================ */

static void d_str(int x,int y,const char* s,uint32_t cor){
    sys_draw_string(x,y,(char*)s,cor,1);
}
static void d_num(int x,int y,uint32_t v,uint32_t cor){
    char b[16]; itoa((uint64_t)v,b,10);
    sys_draw_string(x,y,b,cor,1);
}

void avi_dump_info(const avi_info_t* info,const avi_index_t* idx){
    if(!info) return;
    int x=20,y=60,dy=14;
    char fcc[8];

    d_str(x,y,"=== AVI PARSER v2.0 ===",0xFFFFFF); y+=dy*2;

    d_str(x,y,"resolucao:",0x8090A0);
    d_num(x+110,y,info->largura,0xFFFFFF);
    d_str(x+150,y,"x",0x8090A0);
    d_num(x+165,y,info->altura,0xFFFFFF); y+=dy;

    d_str(x,y,"fps:",0x8090A0);
    d_num(x+110,y,info->fps_x100/100,0xFFFFFF); y+=dy;

    d_str(x,y,"total frames:",0x8090A0);
    d_num(x+110,y,info->total_frames,0xFFFFFF); y+=dy*2;

    avi_fourcc_str(info->video_fourcc,fcc);
    d_str(x,y,"VIDEO:",0x8090A0);
    d_str(x+110,y,fcc,0x40E0A0); y+=dy;

    if(info->audio_ok){
        d_str(x,y,"AUDIO rate:",0x8090A0);
        d_num(x+110,y,info->audio_rate,0xFFFFFF); y+=dy;
        d_str(x,y,"  bits:",0x8090A0);
        d_num(x+110,y,info->audio_bits,0xFFFFFF); y+=dy;
        d_str(x,y,info->audio_pcm?"  PCM tocavel":"  nao suportado",
              info->audio_pcm?0x40E0A0:0xFF6040); y+=dy;
    }
    y+=dy;

    if(idx){
        d_str(x,y,"frames idx:",0x8090A0);
        d_num(x+110,y,idx->n_video,0xFFFFFF); y+=dy;
        d_str(x,y,"audio blocos:",0x8090A0);
        d_num(x+110,y,idx->n_audio,0xFFFFFF); y+=dy;
        d_str(x,y,"video KB:",0x8090A0);
        d_num(x+110,y,(uint32_t)(idx->video_bytes_total/1024),0xFFFFFF); y+=dy;
        d_str(x,y,"audio KB:",0x8090A0);
        d_num(x+110,y,(uint32_t)(idx->audio_bytes_total/1024),0xFFFFFF); y+=dy;
    }
    y+=dy;

    d_str(x,y,"SYSCALLS leitura:",0xC0A060);
    d_num(x+140,y,info->n_leituras,0xFFFFFF); y+=dy;
    d_str(x,y,"bytes lidos KB:",0x607080);
    d_num(x+140,y,(uint32_t)(info->bytes_lidos/1024),0x607080);
}
