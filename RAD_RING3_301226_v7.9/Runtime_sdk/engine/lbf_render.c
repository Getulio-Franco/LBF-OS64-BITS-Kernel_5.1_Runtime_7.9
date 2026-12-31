/* ============================================================================
   LBF RENDER v1.1 — implementacao
   
   LUZ INTERPOLADA
   A grelha guarda 0..15 por bloco. Para um pixel em (x,y) local do bloco,
   a posicao relativa ao CENTRO do bloco e u=(x+0.5)/T-0.5. Isso poe o
   pixel entre dois centros de bloco vizinhos -> interpolacao bilinear dos
   4 valores da vizinhanca 3x3. No centro do bloco o resultado e exactamente
   o valor da grelha; nas bordas mistura com o vizinho. Sem degraus.
   
   Os pesos e os indices do par sao iguais para TODOS os blocos:
   precalculados uma vez em rnd_init.
   
   AO
   Oclusao por canto, a la Minecraft: dois lados solidos = oclusao forte.
   Cozida no scratch ANTES do blit, so na zona do canto. Blocos enterrados
   (4 vizinhos solidos) sao saltados: nao tinham canto visivel e a AO
   produzia 4 manchas por bloco.
   
   MONTANHAS
   Heightmap periodica em cache (RND_MT_PERIOD colunas por camada).
   O ruido caro e o mix da neblina correm UMA vez por mundo/bioma; por
   frame fica 1 leitura de altura + 3 comparacoes + 1 write por pixel.
   O portao tem ZONA MORTA: sem ela o smoothstep deixava uma saia de
   1 px colada ao horizonte entre macicos.
============================================================================ */

#include "lbf_render.h"
#include "lbf_gfx.h"
#include "string.h"

/* ---------------------------------------------------------------------------
   [1] ESTADO DO TILEMAP
============================================================================ */
static uint32_t art[RND_TILE_MAX * RND_TILE_MAX];
static uint8_t  cob[RND_TILE_MAX * RND_TILE_MAX];   /* 1 = pixel pintado */
static int T = 0;
static int ox = 0, oy = 0;              /* origem do bloco no ecra */

static const uint8_t* LG = 0;  static int LC = 0, LR = 0;
static const uint8_t* TP = 0;  static const uint8_t* SOL = 0; static int NT = 0;
static const int16_t* ALT = 0;

static int bil = 1;
static int ao_f = 34;
static int piso_def = 22;
static uint32_t esc = 0x080A10;

/* pesos 8.8 e indice do par, por posicao local */
static int bwx[RND_TILE_MAX], bwy[RND_TILE_MAX];
static int bix[RND_TILE_MAX], biy[RND_TILE_MAX];

/* ---------------------------------------------------------------------------
   [2] HELPERS DE MUNDO
============================================================================ */
static uint32_t h2(uint32_t x, uint32_t y, uint32_t s){
    uint32_t h = x*374761393u + y*668265263u + s*2246822519u;
    h = (h ^ (h>>13)) * 1274126177u;
    return h ^ (h>>16);
}
static int Luz(int c, int r){
    if(!LG) return 15;
    if(c < 0) c = 0; if(c >= LC) c = LC-1;
    if(r < 0) r = 0; if(r >= LR) r = LR-1;
    return LG[(size_t)r*(size_t)LC + (size_t)c];
}
static int Solido(int c, int r){
    if(!TP || !SOL) return 0;
    if(c < 0 || c >= LC || r < 0 || r >= LR) return 0;
    int t = TP[(size_t)r*(size_t)LC + (size_t)c];
    if(t < 0 || t >= NT) return 0;
    return SOL[t] ? 1 : 0;
}

