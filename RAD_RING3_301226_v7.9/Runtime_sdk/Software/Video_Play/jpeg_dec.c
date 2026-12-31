/* ============================================================================
   JPEG_DEC.C — DECODER JPEG BASELINE SEQUENCIAL
   LBF-OS64  |  v1.2
   
   ---------------------------------------------------------------------------
   [FIX v1.2]
   ---------------------------------------------------------------------------
   1. Removido o bloco de TESTE que estava dentro de jpeg_decode().
      Executava uma IDCT completa a cada frame, sem usar o resultado.
   
   2. Comentarios corrigidos: a tabela e Q16, nao Q14.
   
   3. init_K() chamado uma vez no probe/decode, nao dentro da IDCT.
      Poupa uma verificacao por bloco (milhares por frame).
   
   ---------------------------------------------------------------------------
   PIPELINE
   ---------------------------------------------------------------------------
   1. Parse dos marcadores: SOI, DQT, SOF0, DHT, SOS
   2. Por MCU, por componente, por bloco 8x8:
        DC (Huffman + diferenca) -> AC (run/size) -> dequant -> IDCT
   3. Upsample por nearest conforme H/V
   4. YCbCr -> RGB
   
   ---------------------------------------------------------------------------
   SUPORTADO
   ---------------------------------------------------------------------------
   Baseline sequencial (SOF0/SOF1), Huffman, 8 bits.
   1 componente (grayscale) ou 3 (YCbCr) com 4:4:4 / 4:2:2 / 4:2:0.
   Restart markers. E o que ffmpeg produz com "-c:v mjpeg -pix_fmt yuvj420p".
   
   ---------------------------------------------------------------------------
   SEM FLOATS
   ---------------------------------------------------------------------------
   Cossenos em Q16, produtos em int64. Requisito do kernel.
============================================================================ */

#include "jpeg_dec.h"
#include "../system/string.h"

/* ============================================================================
   [1] CONSTANTES
============================================================================ */

#define M_SOI   0xD8
#define M_EOI   0xD9
#define M_SOS   0xDA
#define M_DQT   0xDB
#define M_DRI   0xDD
#define M_DHT   0xC4
#define M_SOF0  0xC0
#define M_SOF1  0xC1
#define M_SOF2  0xC2
#define M_RST0  0xD0

#define JPG_MAX_LARGURA  1024
#define JPG_MAX_ALTURA   1024

/* ============================================================================
   [2] ESTRUTURAS INTERNAS
============================================================================ */

typedef struct {
    uint8_t  counts[17];
    uint8_t  symbols[256];
    int      mincode[17];
    int      maxcode[18];
    int      valptr[17];
    int      valido;
} huff_t;

typedef struct {
    uint8_t  id;
    uint8_t  h, v;
    uint8_t  tq;
    uint8_t  td, ta;
    int      dc_pred;
    int      blocos_h, blocos_v;
    int      stride;
} comp_t;

typedef struct {
    const uint8_t* data;
    uint32_t size;
    uint32_t pos;

    uint32_t bits_buf;
    int      bits_n;
    int      marker_hit;
    int      stream_fim;

    uint16_t largura, altura;
    int      n_comp;
    comp_t   comp[JPEG_MAX_COMP];

    int      h_max, v_max;
    int      mcu_w, mcu_h;
    int      mcus_x, mcus_y;

    uint16_t qt[4][64];
    int      qt_ok[4];

    huff_t   hdc[4], hac[4];

    uint16_t restart_interval;
    int      restart_count;

    int      erro;

    uint8_t  mcu_buf[JPEG_MAX_COMP][16*16];
    int      coef[64];
} jdec_t;

static jdec_t G_J;

/* ============================================================================
   [3] ZIG-ZAG
============================================================================ */

