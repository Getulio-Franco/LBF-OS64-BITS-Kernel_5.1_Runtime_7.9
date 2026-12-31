/* ============================================================================
   LBF GFX v1.0 — camada 1 da engine LBF-OS
   
   Superficie de desenho com clip, spans rapidos, dither ordenado (Bayer 4x4),
   blend e composicao aditiva. Liga-se ao framebuffer LOCAL da aplicacao
   (graphics_get_buffer), o mesmo buffer que o OS_IPC_FlipBuffers envia.
   
   NAO toca no kernel, no IPC, nem no VESA. Zero syscalls novas.
   
   ORDEM DE USO
     graphics_init_app(w,h);          <- SDK, como sempre
     gfx_bind_arena(GX,GY,GW,GH);     <- uma vez, depois do init
     ... gfx_rect / gfx_vgrad / gfx_glow ...
     OS_IPC_FlipBuffers(slot,w,h);    <- no fim do frame, como sempre
   
   O clip e intersectado com o buffer: nada sai da arena, nada escreve
   fora da janela. Todas as funcoes aceitam coordenadas negativas.
   
   COMPILACAO
     gcc ... -Isystem -I. -c sdk/engine/lbf_gfx.c -o sdk/engine/lbf_gfx.o
   Os includes sao "bare" (graphics.h, string.h) como nos ficheiros do
   proprio sistema — resolvidos por -Isystem.
============================================================================ */
#ifndef LBF_GFX_H
#define LBF_GFX_H

#include <stdint.h>

typedef struct {
    uint8_t* base;      /* framebuffer local da app */
    int      pitch;     /* bytes por linha */
    int      bpp;       /* 4 (32bpp) ou 3 (24bpp) */
    int      w, h;      /* dimensoes do buffer */
    int      cx0, cy0, cx1, cy1;   /* clip: [cx0,cx1) x [cy0,cy1) */
} GfxSurf;

/* ---- ligacao ---- */
void      gfx_bind(void);                              /* buffer inteiro */
void      gfx_bind_arena(int gx,int gy,int gw,int gh);  /* clip na arena */
void      gfx_clip(int x0,int y0,int x1,int y1);
void      gfx_clip_reset(void);
GfxSurf*  gfx_surf(void);      /* acesso directo, para o lbf_render */
int       gfx_ok(void);

/* ---- cor (mesma semantica do Shade/Mistura dos jogos) ---- */
uint32_t  gfx_mix(uint32_t a,uint32_t b,int pct);   /* pct 0..100 */
uint32_t  gfx_shade(uint32_t c,int d);             /* d -255..255 */

/* ---- primitivas solidas ---- */
void      gfx_pixel(int x,int y,uint32_t c);
uint32_t  gfx_get_pixel(int x,int y);
void      gfx_span(int x,int y,int w,uint32_t c);
void      gfx_rect(int x,int y,int w,int h,uint32_t c);
void      gfx_frame(int x,int y,int w,int h,uint32_t c);   /* moldura 1px */
void      gfx_clear(uint32_t c);                          /* enche o clip */
void      gfx_line(int x0,int y0,int x1,int y1,uint32_t c);
void      gfx_disc(int cx,int cy,int r,uint32_t c);

/* ---- gradientes verticais COM dither (sem faixas) ---- */
void      gfx_vgrad (int x,int y,int w,int h,uint32_t topo,uint32_t base);
void      gfx_vgrad3(int x,int y,int w,int h,
                     uint32_t topo,uint32_t meio,uint32_t base);

/* ---- composicao ---- */
void      gfx_blend_rect(int x,int y,int w,int h,uint32_t c,int pct);
void      gfx_add_rect  (int x,int y,int w,int h,uint32_t c,int forca);
void      gfx_glow(int cx,int cy,int r,uint32_t c,int forca);  /* halo radial */

/* ---- blit de bitmaps 32bpp (src_pitch em PIXELS) ---- */
void      gfx_blit(int dx,int dy,int w,int h,
                   const uint32_t* src,int src_pitch);
void      gfx_blit_key(int dx,int dy,int w,int h,
                       const uint32_t* src,int src_pitch,uint32_t key);

#endif /* LBF_GFX_H */
