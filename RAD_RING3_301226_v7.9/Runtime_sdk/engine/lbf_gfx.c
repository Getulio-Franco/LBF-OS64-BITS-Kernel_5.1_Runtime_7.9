/* ============================================================================
   LBF GFX v1.0 — implementacao
   
   NOTA DE DESEMPENHO
   O caminho antigo (graphics_fill_rect -> sys_draw_rect -> sys_draw_put_pixel)
   faz, POR PIXEL: teste de null, 4 comparacoes de bounds, calculo de endereco,
   branch de bpp, store. Aqui o clip e feito UMA vez por rect/linha e o miolo
   e um ciclo de stores.
   
   gfx_rect: enche a 1a linha e faz memcpy para as restantes.
   gfx_vgrad: por linha monta uma LUT de 16 cores (o rampa de dither) e depois
              cada pixel e UM indice + UM store.
============================================================================ */

#include "lbf_gfx.h"
#include "graphics.h"
#include "string.h"

/* ---------------------------------------------------------------------------
   [1] ESTADO
============================================================================ */
static GfxSurf S;

/* Bayer 4x4 ordenado, 0..15. Padrao classico, sem ruido temporal. */
static const uint8_t BAY4[4][4] = {
    {  0,  8,  2, 10 },
    { 12,  4, 14,  6 },
    {  3, 11,  1,  9 },
    { 15,  7, 13,  5 }
};

/* ---------------------------------------------------------------------------
   [2] ACESSO A PIXEL (bpp 4 e 3)
============================================================================ */
static inline uint32_t row_rd(const uint8_t* r,int x,int bpp){
    if(bpp==4) return ((const uint32_t*)r)[x];
    const uint8_t* p=r+(size_t)x*3;
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16);
}
static inline void row_wr(uint8_t* r,int x,int bpp,uint32_t c){
    if(bpp==4){ ((uint32_t*)r)[x]=c; return; }
    uint8_t* p=r+(size_t)x*3;
    p[0]=(uint8_t)(c&0xFF);
    p[1]=(uint8_t)((c>>8)&0xFF);
    p[2]=(uint8_t)((c>>16)&0xFF);
}
static inline uint8_t* row_at(int y){
    return S.base + (size_t)y*(size_t)S.pitch;
}

/* ---------------------------------------------------------------------------
   [3] CLIP
============================================================================ */
static int clip_rect(int* x,int* y,int* w,int* h){
    if(!S.base || *w<=0 || *h<=0) return 0;
    int x0=*x, y0=*y, x1=*x+*w, y1=*y+*h;
    if(x0<S.cx0) x0=S.cx0;
    if(y0<S.cy0) y0=S.cy0;
    if(x1>S.cx1) x1=S.cx1;
    if(y1>S.cy1) y1=S.cy1;
    if(x1<=x0 || y1<=y0) return 0;
    *x=x0; *y=y0; *w=x1-x0; *h=y1-y0;
    return 1;
}

void gfx_clip(int x0,int y0,int x1,int y1){
    if(x0<0) x0=0;
    if(y0<0) y0=0;
    if(x1>S.w) x1=S.w;
    if(y1>S.h) y1=S.h;
    if(x1<x0) x1=x0;
    if(y1<y0) y1=y0;
    S.cx0=x0; S.cy0=y0; S.cx1=x1; S.cy1=y1;
}
void gfx_clip_reset(void){ gfx_clip(0,0,S.w,S.h); }

void gfx_bind(void){
    S.base  = graphics_get_buffer();
    S.pitch = screen_pitch;
    S.bpp   = bpp_bytes;
    S.w     = screen_w;
    S.h     = screen_h;
    if(S.bpp!=3 && S.bpp!=4) S.bpp=4;
    if(S.pitch<=0) S.pitch=S.w*S.bpp;
    if(S.w<0) S.w=0;
    if(S.h<0) S.h=0;
    gfx_clip_reset();
}
void gfx_bind_arena(int gx,int gy,int gw,int gh){
    gfx_bind();
    gfx_clip(gx,gy,gx+gw,gy+gh);
}
GfxSurf* gfx_surf(void){ return &S; }
int      gfx_ok(void){ return S.base!=0; }

