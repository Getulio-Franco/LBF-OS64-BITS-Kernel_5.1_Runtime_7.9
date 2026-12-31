/* ============================================================================
   LBF RENDER v1.1 — camada 2 da engine LBF-OS
   
   Tilemap com luz interpolada, oclusao de ambiente, cavernas, agua,
   montanhas com paralaxe e neblina.
   
   IDEIA CENTRAL: separar MATERIAL de ILUMINACAO.
     1. rnd_begin(px,py)      define a origem do bloco no ecra
     2. o jogo pinta a arte   via rnd_rect (coords de ecra, convertidas)
     3. rnd_ao(c,r)           escurece os cantos com vizinhos solidos
     4. rnd_blit(c,r)         aplica a luz POR PIXEL e escreve no framebuffer
   
   A arte e pintada com luz cheia (o jogo passa luz=15 ao Draw_Bloco).
   O escurecimento deixa de ser um valor por bloco e passa a ser um campo
   continuo: a luz esvanece entre centros de blocos, nao aos saltos.
   
   Depende de lbf_gfx (superficie + clip). Sem malloc: tudo estatico.
============================================================================ */
#ifndef LBF_RENDER_H
#define LBF_RENDER_H

#include <stdint.h>

#define RND_TILE_MAX 32     /* TILE do Craft e 24; suporta ate 32 */

/* ---- ligacao ao mundo ---- */
void rnd_init(int tile);
void rnd_luz(const uint8_t* grid, int cols, int rows);      /* 0..15 */
void rnd_tipos(const uint8_t* tipos, const uint8_t* solido, int n_tipos);
void rnd_altura(const int16_t* alt);                        /* superficie por coluna */
void rnd_cfg(int bilinear, int ao_forca, int piso, uint32_t escuro);
int  rnd_pronto(void);

/* ---- pintura da arte (coords de ECRA, como o Draw_Bloco ja usa) ---- */
void rnd_begin(int px, int py);
void rnd_rect(int x, int y, int w, int h, uint32_t cor);     /* = graphics_fill_rect */
void rnd_fill(uint32_t cor);

/* ---- iluminacao ---- */
void rnd_ao(int c, int r);                 /* bake da oclusao nos cantos */
void rnd_blit(int c, int r);               /* luz interpolada + escreve */
void rnd_blit_ex(int c, int r, int piso);  /* piso override (cavernas) */

/* ---- fundo de caverna: ar abaixo da superficie, tambem com luz suave ---- */
void rnd_cave(int px, int py, int c, int r, uint32_t base, uint32_t realce);

/* ---- montanhas ao fundo: silhueta por coluna, paralaxe, neblina ----
   Chamar DEPOIS do ceu e ANTES do terreno. A base fica na linha do
   horizonte — nunca invade o subsolo. */
void rnd_montanhas(int gx,int gy,int gw,int gh,
                   int cam_x, int horizonte_y,
                   uint32_t cor_base, uint32_t cor_ceu,
                   int camadas, int neve, uint32_t semente);

/* ---- agua com profundidade: gradiente, onda, brilho ----
   Substitui o case 7 do Draw_Bloco. Usa coords de ECRA. */
void rnd_agua(int px,int py,int c,int r,
              int nivel8, int superficie, int tick,
              uint32_t cor_base, uint32_t cor_ceu, uint32_t cor_brilho);
              
/* ---- configuracao das montanhas (chamar antes de rnd_montanhas) ----
   amp_pct      altura maxima dos picos, em % de gh   (default 15)
   gate_limiar  limiar do portao de recortes; mais baixo = macicos
                mais largos e continuos                (default 30000) */
void rnd_mt_cfg(int amp_pct, int gate_limiar);

#endif /* LBF_RENDER_H */