/* ---------------------------------------------------------------------------
   [3] CONFIGURACAO
============================================================================ */
void rnd_init(int tile){
    if(tile < 1) tile = 1;
    if(tile > RND_TILE_MAX) tile = RND_TILE_MAX;
    T = tile;
    memset(art, 0, sizeof(art));
    memset(cob, 0, sizeof(cob));
    for(int k = 0; k < T; k++){
        /* u = (k+0.5)/T - 0.5, em 8.8 (256 = 1.0) */
        int u = (k*256 + 128)/T - 128;
        if(u < 0){ bix[k] = 0; bwx[k] = u + 256; }
        else     { bix[k] = 1; bwx[k] = u; }
        if(bwx[k] > 256) bwx[k] = 256;
        if(bwx[k] < 0)   bwx[k] = 0;
        biy[k] = bix[k]; bwy[k] = bwx[k];
    }
}
void rnd_luz(const uint8_t* g, int cols, int rows){ LG=g; LC=cols; LR=rows; }
void rnd_tipos(const uint8_t* t, const uint8_t* s, int n){ TP=t; SOL=s; NT=n; }
void rnd_altura(const int16_t* a){ ALT=a; }
void rnd_cfg(int bilinear, int ao_forca, int piso, uint32_t escuro){
    bil = bilinear ? 1 : 0;
    ao_f = ao_forca < 0 ? 0 : (ao_forca > 100 ? 100 : ao_forca);
    piso_def = piso < 0 ? 0 : (piso > 100 ? 100 : piso);
    esc = escuro & 0xFFFFFF;
}
int rnd_pronto(void){ return (T > 0 && LG != 0); }

/* ---------------------------------------------------------------------------
   [4] PINTURA DA ARTE
   
   rnd_rect tem a MESMA assinatura de graphics_fill_rect: o jogo troca o
   #define e o Draw_Bloco passa a pintar no scratch sem mudar uma linha.
============================================================================ */
void rnd_begin(int px, int py){
    ox = px; oy = py;
    if(T > 0) memset(cob, 0, (size_t)T*(size_t)T);
}

void rnd_fill(uint32_t cor){
    uint32_t c = cor & 0xFFFFFF;
    for(int i = 0; i < T*T; i++){ art[i] = c; cob[i] = 1; }
}

void rnd_rect(int x, int y, int w, int h, uint32_t cor){
    if(T <= 0 || w <= 0 || h <= 0) return;
    int lx = x - ox, ly = y - oy;
    int x0 = lx, y0 = ly, x1 = lx + w, y1 = ly + h;
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 > T) x1 = T;
    if(y1 > T) y1 = T;
    if(x1 <= x0 || y1 <= y0) return;
    uint32_t c = cor & 0xFFFFFF;
    for(int yy = y0; yy < y1; yy++){
        uint32_t* row = art + (size_t)yy*(size_t)T;
        uint8_t*  cr  = cob + (size_t)yy*(size_t)T;
        for(int xx = x0; xx < x1; xx++){ row[xx] = c; cr[xx] = 1; }
    }
}