/* ---------------------------------------------------------------------------
   [4] COR
============================================================================ */
uint32_t gfx_mix(uint32_t a,uint32_t b,int pct){
    if(pct<0)pct=0; if(pct>100)pct=100;
    int ar=(a>>16)&0xFF, ag=(a>>8)&0xFF, ab=a&0xFF;
    int br=(b>>16)&0xFF, bg=(b>>8)&0xFF, bb=b&0xFF;
    int r=ar+(br-ar)*pct/100;
    int g=ag+(bg-ag)*pct/100;
    int l=ab+(bb-ab)*pct/100;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)l;
}
uint32_t gfx_shade(uint32_t c,int d){
    int r=(int)((c>>16)&0xFF)+d;
    int g=(int)((c>>8)&0xFF)+d;
    int b=(int)(c&0xFF)+d;
    if(r<0)r=0; if(r>255)r=255;
    if(g<0)g=0; if(g>255)g=255;
    if(b<0)b=0; if(b>255)b=255;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}

/* ---------------------------------------------------------------------------
   [5] PRIMITIVAS SOLIDAS
============================================================================ */
void gfx_pixel(int x,int y,uint32_t c){
    if(!S.base) return;
    if(x<S.cx0||x>=S.cx1||y<S.cy0||y>=S.cy1) return;
    row_wr(row_at(y),x,S.bpp,c);
}
uint32_t gfx_get_pixel(int x,int y){
    if(!S.base) return 0;
    if(x<S.cx0||x>=S.cx1||y<S.cy0||y>=S.cy1) return 0;
    return row_rd(row_at(y),x,S.bpp);
}

/* enche uma linha JA recortada */
static void fill_row(int x,int y,int w,uint32_t c){
    uint8_t* r=row_at(y);
    if(S.bpp==4){
        uint32_t* d=(uint32_t*)r + x;
        for(int i=0;i<w;i++) d[i]=c;
    } else {
        uint8_t* p=r+(size_t)x*3;
        uint8_t b0=(uint8_t)(c&0xFF), b1=(uint8_t)((c>>8)&0xFF),
                b2=(uint8_t)((c>>16)&0xFF);
        for(int i=0;i<w;i++){ p[0]=b0; p[1]=b1; p[2]=b2; p+=3; }
    }
}

void gfx_span(int x,int y,int w,uint32_t c){
    int h=1;
    if(!clip_rect(&x,&y,&w,&h)) return;
    fill_row(x,y,w,c);
}

void gfx_rect(int x,int y,int w,int h,uint32_t c){
    if(!clip_rect(&x,&y,&w,&h)) return;
    fill_row(x,y,w,c);
    if(h<2) return;
    /* a 1a linha ja esta certa: copia-a para as outras */
    size_t off=(size_t)x*(size_t)S.bpp;
    size_t nb =(size_t)w*(size_t)S.bpp;
    uint8_t* src=row_at(y)+off;
    for(int j=1;j<h;j++)
        memcpy(row_at(y+j)+off, src, nb);
}

void gfx_frame(int x,int y,int w,int h,uint32_t c){
    if(w<=0||h<=0) return;
    gfx_span(x,     y,     w, c);
    gfx_span(x,     y+h-1, w, c);
    gfx_span(x,     y,     1, c);   /* altura 1: usa rect */
    gfx_rect(x,     y,     1, h, c);
    gfx_rect(x+w-1, y,     1, h, c);
}

void gfx_clear(uint32_t c){
    gfx_rect(S.cx0,S.cy0,S.cx1-S.cx0,S.cy1-S.cy0,c);
}

void gfx_line(int x0,int y0,int x1,int y1,uint32_t c){
    int dx = (x1>x0)?(x1-x0):(x0-x1);
    int dy = (y1>y0)?(y1-y0):(y0-y1);
    int sx = (x0<x1)?1:-1;
    int sy = (y0<y1)?1:-1;
    int err= dx-dy;
    for(int guard=0; guard<8192; guard++){
        gfx_pixel(x0,y0,c);
        if(x0==x1 && y0==y1) break;
        int e2=err*2;
        if(e2>-dy){ err-=dy; x0+=sx; }
        if(e2< dx){ err+=dx; y0+=sy; }
    }
}

/* disco: a meia-largura so diminui quando dy cresce -> O(r) total, sem sqrt */
void gfx_disc(int cx,int cy,int r,uint32_t c){
    if(r<0) return;
    if(r==0){ gfx_pixel(cx,cy,c); return; }
    int r2=r*r, hw=r;
    for(int dy=0;dy<=r;dy++){
        while(hw>0 && hw*hw+dy*dy>r2) hw--;
        gfx_span(cx-hw, cy+dy, hw*2+1, c);
        if(dy) gfx_span(cx-hw, cy-dy, hw*2+1, c);
    }
}