static const uint8_t ZZ[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

/* ============================================================================
   [4] COSSENOS EM Q16
   
   C16[u][x] = round(cos((2x+1)*u*pi/16) * 65536)
   A16[u]    = alpha(u) em Q16: 1/sqrt(2) -> 46341, 1.0 -> 65536
   K32[u][x] = A16[u]*C16[u][x], em Q32. Pre-calculada uma vez.
============================================================================ */

static const int32_t C16[8][8] = {
    { 65536, 65536, 65536, 65536, 65536, 65536, 65536, 65536 },
    { 64277, 54491, 36410, 12785,-12785,-36410,-54491,-64277 },
    { 60547, 25080,-25080,-60547,-60547,-25080, 25080, 60547 },
    { 54491,-12785,-64277,-36410, 36410, 64277, 12785,-54491 },
    { 46341,-46341,-46341, 46341, 46341,-46341,-46341, 46341 },
    { 36410,-64277, 12785, 54491,-54491,-12785, 64277,-36410 },
    { 25080,-60547, 60547,-25080,-25080, 60547,-60547, 25080 },
    { 12785,-36410, 54491,-64277, 64277,-54491, 36410,-12785 }
};

static const int32_t A16[8] = {
    46341, 65536, 65536, 65536, 65536, 65536, 65536, 65536
};

static int64_t K32[8][8];
static int     K_pronto=0;

static void init_K(void){
    if(K_pronto) return;
    for(int u=0;u<8;u++)
        for(int x=0;x<8;x++)
            K32[u][x]=(int64_t)A16[u]*(int64_t)C16[u][x];
    K_pronto=1;
}

/* ============================================================================
   [5] BIT READER
   
   Byte stuffing: FF 00 e um FF literal. FF seguido de outro valor
   e marcador (RSTn ou EOI).
============================================================================ */

static int jr_byte(jdec_t* j){
    if(j->pos >= j->size){ j->stream_fim=1; return 0; }
    uint8_t b=j->data[j->pos++];
    if(b==0xFF){
        if(j->pos >= j->size){ j->stream_fim=1; return 0; }
        uint8_t nx=j->data[j->pos];
        if(nx==0x00){ j->pos++; return 0xFF; }
        if(nx==0xFF){ j->pos++; return jr_byte(j); }
        j->pos--;
        j->marker_hit=1;
        j->stream_fim=1;
        return 0;
    }
    return b;
}

static int jr_bits(jdec_t* j,int n){
    while(j->bits_n < n){
        int b=jr_byte(j);
        j->bits_buf=(j->bits_buf<<8)|(uint32_t)b;
        j->bits_n+=8;
        if(j->stream_fim && j->bits_n>=n) break;
        if(j->stream_fim && j->bits_n>32) break;
    }
    if(j->bits_n < n){
        int have=j->bits_n;
        j->bits_n=0;
        int v=(int)(j->bits_buf & ((1u<<have)-1));
        return v << (n-have);
    }
    j->bits_n -= n;
    return (int)((j->bits_buf >> j->bits_n) & ((1u<<n)-1));
}

static void jr_reset(jdec_t* j){
    j->bits_buf=0; j->bits_n=0;
    j->marker_hit=0; j->stream_fim=0;
}

static int jr_extend(int v,int n){
    if(n==0) return 0;
    if(v < (1<<(n-1))) return v - (1<<n) + 1;
    return v;
}

/* ============================================================================
   [6] HUFFMAN
============================================================================ */

static void huff_build(huff_t* h){
    int code=0,k=0;
    for(int len=1;len<=16;len++){
        h->mincode[len]=code;
        h->valptr[len]=k;
        code += h->counts[len];
        k    += h->counts[len];
        h->maxcode[len]=code-1;
        code <<= 1;
    }
    h->maxcode[17]=0x7FFFFFFF;
    h->valido=1;
}

static int huff_decode(jdec_t* j,huff_t* h){
    if(!h->valido){ j->erro=JPEG_ERR_DHT; return -1; }

    int code=0;
    for(int len=1;len<=16;len++){
        int b=jr_bits(j,1);
        code=(code<<1)|b;
        if(code <= h->maxcode[len]){
            int idx=h->valptr[len]+(code-h->mincode[len]);
            if(idx<0||idx>=256){ j->erro=JPEG_ERR_ENTROPY; return -1; }
            return h->symbols[idx];
        }
        if(j->stream_fim) return 0;
    }
    j->erro=JPEG_ERR_ENTROPY;
    return -1;
}

/* ============================================================================
   [7] IDCT 8x8 — SEPARAVEL
   
   f(x,y) = (1/4) SUM_u SUM_v a(u)a(v) F(u,v) cos(u,x) cos(v,y)
   
   Passe 1: t[v][x] = SUM_u F*K32  (Q32) -> >>16 fica Q16
   Passe 2: s[x][y] = SUM_v t*K32  (Q48) -> >>50 aplica 1/4 e normaliza
   Depois +128 e clamp.
   
   Esta escala esta CONFIRMADA a funcionar: a imagem do Street Fighter
   sai correcta. Nao mexer nos shifts.
============================================================================ */

static void idct8x8(const int* in,uint8_t* out,int stride){
    int64_t t[64];

    /* --- passe 1: sobre u --- */
    for(int v=0;v<8;v++){
        const int* F=in+v*8;

        int ac=0;
        for(int u=1;u<8;u++) ac|=F[u];

        if(ac==0){
            int64_t val=((int64_t)F[0]*K32[0][0])>>16;
            for(int x=0;x<8;x++) t[v*8+x]=val;
            continue;
        }

        for(int x=0;x<8;x++){
            int64_t soma=0;
            for(int u=0;u<8;u++)
                soma += (int64_t)F[u]*K32[u][x];
            t[v*8+x]=soma>>16;
        }
    }

    /* --- passe 2: sobre v --- */
    for(int x=0;x<8;x++){
        int ac=0;
        for(int v=1;v<8;v++) ac|=t[v*8+x];

        if(ac==0){
            int64_t s=t[x]*K32[0][0];
            int val=(int)(s>>50)+128;
            if(val<0)val=0; if(val>255)val=255;
            for(int y=0;y<8;y++) out[y*stride+x]=(uint8_t)val;
            continue;
        }

        for(int y=0;y<8;y++){
            int64_t soma=0;
            for(int v=0;v<8;v++)
                soma += t[v*8+x]*K32[v][y];
            int val=(int)(soma>>50)+128;
            if(val<0)val=0; if(val>255)val=255;
            out[y*stride+x]=(uint8_t)val;
        }
    }
}

/* ============================================================================
   [8] DESCODIFICAR UM BLOCO
============================================================================ */

static int decode_bloco(jdec_t* j,comp_t* c,uint8_t* dst,int dst_stride){
    memset(j->coef,0,sizeof(j->coef));

    int t=huff_decode(j,&j->hdc[c->td]);
    if(t<0) return 0;
    int diff=0;
    if(t>0){
        if(t>15){ j->erro=JPEG_ERR_ENTROPY; return 0; }
        int r=jr_bits(j,t);
        diff=jr_extend(r,t);
    }
    c->dc_pred += diff;
    j->coef[0]=c->dc_pred*(int)j->qt[c->tq][0];

    int k=1;
    while(k<64){
        int rs=huff_decode(j,&j->hac[c->ta]);
        if(rs<0) return 0;
        int r=rs>>4, s=rs&0x0F;

        if(s==0){
            if(r==15){ k+=16; continue; }
            break;
        }
        k+=r;
        if(k>63){ j->erro=JPEG_ERR_ENTROPY; return 0; }
        int v=jr_bits(j,s);
        int val=jr_extend(v,s);
        j->coef[ZZ[k]]=val*(int)j->qt[c->tq][k];
        k++;
    }

    idct8x8(j->coef,dst,dst_stride);
    return 1;
}

/* ============================================================================
   [9] PARSE DOS MARCADORES
============================================================================ */

static int jm_u8(jdec_t* j){
    if(j->pos>=j->size) return 0;
    return j->data[j->pos++];
}
static int jm_u16(jdec_t* j){
    if(j->pos+2>j->size) return 0;
    int v=((int)j->data[j->pos]<<8)|j->data[j->pos+1];
    j->pos+=2;
    return v;
}

static int parse_dqt(jdec_t* j,int len){
    uint32_t fim=j->pos+(uint32_t)len;
    while(j->pos<fim){
        int pq=jm_u8(j);
        int prec=pq>>4, tq=pq&0x0F;
        if(tq>3){ j->erro=JPEG_ERR_DQT; return 0; }
        if(prec!=0){ j->erro=JPEG_ERR_PRECISAO; return 0; }
        for(int i=0;i<64;i++){
            int v=jm_u8(j);
            if(v==0)v=1;
            j->qt[tq][ZZ[i]]=(uint16_t)v;
        }
        j->qt_ok[tq]=1;
    }
    return 1;
}

static int parse_dht(jdec_t* j,int len){
    uint32_t fim=j->pos+(uint32_t)len;
    while(j->pos<fim){
        int tc=jm_u8(j);
        int classe=tc>>4, id=tc&0x0F;
        if(id>3||classe>1){ j->erro=JPEG_ERR_DHT; return 0; }

        huff_t* h=classe?&j->hac[id]:&j->hdc[id];
        memset(h,0,sizeof(huff_t));

        int total=0;
        for(int i=1;i<=16;i++){
            int c=jm_u8(j);
            h->counts[i]=(uint8_t)c;
            total+=c;
        }
        if(total>256){ j->erro=JPEG_ERR_DHT; return 0; }
        for(int i=0;i<total;i++) h->symbols[i]=(uint8_t)jm_u8(j);
        huff_build(h);
    }
    return 1;
}

static int parse_sof(jdec_t* j,int marker){
    if(marker!=M_SOF0 && marker!=M_SOF1){ j->erro=JPEG_ERR_SOF; return 0; }

    int prec=jm_u8(j);
    if(prec!=8){ j->erro=JPEG_ERR_PRECISAO; return 0; }

    j->altura=(uint16_t)jm_u16(j);
    j->largura=(uint16_t)jm_u16(j);
    j->n_comp=jm_u8(j);

    if(j->largura==0||j->altura==0||
       j->largura>JPG_MAX_LARGURA||j->altura>JPG_MAX_ALTURA){
        j->erro=JPEG_ERR_DIMENSAO; return 0;
    }
    if(j->n_comp!=1 && j->n_comp!=3){ j->erro=JPEG_ERR_COMPONENTES; return 0; }

    j->h_max=1; j->v_max=1;
    for(int i=0;i<j->n_comp;i++){
        comp_t* c=&j->comp[i];
        c->id=(uint8_t)jm_u8(j);
        int hv=jm_u8(j);
        c->h=(uint8_t)(hv>>4);
        c->v=(uint8_t)(hv&0x0F);
        c->tq=(uint8_t)jm_u8(j);
        if(c->h<1||c->h>2||c->v<1||c->v>2||c->tq>3){
            j->erro=JPEG_ERR_SAMPLING; return 0;
        }
        if(c->h>j->h_max)j->h_max=c->h;
        if(c->v>j->v_max)j->v_max=c->v;
    }

    j->mcu_w=j->h_max*8;
    j->mcu_h=j->v_max*8;
    j->mcus_x=(j->largura+j->mcu_w-1)/j->mcu_w;
    j->mcus_y=(j->altura +j->mcu_h-1)/j->mcu_h;

    for(int i=0;i<j->n_comp;i++){
        comp_t* c=&j->comp[i];
        c->blocos_h=c->h;
        c->blocos_v=c->v;
        c->stride=c->h*8;
        c->dc_pred=0;
    }
    return 1;
}

static int parse_sos(jdec_t* j){
    int ns=jm_u8(j);
    if(ns!=j->n_comp){ j->erro=JPEG_ERR_SOS; return 0; }
    for(int i=0;i<ns;i++){
        int id=jm_u8(j);
        int tt=jm_u8(j);
        int achou=0;
        for(int k=0;k<j->n_comp;k++){
            if(j->comp[k].id==id){
                j->comp[k].td=(uint8_t)(tt>>4);
                j->comp[k].ta=(uint8_t)(tt&0x0F);
                if(j->comp[k].td>3||j->comp[k].ta>3){
                    j->erro=JPEG_ERR_SOS; return 0;
                }
                achou=1; break;
            }
        }
        if(!achou){ j->erro=JPEG_ERR_SOS; return 0; }
    }
    jm_u8(j); jm_u8(j); jm_u8(j);
    return 1;
}

static int parse_headers(jdec_t* j,int parar_no_sos){
    if(j->size<4){ j->erro=JPEG_ERR_SOI; return 0; }
    if(j->data[0]!=0xFF||j->data[1]!=M_SOI){ j->erro=JPEG_ERR_SOI; return 0; }
    j->pos=2;

    int guarda=0;
    while(j->pos<j->size && guarda<4096){
        guarda++;
        while(j->pos<j->size && j->data[j->pos]!=0xFF) j->pos++;
        if(j->pos>=j->size) break;
        while(j->pos<j->size && j->data[j->pos]==0xFF) j->pos++;
        if(j->pos>=j->size) break;

        int m=j->data[j->pos++];

        if(m==M_EOI) break;
        if(m==M_SOI) continue;
        if(m>=M_RST0 && m<=M_RST0+7) continue;
        if(m==0x01) continue;

        int len=jm_u16(j);
        if(len<2){ j->erro=JPEG_ERR_SOF; return 0; }
        int corpo=len-2;
        uint32_t inicio=j->pos;

        switch(m){
            case M_DQT: if(!parse_dqt(j,corpo)) return 0; break;
            case M_DHT: if(!parse_dht(j,corpo)) return 0; break;
            case M_SOF0:
            case M_SOF1:
            case M_SOF2:
                if(!parse_sof(j,m)) return 0;
                break;
            case M_DRI:
                j->restart_interval=(uint16_t)jm_u16(j);
                break;
            case M_SOS:
                if(!parse_sos(j)) return 0;
                if(parar_no_sos) return 1;
                break;
            default: break;
        }
        j->pos=inicio+(uint32_t)corpo;
    }
    if(parar_no_sos){ j->erro=JPEG_ERR_SOS; return 0; }
    return 1;
}

/* ============================================================================
   [10] YCbCr -> RGB (BT.601 full range, Q10)
============================================================================ */

static inline uint8_t clip8(int v){
    if(v<0)return 0;
    if(v>255)return 255;
    return (uint8_t)v;
}

static void ycbcr_rgb(uint8_t Y,uint8_t Cb,uint8_t Cr,
                      uint8_t* r,uint8_t* g,uint8_t* b){
    int cb=(int)Cb-128, cr=(int)Cr-128, y=(int)Y;
    *r=clip8(y + ((1436*cr)>>10));
    *g=clip8(y - ((352*cb + 731*cr)>>10));
    *b=clip8(y + ((1815*cb)>>10));
}

/* ============================================================================
   [11] API: jpeg_probe
============================================================================ */

int jpeg_probe(const uint8_t* data,uint32_t size,jpeg_info_t* out){
    if(!data||size<4||!out) return 0;
    memset(out,0,sizeof(jpeg_info_t));

    init_K();

    jdec_t* j=&G_J;
    memset(j,0,sizeof(jdec_t));
    j->data=data; j->size=size;

    if(!parse_headers(j,0)){ out->ultimo_erro=j->erro; return 0; }

    out->largura=j->largura;
    out->altura=j->altura;
    out->n_comp=j->n_comp;
    out->ultimo_erro=JPEG_OK;
    return 1;
}

/* ============================================================================
   [12] API: jpeg_decode
============================================================================ */

int jpeg_decode(const uint8_t* data,uint32_t size,
                uint8_t* rgb,uint32_t rgb_cap,jpeg_info_t* info){
    if(!data||!rgb||size<4) return 0;

    init_K();

    jdec_t* j=&G_J;
    memset(j,0,sizeof(jdec_t));
    j->data=data; j->size=size;
    if(info) memset(info,0,sizeof(jpeg_info_t));

    if(!parse_headers(j,1)){
        if(info) info->ultimo_erro=j->erro;
        return 0;
    }

    uint32_t need=(uint32_t)j->largura*j->altura*3;
    if(rgb_cap<need){
        j->erro=JPEG_ERR_BUFFER;
        if(info) info->ultimo_erro=j->erro;
        return 0;
    }

    for(int i=0;i<j->n_comp;i++){
        comp_t* c=&j->comp[i];
        if(!j->qt_ok[c->tq]){ j->erro=JPEG_ERR_DQT; goto falha; }
        if(!j->hdc[c->td].valido||!j->hac[c->ta].valido){
            j->erro=JPEG_ERR_DHT; goto falha;
        }
    }

    if(info){
        info->largura=j->largura;
        info->altura=j->altura;
        info->n_comp=j->n_comp;
    }

    memset(rgb,128,need);

    jr_reset(j);
    j->restart_count=0;

    for(int my=0;my<j->mcus_y && !j->stream_fim;my++){
        for(int mx=0;mx<j->mcus_x && !j->stream_fim;mx++){

            if(j->restart_interval>0 &&
               j->restart_count==(int)j->restart_interval){
                jr_reset(j);
                while(j->pos+1<j->size){
                    if(j->data[j->pos]==0xFF){
                        int m=j->data[j->pos+1];
                        if(m>=M_RST0 && m<=M_RST0+7){ j->pos+=2; break; }
                        if(m==0x00||m==0xFF){ j->pos++; continue; }
                        break;
                    }
                    j->pos++;
                }
                for(int i=0;i<j->n_comp;i++) j->comp[i].dc_pred=0;
                j->restart_count=0;
            }

            int falhou=0;
            for(int ci=0;ci<j->n_comp && !falhou;ci++){
                comp_t* c=&j->comp[ci];
                for(int by=0;by<c->blocos_v && !falhou;by++){
                    for(int bx=0;bx<c->blocos_h && !falhou;bx++){
                        uint8_t* dst=j->mcu_buf[ci]+(by*8)*c->stride+bx*8;
                        if(!decode_bloco(j,c,dst,c->stride)) falhou=1;
                    }
                }
            }
            if(falhou && j->erro!=JPEG_OK) break;
            j->restart_count++;

            int px0=mx*j->mcu_w;
            int py0=my*j->mcu_h;

            for(int yy=0;yy<j->mcu_h;yy++){
                int py=py0+yy;
                if(py>=(int)j->altura) break;
                uint8_t* out=rgb+((uint32_t)py*j->largura)*3;

                for(int xx=0;xx<j->mcu_w;xx++){
                    int px=px0+xx;
                    if(px>=(int)j->largura) break;
                    uint8_t* p=out+(uint32_t)px*3;

                    if(j->n_comp==1){
                        comp_t* c=&j->comp[0];
                        int sy=yy*c->v/j->v_max;
                        int sx=xx*c->h/j->h_max;
                        uint8_t v=j->mcu_buf[0][sy*c->stride+sx];
                        p[0]=p[1]=p[2]=v;
                    } else {
                        uint8_t Y,Cb,Cr;
                        {
                            comp_t* c=&j->comp[0];
                            Y=j->mcu_buf[0][(yy*c->v/j->v_max)*c->stride
                                            + (xx*c->h/j->h_max)];
                        }
                        {
                            comp_t* c=&j->comp[1];
                            Cb=j->mcu_buf[1][(yy*c->v/j->v_max)*c->stride
                                             + (xx*c->h/j->h_max)];
                        }
                        {
                            comp_t* c=&j->comp[2];
                            Cr=j->mcu_buf[2][(yy*c->v/j->v_max)*c->stride
                                             + (xx*c->h/j->h_max)];
                        }
                        ycbcr_rgb(Y,Cb,Cr,&p[0],&p[1],&p[2]);
                    }
                }
            }
        }
    }

    if(j->erro!=JPEG_OK){
        if(info) info->ultimo_erro=j->erro;
        return 0;
    }
    if(info) info->ultimo_erro=JPEG_OK;
    return 1;

falha:
    if(info) info->ultimo_erro=j->erro;
    return 0;
}

/* ============================================================================
   [13] TEXTO DOS ERROS
============================================================================ */

const char* jpeg_erro_str(int err){
    switch(err){
        case JPEG_OK:              return "ok";
        case JPEG_ERR_SOI:         return "sem SOI";
        case JPEG_ERR_SOF:         return "SOF invalido/progressivo";
        case JPEG_ERR_PRECISAO:    return "nao e 8-bit";
        case JPEG_ERR_COMPONENTES: return "componentes invalidos";
        case JPEG_ERR_SAMPLING:    return "sampling invalido";
        case JPEG_ERR_DHT:         return "Huffman ausente";
        case JPEG_ERR_DQT:         return "quantizacao ausente";
        case JPEG_ERR_SOS:         return "SOS invalido";
        case JPEG_ERR_ENTROPY:     return "erro entropy";
        case JPEG_ERR_DIMENSAO:    return "dimensao fora do limite";
        case JPEG_ERR_BUFFER:      return "buffer pequeno";
        default:                   return "erro desconhecido";
    }
}
