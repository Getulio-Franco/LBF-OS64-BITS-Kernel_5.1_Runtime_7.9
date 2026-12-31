/* ============================================================================
   LBF SCENE v1.0 — camada 3 da engine LBF-OS
   
   Duas coisas que todos os jogos reimplementam:
   
   [A] CAMARA — alvo no centro do jogador, lerp, clamp aos limites do mundo,
       arredondamento para pixels inteiros e shake com decaimento.
       E o Atualizar_Camara() do Craft, generalizado.
   
   [B] PILHA DE CENAS — jogo, pausa, crafting, morte, menu. Cada cena tem
       entrar/sair/fundo/update/draw. Substitui os booleanos espalhados.
       
       fundo()  corre SEMPRE, mesmo com cenas por cima (audio, clima, relogio)
       update() corre SO no topo (gameplay)
       draw()   corre da base visivel ate ao topo
   
   Isto mapeia exactamente o que o Craft ja faz: o que esta antes do
   "if(pausado||g_craft_aberto) return;" e fundo(); o que esta depois e update().
   
   RNG do shake e privado: nao toca no rng_state do jogo, para nao alterar
   a sequencia da geracao de mundo.
============================================================================ */
#ifndef LBF_SCENE_H
#define LBF_SCENE_H

#include <stdint.h>

/* ---------------------------------------------------------------------------
   [A] CAMARA
--------------------------------------------------------------------------- */
typedef struct {
    float x, y;        /* posicao actual, em pixels do mundo */
    float tx, ty;      /* alvo (canto superior esquerdo da vista) */
    int   ix, iy;      /* arredondado, para desenho */
    int   sx, sy;      /* offset do shake deste frame */
    int   shake;       /* frames restantes */
    int   vw, vh;      /* viewport (arena) */
    int   ww, wh;      /* mundo em pixels */
    float smooth;      /* 0..1 — 0.20 andar, 0.28 voar, como no Craft */
} ScnCam;

void scn_cam_init(ScnCam* c, int vw,int vh,int ww,int wh,float smooth);
void scn_cam_alvo(ScnCam* c, float centro_x, float centro_y);
void scn_cam_snap(ScnCam* c, float centro_x, float centro_y);
void scn_cam_tick(ScnCam* c);
void scn_cam_shake(ScnCam* c, int frames);
void scn_cam_smooth(ScnCam* c, float k);
int  scn_cam_x(const ScnCam* c);      /* ix + sx */
int  scn_cam_y(const ScnCam* c);
int  scn_cam_sx(const ScnCam* c);
int  scn_cam_sy(const ScnCam* c);

/* ---------------------------------------------------------------------------
   [B] CENAS
--------------------------------------------------------------------------- */
#define SCN_MAX 8

/* a cena cobre o que esta por baixo: as de baixo nao se desenham */
#define SCN_COBRE_BAIXO 0x01u

typedef struct Scena Scena;
struct Scena {
    const char* nome;
    void (*entrar)(Scena*);
    void (*sair)(Scena*);
    void (*fundo)(Scena*);    /* corre sempre: audio, atmosfera, relogio */
    void (*update)(Scena*);   /* corre so no topo */
    void (*draw)(Scena*);
    void*    dados;
    unsigned flags;
};

typedef struct {
    Scena* pilha[SCN_MAX];
    int    topo;              /* -1 = vazio */
    int    vx, vy, vw, vh;    /* area do veu de transicao (a arena) */
    int    estado;            /* 0 parado, 1 a escurecer, 2 a clarear */
    int    fade, fade_max;
    Scena* pendente;
    int    pend_op;           /* 1 push, 2 pop, 3 trocar */
} ScnMgr;

void   scn_init(ScnMgr* m, int vx,int vy,int vw,int vh);
void   scn_push(ScnMgr* m, Scena* s, int fade_frames);
void   scn_pop(ScnMgr* m, int fade_frames);
void   scn_trocar(ScnMgr* m, Scena* s, int fade_frames);
void   scn_limpar(ScnMgr* m);
void   scn_tick(ScnMgr* m);
void   scn_draw(ScnMgr* m);
Scena* scn_topo(const ScnMgr* m);
int    scn_no_topo(const ScnMgr* m, const Scena* s);
int    scn_profundidade(const ScnMgr* m);
int    scn_em_transicao(const ScnMgr* m);

/* ---------------------------------------------------------------------------
   [C] UTILITARIOS DE OVERLAY — os mesmos caixotes em todos os jogos
--------------------------------------------------------------------------- */
void scn_veu(int x,int y,int w,int h,uint32_t cor,int pct);
void scn_caixa(int cx,int cy,int w,int h,uint32_t fundo,uint32_t borda);
void scn_texto_c(int cx,int y,const char* s,uint32_t cor,int escala);

#endif /* LBF_SCENE_H */