/* ---------------------------------------------------------------------------
   [5] OCLUSAO DE AMBIENTE
============================================================================ */
void rnd_ao(int c, int r){
    if(T <= 0 || ao_f <= 0 || !TP) return;
    /* bloco enterrado nao tem canto visivel */
    if(Solido(c-1,r) && Solido(c+1,r) && Solido(c,r-1) && Solido(c,r+1)) return;
    int rad = T/3; if(rad < 3) rad = 3; if(rad > T) rad = T;

    /* cantos: [qx,qy, ax,ay, bx,by, dx,dy] */
    static const int K[4][8] = {
        {0,0, -1,0, 0,-1, -1,-1},
        {1,0,  1,0, 0,-1,  1,-1},
        {0,1, -1,0, 0, 1, -1, 1},
        {1,1,  1,0, 0, 1,  1, 1}
    };
    for(int k = 0; k < 4; k++){
        const int* q = K[k];
        int A = Solido(c+q[2], r+q[3]);
        int B = Solido(c+q[4], r+q[5]);
        int D = Solido(c+q[6], r+q[7]);
        int occ = (A && B) ? 3 : (A + B + D);
        if(occ <= 0) continue;
        int forca = (occ * ao_f * 255) / (3*100);
        if(forca <= 0) continue;

        int bx = q[0] ? (T - rad) : 0;
        int by = q[1] ? (T - rad) : 0;
        for(int yy = 0; yy < rad; yy++){
            int gy = q[1] ? (rad-1-yy) : yy;
            int fy = rad - gy; if(fy < 0) fy = 0;
            uint32_t* row = art + (size_t)(by+yy)*(size_t)T;
            for(int xx = 0; xx < rad; xx++){
                int gx = q[0] ? (rad-1-xx) : xx;
                int fx = rad - gx; if(fx < 0) fx = 0;
                int w = (forca * fx * fy) / (rad*rad);
                if(w <= 0) continue;
                int mul = 256 - w; if(mul < 0) mul = 0;
                uint32_t m = row[bx+xx];
                int R = (((m>>16)&255)*mul)>>8;
                int G = (((m>>8)&255)*mul)>>8;
                int Bl= ((m&255)*mul)>>8;
                row[bx+xx] = ((uint32_t)R<<16)|((uint32_t)G<<8)|(uint32_t)Bl;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
   [6] BLIT COM LUZ
============================================================================ */
void rnd_blit_ex(int c, int r, int piso){
    GfxSurf* S = gfx_surf();
    if(!S->base || T <= 0) return;
    if(piso < 0) piso = 0; if(piso > 100) piso = 100;

    int x0 = ox, y0 = oy, x1 = ox+T, y1 = oy+T;
    if(x0 < S->cx0) x0 = S->cx0;
    if(y0 < S->cy0) y0 = S->cy0;
    if(x1 > S->cx1) x1 = S->cx1;
    if(y1 > S->cy1) y1 = S->cy1;
    if(x1 <= x0 || y1 <= y0) return;

    /* vizinhanca 3x3 em escala 0..255 (15*17=255) */
    int nb[3][3];
    for(int i = 0; i < 3; i++)
        for(int j = 0; j < 3; j++)
            nb[i][j] = Luz(c-1+j, r-1+i) * 17;

    int p0 = (piso*256)/100;
    int kk = ((100-piso)*256)/100;
    int er = (esc>>16)&255, eg = (esc>>8)&255, eb = esc&255;
    int bpp = S->bpp;

    for(int y = y0-oy; y < y1-oy; y++){
        int sy = oy + y;
        uint8_t* row = S->base + (size_t)sy*(size_t)S->pitch;
        const uint32_t* a = art + (size_t)y*(size_t)T;
        int i0 = biy[y], i1 = i0+1, fy = bwy[y];
        const int* nA = nb[i0];
        const int* nB = nb[i1];

        const uint8_t* cb = cob + (size_t)y*(size_t)T;
        for(int x = x0-ox; x < x1-ox; x++){
            if(!cb[x]) continue;          /* nao pintado: deixa o fundo passar */
            int sx = ox + x;
            int L;
            if(bil){
                int j0 = bix[x], j1 = j0+1, fx = bwx[x];
                int A = nA[j0], B = nA[j1];
                int C = nB[j0], D = nB[j1];
                int t = A + (((B-A)*fx)>>8);
                int b = C + (((D-C)*fx)>>8);
                L = t + (((b-t)*fy)>>8);
            } else {
                L = nb[1][1];
            }
            int p = p0 + ((L*kk)>>8);
            uint32_t m = a[x];
            int R = er + (((((int)((m>>16)&255)) - er)*p)>>8);
            int G = eg + (((((int)((m>>8)&255)) - eg)*p)>>8);
            int Bl= eb + (((((int)(m&255))      - eb)*p)>>8);
            if(R < 0) R = 0; if(R > 255) R = 255;
            if(G < 0) G = 0; if(G > 255) G = 255;
            if(Bl< 0) Bl= 0; if(Bl> 255) Bl= 255;

            if(bpp == 4){
                ((uint32_t*)row)[sx] = ((uint32_t)R<<16)|((uint32_t)G<<8)|(uint32_t)Bl;
            } else {
                uint8_t* q = row + (size_t)sx*3;
                q[0] = (uint8_t)Bl; q[1] = (uint8_t)G; q[2] = (uint8_t)R;
            }
        }
    }
}
void rnd_blit(int c, int r){ rnd_blit_ex(c, r, piso_def); }

/* ---------------------------------------------------------------------------
   [7] FUNDO DE CAVERNA
============================================================================ */
void rnd_cave(int px, int py, int c, int r, uint32_t base, uint32_t realce){
    if(T <= 0) return;
    rnd_begin(px, py);
    rnd_fill(base);
    uint32_t h = h2((uint32_t)c, (uint32_t)r, 0x7A11u);
    int t3 = T/3; if(t3 < 2) t3 = 2;
    if(h & 1u) rnd_rect(px + 2 + (int)(h%4), py + t3,     T/3, 2, realce);
    if(h & 2u) rnd_rect(px + T/2,            py + T*2/3, T/4, 2, realce);
    if(h & 4u) rnd_rect(px + 2,              py + T-2,   T-4, 1, realce);
    rnd_blit_ex(c, r, 10);
}

/* ---------------------------------------------------------------------------
   [8] HELPERS DE RUIDO / COR — privados do modulo
   
   Nao usam o frand/ruido1 do jogo: o motor nao pode consumir a
   sequencia do RNG, senao a geracao de mundo mudava conforme o
   que se desenhou.
============================================================================ */
static uint32_t mh(uint32_t x,uint32_t y,uint32_t s){
    uint32_t h = x*374761393u + y*668265263u + s*2246822519u;
    h = (h ^ (h>>13)) * 1274126177u;
    return h ^ (h>>16);
}
static int mnoise(int x,int per,uint32_t s){
    if(per<1) per=1;
    int i0 = x/per;
    int frac = x - i0*per;
    if(frac<0){ frac+=per; i0--; }
    int t = (frac*256)/per;
    t = (t*t*(768-2*t))>>16;              /* smoothstep em 8.8 */
    if(t<0)t=0; if(t>256)t=256;
    int a = (int)(mh((uint32_t)i0,   0,s)&0xFFFF);
    int b = (int)(mh((uint32_t)i0+1u,0,s)&0xFFFF);
    return a + (((b-a)*t)>>8);            /* 0..65535 */
}
static uint32_t mmix(uint32_t a,uint32_t b,int pct){
    if(pct<0)pct=0; if(pct>100)pct=100;
    int ar=(a>>16)&255, ag=(a>>8)&255, ab=a&255;
    int br=(b>>16)&255, bg=(b>>8)&255, bb=b&255;
    int R=ar+((br-ar)*pct)/100;
    int G=ag+((bg-ag)*pct)/100;
    int B=ab+((bb-ab)*pct)/100;
    return ((uint32_t)R<<16)|((uint32_t)G<<8)|(uint32_t)B;
}
static uint32_t mshade(uint32_t c,int d){
    int R=(int)((c>>16)&255)+d, G=(int)((c>>8)&255)+d, B=(int)(c&255)+d;
    if(R<0)R=0; if(R>255)R=255;
    if(G<0)G=0; if(G>255)G=255;
    if(B<0)B=0; if(B>255)B=255;
    return ((uint32_t)R<<16)|((uint32_t)G<<8)|(uint32_t)B;
}

/* ---------------------------------------------------------------------------
   [8b] MONTANHAS — heightmap periodica em cache
============================================================================ */
#define RND_MT_PERIOD 4096
#define RND_MT_HB_MAX 256

/* limiar do portao e zona morta: sem isto o smoothstep deixa uma saia
   de 1 px colada ao horizonte entre macicos */
#define MT_GATE_LIMIAR  30000
#define MT_GATE_MORTO   10
#define MT_H_MIN        3

static int16_t  mt_h[3][RND_MT_PERIOD];
static int16_t  mt_cap[3][RND_MT_PERIOD];
static uint32_t mt_haze[3][RND_MT_HB_MAX];
static uint32_t mt_col[3], mt_top[3], mt_capcol[3];
static int      mt_hb[3];
static uint32_t mt_sig_h=0, mt_sig_c=0;

static int mt_amp_pct  = 15;
static int mt_gate_lim = 30000;

void rnd_mt_cfg(int amp_pct,int gate_limiar){
    if(amp_pct<5) amp_pct=5; if(amp_pct>60) amp_pct=60;
    if(gate_limiar<15000) gate_limiar=15000;
    if(gate_limiar>40000) gate_limiar=40000;
    mt_amp_pct=amp_pct; mt_gate_lim=gate_limiar;
}

/* ---------------------------------------------------------------------------
   [8b] MONTANHAS — perfil triangular com fractal noise
   
   Diferenca da versao anterior:
   - 3 oitavas de ruido (fractal) em vez de 1 -> irregularidade natural
   - pow(h, 1.4) para afiar os picos (antes era linear)
   - portao mais estreito -> macicos separados, nao colinas continuas
   - perfil triangular: base larga, topo estreito (como montanhas reais)
--------------------------------------------------------------------------- */
static void mt_build_h(int camadas,int neve,int gh,uint32_t semente){
    for(int l=camadas-1;l>=0;l--){
        int amp=(gh*15)/100;
        amp=amp-(amp*l)/5;
        if(amp<10) amp=10;
        
        /* tres escalas de ruido: macro, medio, detalhe */
        int per1=46+l*34;      /* forma geral do macico */
        int per2=per1/3;       /* sub-picos */
        int per3=per1/7;       /* irregularidade fina */
        int gper=240+l*80;     /* distancia entre macicos */
        
        uint32_t sd=semente^(0x1000u+(uint32_t)l*77u);
        uint32_t gd=sd^0x51DE7u;
        
        for(int i=0;i<RND_MT_PERIOD;i++){
            /* fractal noise: 3 oitavas com pesos 0.6/0.3/0.1 */
            int n1=mnoise(i,per1,sd);
            int n2=mnoise(i,per2,sd^0x2000u);
            int n3=mnoise(i,per3,sd^0x4000u);
            int n=(n1*6 + n2*3 + n3*1)/10;   /* 0..65535 */
            
            /* normalizar para 0..100 */
            int shape=30+(n*70)/65535;
            
            /* AFIAR OS PICOS: pow(shape/100, 1.4) * 100 */
            /* aproximacao inteira: (shape*shape*shape)/(100*100) */
            int sharp=(shape*shape*shape)/(100*100);
            if(sharp<10) sharp=10;
            
            /* portao: separa macicos */
            int g=mnoise(i,gper,gd);
            int t=g-26000;
            if(t<0) t=0;
            t=(t*100)/(65535-26000);
            if(t>100) t=100;
            int gate=(t*t*(300-2*t))/10000;
            if(gate<MT_GATE_MORTO) gate=0;
            
            int h=(amp*sharp*gate)/10000;
            if(h<MT_H_MIN) h=0;
            if(h>gh-4) h=gh-4;
            mt_h[l][i]=(int16_t)h;
            
            /* neve so nos picos altos */
            int cn=0;
            if(neve && h>(amp*60)/100){
                cn=h/6; if(cn<2) cn=2;
            }
            mt_cap[l][i]=(int16_t)cn;
        }
    }
}

static void mt_build_c(int camadas,int gh,uint32_t cor_base,uint32_t cor_ceu){
    for(int l=camadas-1;l>=0;l--){
        int amp=(gh*mt_amp_pct)/100;
        amp=amp-(amp*l)/5;
        if(amp<10) amp=10;
        int fade=16+l*22;
        uint32_t col=mmix(mshade(cor_base,-14+l*8),cor_ceu,fade);
        mt_col[l]=col;
        mt_top[l]=mshade(col,16);
        mt_capcol[l]=mmix(0xF0F8FF,col,20+l*18);
        int hb=(amp*26)/100;
        if(hb<4) hb=4;
        if(hb>RND_MT_HB_MAX) hb=RND_MT_HB_MAX;
        mt_hb[l]=hb;
        /* neblina: 1 cor por linha, de baixo (k=0) para cima */
        for(int k=0;k<hb;k++){
            int pct=((k+1)*fade)/(hb*2);
            mt_haze[l][k]=mmix(col,cor_ceu,pct);
        }
    }
}

void rnd_montanhas(int gx,int gy,int gw,int gh,
                   int cam_x,int horizonte_y,
                   uint32_t cor_base,uint32_t cor_ceu,
                   int camadas,int neve,uint32_t semente)
{
    if(gw<=0||gh<=0) return;
    if(camadas<1) camadas=1;
    if(camadas>3) camadas=3;
    if(horizonte_y>gy+gh) horizonte_y=gy+gh;
    if(horizonte_y<=gy+6) return;

    GfxSurf* S=gfx_surf();
    if(!S->base) return;
    int bpp=S->bpp;

    int x0=gx, x1=gx+gw;
    if(x0<S->cx0) x0=S->cx0;
    if(x1>S->cx1) x1=S->cx1;
    if(x1<=x0) return;
    int yclip0=(horizonte_y<S->cy1)?horizonte_y:S->cy1;
    if(yclip0<=S->cy0) return;

    /* assinaturas: so recalcula quando algo que alimenta o cache muda */
        uint32_t sh=semente ^ (uint32_t)(camadas*7u) ^ (uint32_t)(neve*131u)
                        ^ (uint32_t)(gh*2654435761u)
                        ^ (uint32_t)(mt_amp_pct*13u) ^ (uint32_t)mt_gate_lim;
    uint32_t sc=cor_base ^ (cor_ceu*2654435761u)
                        ^ (uint32_t)(camadas*7u) ^ (uint32_t)(gh*97u)
                        ^ (uint32_t)(mt_amp_pct*13u);
    if(sh!=mt_sig_h){ mt_build_h(camadas,neve,gh,semente); mt_sig_h=sh; }
    if(sc!=mt_sig_c){ mt_build_c(camadas,gh,cor_base,cor_ceu); mt_sig_c=sc; }

    /* da mais distante para a mais proxima (a da frente tapa) */
    for(int l=camadas-1;l>=0;l--){
        int off=(cam_x*(10+l*13))/100;
        const int16_t*  H =mt_h[l];
        const int16_t*  CP=mt_cap[l];
        const uint32_t* HZ=mt_haze[l];
        uint32_t col=mt_col[l], top=mt_top[l], capc=mt_capcol[l];
        int hb=mt_hb[l];
        int hz0=horizonte_y-hb;

        for(int sx=x0;sx<x1;sx++){
            int wxp=(sx-gx)+off;
            int idx=wxp % RND_MT_PERIOD;
            if(idx<0) idx+=RND_MT_PERIOD;
            int h=H[idx];
            if(h<=0) continue;                 /* recorte: ceu a mostra */
            int ytop=horizonte_y-h;
            if(ytop<gy) ytop=gy;
            if(ytop<S->cy0) ytop=S->cy0;
            if(ytop>=yclip0) continue;
            int capfim=ytop+CP[idx];

            for(int y=ytop;y<yclip0;y++){
                uint32_t cc;
                if(y==ytop)          cc=top;
                else if(y<capfim)    cc=capc;
                else if(y>=hz0)      cc=HZ[horizonte_y-1-y];
                else                 cc=col;
                uint8_t* row=S->base+(size_t)y*(size_t)S->pitch;
                if(bpp==4) ((uint32_t*)row)[sx]=cc;
                else {
                    uint8_t* p=row+(size_t)sx*3;
                    p[0]=(uint8_t)(cc&255);
                    p[1]=(uint8_t)((cc>>8)&255);
                    p[2]=(uint8_t)((cc>>16)&255);
                }
            }
        }
    }
}

/* ---------------------------------------------------------------------------
   [9] AGUA — profundidade, reflexo e brilho
============================================================================ */
void rnd_agua(int px,int py,int c,int r,
              int nivel8,int superficie,int tick,
              uint32_t cor_base,uint32_t cor_ceu,uint32_t cor_brilho)
{
    if(T<=0) return;
    if(nivel8<1) nivel8=1;
    if(nivel8>8) nivel8=8;

    int alt=(T*nivel8)/8; if(alt<4) alt=4;
    int topo=T-alt;

    rnd_begin(px,py);          /* ja limpa a cobertura */

    uint32_t rasa = mmix(cor_base,cor_ceu,38);    /* reflexo do ceu */
    uint32_t funda= mshade(cor_base,-34);

    /* gradiente vertical: reflexo em cima, escuro em baixo */
    for(int y=topo;y<T;y++){
        int t=((y-topo)*100)/(alt>0?alt:1);
        rnd_rect(px,py+y,T,1,mmix(rasa,funda,t));
    }

    if(superficie){
        /* onda: triangular suave, sem depender do msin do jogo */
        int fase=(tick*3 + c*24) & 255;
        int tri = (fase<128) ? (fase*2) : ((255-fase)*2);   /* 0..255 */
        int onda = ((tri-128)*2)/128;                       /* -2..+1 */
        int ys = topo+onda;
        if(ys<0) ys=0;
        if(ys>T-2) ys=T-2;
        rnd_rect(px,py+ys,T,2,mshade(rasa,40));
        rnd_rect(px,py+ys,T,1,mshade(rasa,64));

        /* brilho especular: so em algumas colunas */
        uint32_t hh=mh((uint32_t)c,(uint32_t)r,0x51A7u);
        if((hh&7u)==0u){
            int bx = 3 + (int)((hh>>4)%5u);
            int bw = T/3; if(bw<3) bw=3;
            int by = ys+3;
            if(by<T-1 && bx+bw<=T)
                rnd_rect(px+bx,py+by,bw,1,cor_brilho);
        }
        /* segunda faixa de reflexo, mais funda e mais fraca */
        if(alt>T/2){
            int y2=topo+alt/3;
            if(y2<T-1) rnd_rect(px,py+y2,T,1,mmix(rasa,funda,45));
        }
    }

    /* fundo do tile sempre mais escuro: assenta no bloco de baixo */
    rnd_rect(px,py+T-2,T,2,mshade(funda,-18));

    rnd_blit_ex(c,r,30);   /* agua mais visivel que a pedra no escuro */
}