/* ---------------------------------------------------------------------------
   [6] GRADIENTE VERTICAL COM DITHER
   
   Por linha: t em 0..256 (8.8). O valor de cada canal fica em 8.8 tambem.
   Os 16 niveis de Bayer escolhem entre o inteiro e o inteiro+1 -> rampa
   suave sem faixas. Como o gradiente e so vertical, todos os pixels da
   linha partilham a mesma LUT de 16 cores.
============================================================================ */
static void grad_band(int x,int y,int w,int h,uint32_t ca,uint32_t cb){
    if(!clip_rect(&x,&y,&w,&h)) return;
    int ar=(ca>>16)&0xFF, ag=(ca>>8)&0xFF, ab=ca&0xFF;
    int br=(cb>>16)&0xFF, bg=(cb>>8)&0xFF, bb=cb&0xFF;
    int dr=br-ar, dg=bg-ag, db=bb-ab;
    int den=(h>1)?(h-1):1;

    for(int j=0;j<h;j++){
        int t=(j*256)/den;
        int vr=(ar<<8)+dr*t;
        int vg=(ag<<8)+dg*t;
        int vb=(ab<<8)+db*t;

        uint32_t lut[16];
        for(int k=0;k<16;k++){
            int off=k*16;
            int r=(vr+off)>>8, g=(vg+off)>>8, b=(vb+off)>>8;
            if(r>255)r=255; if(g>255)g=255; if(b>255)b=255;
            lut[k]=((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
        }
        /* roda a LUT para a fase Bayer desta linha: 1 indice por pixel */
        const uint8_t* brow=BAY4[(y+j)&3];
        uint32_t rl[4];
        for(int p=0;p<4;p++) rl[p]=lut[brow[p]];

        uint8_t* rp=row_at(y+j);
        if(S.bpp==4){
            uint32_t* d=(uint32_t*)rp + x;
            int i=0;
            for(; i+4<=w; i+=4){
                d[i+0]=rl[(x+i+0)&3];
                d[i+1]=rl[(x+i+1)&3];
                d[i+2]=rl[(x+i+2)&3];
                d[i+3]=rl[(x+i+3)&3];
            }
            for(; i<w; i++) d[i]=rl[(x+i)&3];
        } else {
            for(int i=0;i<w;i++) row_wr(rp,x+i,3,rl[(x+i)&3]);
        }
    }
}

void gfx_vgrad(int x,int y,int w,int h,uint32_t topo,uint32_t base){
    grad_band(x,y,w,h,topo,base);
}
void gfx_vgrad3(int x,int y,int w,int h,
                uint32_t topo,uint32_t meio,uint32_t base){
    if(h<=0) return;
    int h1=h/2;
    if(h1<1){ grad_band(x,y,w,h,topo,base); return; }
    grad_band(x, y,      w, h1,   topo, meio);
    grad_band(x, y+h1,   w, h-h1, meio, base);
}

/* ---------------------------------------------------------------------------
   [7] BLEND E ADITIVO
   pct/forca em 0..100, convertido para 8.8 uma vez por chamada.
============================================================================ */
void gfx_blend_rect(int x,int y,int w,int h,uint32_t c,int pct){
    if(!clip_rect(&x,&y,&w,&h)) return;
    if(pct<=0) return;
    if(pct>=100){ fill_row(x,y,w,c);
        size_t off=(size_t)x*(size_t)S.bpp, nb=(size_t)w*(size_t)S.bpp;
        uint8_t* src=row_at(y)+off;
        for(int j=1;j<h;j++) memcpy(row_at(y+j)+off,src,nb);
        return; }
    int p=(pct*256)/100;
    int cr=(c>>16)&0xFF, cg=(c>>8)&0xFF, cb=c&0xFF;
    for(int j=0;j<h;j++){
        uint8_t* rp=row_at(y+j);
        for(int i=0;i<w;i++){
            uint32_t d=row_rd(rp,x+i,S.bpp);
            int r=(int)((d>>16)&0xFF), g=(int)((d>>8)&0xFF), b=(int)(d&0xFF);
            r+= ((cr-r)*p)>>8;
            g+= ((cg-g)*p)>>8;
            b+= ((cb-b)*p)>>8;
            if(r<0)r=0; if(r>255)r=255;
            if(g<0)g=0; if(g>255)g=255;
            if(b<0)b=0; if(b>255)b=255;
            row_wr(rp,x+i,S.bpp,
                   ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b);
        }
    }
}

void gfx_add_rect(int x,int y,int w,int h,uint32_t c,int forca){
    if(!clip_rect(&x,&y,&w,&h)) return;
    if(forca<=0) return;
    if(forca>100) forca=100;
    int f=(forca*256)/100;
    int ar=((c>>16)&0xFF)*f, ag=((c>>8)&0xFF)*f, ab=(c&0xFF)*f;
    for(int j=0;j<h;j++){
        uint8_t* rp=row_at(y+j);
        const uint8_t* brow=BAY4[(y+j)&3];
        for(int i=0;i<w;i++){
            int off=brow[(x+i)&3]*16;
            uint32_t d=row_rd(rp,x+i,S.bpp);
            int r=(int)((d>>16)&0xFF)+((ar+off)>>8);
            int g=(int)((d>>8)&0xFF)+((ag+off)>>8);
            int b=(int)(d&0xFF)+((ab+off)>>8);
            if(r>255)r=255; if(g>255)g=255; if(b>255)b=255;
            row_wr(rp,x+i,S.bpp,
                   ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b);
        }
    }
}

/* halo radial aditivo com queda quadratica e dither */
void gfx_glow(int cx,int cy,int r,uint32_t c,int forca){
    if(!S.base || r<=0 || forca<=0) return;
    if(forca>100) forca=100;
    int x=cx-r, y=cy-r, w=r*2+1, h=r*2+1;
    if(!clip_rect(&x,&y,&w,&h)) return;
    int r2=r*r;
    int cr=(c>>16)&0xFF, cg=(c>>8)&0xFF, cb=c&0xFF;
    for(int j=0;j<h;j++){
        int py=y+j, dy=py-cy;
        int dy2=dy*dy;
        if(dy2>r2) continue;
        uint8_t* rp=row_at(py);
        const uint8_t* brow=BAY4[py&3];
        for(int i=0;i<w;i++){
            int px=x+i, dx=px-cx;
            int d2=dx*dx+dy2;
            if(d2>r2) continue;
            /* queda: 1 no centro, 0 na borda, ao quadrado */
            int q=((r2-d2)*256)/r2;
            int inten=(forca*q*q)>>16;      /* 0..100 */
            if(inten<=0) continue;
            int off=brow[px&3]*16;
            uint32_t d=row_rd(rp,px,S.bpp);
            int rr=(int)((d>>16)&0xFF)+(((cr*inten)+off)>>8);
            int gg=(int)((d>>8)&0xFF)+(((cg*inten)+off)>>8);
            int bb=(int)(d&0xFF)+(((cb*inten)+off)>>8);
            if(rr>255)rr=255; if(gg>255)gg=255; if(bb>255)bb=255;
            row_wr(rp,px,S.bpp,
                   ((uint32_t)rr<<16)|((uint32_t)gg<<8)|(uint32_t)bb);
        }
    }
}

/* ---------------------------------------------------------------------------
   [8] BLIT
============================================================================ */
static void blit_core(int dx,int dy,int w,int h,
                      const uint32_t* src,int sp,int use_key,uint32_t key){
    if(!S.base || !src || w<=0 || h<=0) return;
    int sx0=0, sy0=0;
    int x0=dx, y0=dy, x1=dx+w, y1=dy+h;
    if(x0<S.cx0){ sx0+=S.cx0-x0; x0=S.cx0; }
    if(y0<S.cy0){ sy0+=S.cy0-y0; y0=S.cy0; }
    if(x1>S.cx1) x1=S.cx1;
    if(y1>S.cy1) y1=S.cy1;
    if(x1<=x0 || y1<=y0) return;
    int nw=x1-x0, nh=y1-y0;
    for(int j=0;j<nh;j++){
        const uint32_t* s=src+(size_t)(sy0+j)*(size_t)sp+sx0;
        uint8_t* rp=row_at(y0+j);
        if(!use_key && S.bpp==4){
            memcpy((uint32_t*)rp+x0, s, (size_t)nw*4);
            continue;
        }
        for(int i=0;i<nw;i++){
            uint32_t c=s[i];
            if(use_key && (c&0xFFFFFF)==(key&0xFFFFFF)) continue;
            row_wr(rp,x0+i,S.bpp,c);
        }
    }
}
void gfx_blit(int dx,int dy,int w,int h,const uint32_t* src,int sp){
    blit_core(dx,dy,w,h,src,sp,0,0);
}
void gfx_blit_key(int dx,int dy,int w,int h,const uint32_t* src,int sp,uint32_t key){
    blit_core(dx,dy,w,h,src,sp,1,key);
}
