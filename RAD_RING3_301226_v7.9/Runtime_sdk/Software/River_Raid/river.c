/* ============================================================================
   LBF-OS RIVER RAID v2.0
   
   Shooter vertical sobre um rio procedural. Oito fases com atmosferas
   proprias. Audio HDA com musica tensa em oito transposicoes.
   
   ---------------------------------------------------------------------------
   [v2] O QUE MUDOU
   
   1. INIMIGOS RECICLADOS — os que passam para tras do ecra sao
      desactivados e novos sao gerados a frente conforme o scroll.
      Havia um limite de 40 slots gastos na geracao inicial: depois
      da primeira ponte ja nao aparecia ninguem. Agora ha adversarios
      do principio ao fim de todas as fases.
   
   2. VELOCIDADE — cruzeiro de 2.20 para 3.10 px/frame.
   
   3. MAIS ACCAO — mais inimigos em simultaneo, cooldown de tiro
      reduzido, alcance de disparo maior.
   
   4. TIRO TELEGUIADO — bonus novo. Persegue o inimigo mais proximo.
      Tecla G dispara um manualmente se tiveres municao.
   
   5. RIO MAIS OBSTACULIZADO — rochas flutuantes, ilhas maiores e
      mais frequentes, rio mais estreito nas fases 7 e 8.
   
   6. ESPACO REINICIA — no fim do jogo ou depois de campeao, ESPACO
      comeca uma partida nova.
   
   ---------------------------------------------------------------------------
   AS REGRAS
   
   COMBUSTIVEL — desce enquanto voas. Ao chegar a 50% PARA e fica
                 a piscar. Nao morres por falta de combustivel.
   VIDA        — barra de 100. Cada colisao tira um pedaco. Os bonus
                 repoe. So morres quando acaba toda.
   TENTATIVAS  — 3. Ao morrer voltas ao inicio da fase.
   POSTOS      — passa por cima para abastecer; disparar destroi.
   PONTES      — bloqueiam o rio. Destruir todas acaba a fase.
   
   ---------------------------------------------------------------------------
   CONTROLOS
     A/D ou setas      desviar
     W / seta cima     acelerar (gasta mais)
     S / seta baixo    abrandar (poupa)
     ESPACO ou F       disparar
     G                 tiro teleguiado (se tiver municao)
     SHIFT             turbo lateral
     P pausa   M som   R reiniciar   ESC sair
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

#include "RR_CONFIG.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

/* prototipos das entidades definidas mais abaixo */
static void Parar_Celebracao(void);
static void Iniciar_Celebracao(void);
static void Update_Celebracao(void);
static void Explodir_FogoArt(float cx,float cy);

#define APP_TITLE   CFG_NOME_JOGO " " CFG_VERSAO
#define M_PI_F      3.14159265358979f

#define NUM_FASES   RR_NUM_FASES
#define MAX_INIM    RR_MAX_INIM
#define MAX_TIROS   RR_MAX_TIROS
#define MAX_TIROS_E RR_MAX_TIROS_E
#define MAX_BONUS   RR_MAX_BONUS
#define MAX_POSTOS  RR_MAX_POSTOS
#define MAX_PONTES  RR_MAX_PONTES
#define MAX_PARTS   RR_MAX_PARTS
#define MAX_ROCHAS  RR_MAX_ROCHAS

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [1] PALETA DO AVIAO
============================================================================ */

typedef struct {
    const char* nome;
    uint32_t corpo;
    uint32_t asa;
    uint32_t detalhe;
} CorAviao;

static const CorAviao PALETA[CFG_CORES_MAX] = {
  { "AZUL CLASSICO",  0x3080D8, 0xE8E8F0, 0xFFD040 },
  { "VERMELHO",       0xD83030, 0xF0F0F8, 0xFFE060 },
  { "VERDE MILITAR",  0x4C8C40, 0xC8D0B8, 0xE0C040 },
  { "CINZA NAVAL",    0x808898, 0xD0D8E0, 0xFF8030 },
  { "AMARELO",        0xE8C030, 0x404858, 0xFF6020 },
  { "BRANCO GELO",    0xE8F0F8, 0x6090C0, 0x40D0FF },
  { "PRETO FURTIVO",  0x303840, 0x586068, 0xFF4040 },
  { "LARANJA",        0xE87828, 0xF0E8D8, 0x40C0E0 },
  { "ROXO",           0x8048C0, 0xE0D8F0, 0xFFD040 },
  { "CIANO",          0x28C0C8, 0xF0F8F8, 0xFF6080 }
};

static int cfg_cor       = CFG_DEF_COR;
static int cfg_dif       = CFG_DEF_DIFICULDADE;
static int cfg_tent_ini  = CFG_DEF_TENTATIVAS;
static int cfg_fase_ini  = CFG_DEF_FASE_INI;
static int cfg_atmosfera = CFG_DEF_ATMOSFERA;
static int cfg_particulas= CFG_DEF_PARTICULAS;
static int cfg_final_rico= CFG_DEF_FINAL_RICO;

static uint32_t Av_Corpo(void){ return PALETA[cfg_cor].corpo; }
static uint32_t Av_Asa(void){ return PALETA[cfg_cor].asa; }
static uint32_t Av_Detalhe(void){ return PALETA[cfg_cor].detalhe; }

static float Dif_Inim(void){
    switch(cfg_dif){
        case 1:  return CFG_DIF1_INIM/100.0f;
        case 3:  return CFG_DIF3_INIM/100.0f;
        default: return CFG_DIF2_INIM/100.0f;
    }
}
static float Dif_Dano(void){
    switch(cfg_dif){
        case 1:  return CFG_DIF1_DANO/100.0f;
        case 3:  return CFG_DIF3_DANO/100.0f;
        default: return CFG_DIF2_DANO/100.0f;
    }
}
static float Dif_Comb(void){
    switch(cfg_dif){
        case 1:  return CFG_DIF1_COMB/100.0f;
        case 3:  return CFG_DIF3_COMB/100.0f;
        default: return CFG_DIF2_COMB/100.0f;
    }
}
static float Dif_TiroCool(void){
    switch(cfg_dif){
        case 1:  return CFG_DIF1_TIRO_COOL/100.0f;
        case 3:  return CFG_DIF3_TIRO_COOL/100.0f;
        default: return CFG_DIF2_TIRO_COOL/100.0f;
    }
}
static const char* Dif_Nome(void){
    switch(cfg_dif){
        case 1:  return "FACIL";
        case 3:  return "DIFICIL";
        default: return "NORMAL";
    }
}

/* ============================================================================
   [2] TEMAS DAS OITO FASES
   
   [v2] As fases 7 e 8 ficaram mais estreitas e sinuosas, com muitas
        mais ilhas. O campo 'rochas' controla os obstaculos flutuantes.
============================================================================ */

enum {
    CEU_DIA=0, CEU_SOL, CEU_NOITE, CEU_NEVE,
    CEU_ALPINO, CEU_POEIRA, CEU_TROPICAL, CEU_CHUVA
};

typedef struct {
    const char* nome;
    uint32_t ceu_topo, ceu_base;
    uint32_t nuvem, nuvem_sombra;
    uint32_t agua_base, agua_clara, agua_escura, agua_reflexo;
    uint32_t terra_base, terra_clara, terra_escura;
    uint32_t veg_cor, veg_escuro;
    int      veg_tipo;
    int      larg_min, larg_max;
    int      sinuosidade;
    int      ilhas;
    int      rochas;        /* [v2] obstaculos flutuantes 0..100 */
    int      dens_inim;
    int      dens_posto;
    int      ceu_tipo;
    int      cume_nevado;
} TemaFase;

static const TemaFase g_temas[NUM_FASES] = {
  { "RIO VERDE",
    0x2868D0,0x78B8F8, 0xFCFCFF,0xC4D4E8,
    0x1C5C9C,0x3C8CD0,0x103C6C,0x88C8F0,
    0x3C8840,0x5CA858,0x246028, 0x2C7838,0x184C20, 0,
    12,18, 30, 20, 10, 46, 55, CEU_DIA, 0 },

  { "DESERTO QUENTE",
    0x5838A0,0xE8A060, 0xFFE8C0,0xD89870,
    0x2C6878,0x4C98A8,0x1C4858,0xA0D8E0,
    0xC09050,0xE0B878,0x886030, 0x30A048,0x186028, 1,
    10,16, 45, 30, 18, 50, 45, CEU_SOL, 0 },

  { "RIO NOTURNO",
    0x060810,0x182848, 0x303848,0x1C2430,
    0x0C2038,0x1C4060,0x081428,0x4878A0,
    0x2C3830,0x445040,0x182018, 0x1C3828,0x102418, 0,
    10,16, 52, 34, 22, 52, 42, CEU_NOITE, 0 },

  { "RIOS DE GELO",
    0x506888,0xA8C0D8, 0xD8E0EC,0xB0BCD0,
    0x3868A0,0x68A0D8,0x24487C,0xC0E8FF,
    0xD8E4F0,0xF4FAFF,0xA8B8C8, 0x28604C,0x143C30, 2,
    9,15, 46, 42, 34, 54, 62, CEU_NEVE, 1 },

  { "MONTANHA ALTA",
    0x1C4878,0x68A8D8, 0xF4F8FF,0xBCCCE0,
    0x205080,0x4080B8,0x143860,0x90C8E8,
    0x706858,0x908878,0x4C4438, 0x2C6840,0x184024, 2,
    8,14, 62, 40, 30, 56, 48, CEU_ALPINO, 1 },

  { "CANYON SECO",
    0x704028,0xD08850, 0xE8B878,0xC08850,
    0x2C5860,0x4C8890,0x1C3C48,0x98C8D0,
    0xA85838,0xC87850,0x703820, 0x6C7838,0x404C20, 4,
    8,13, 72, 48, 38, 58, 42, CEU_POEIRA, 0 },

  { "COSTA TROPICAL",
    0x1858A8,0x50C8E8, 0xFFFFFF,0xC0DCEC,
    0x1878A8,0x38B0D8,0x105880,0xA8E8F8,
    0xD0B878,0xF0DCA8,0x988048, 0x28904C,0x146030, 3,
    7,12, 78, 66, 58, 60, 58, CEU_TROPICAL, 0 },

  { "TEMPESTADE FINAL",
    0x181028,0x40305C, 0x38304C,0x201830,
    0x14283C,0x2C4C68,0x0C1828,0x5878A0,
    0x484048,0x686068,0x2C242C, 0x283840,0x141C24, 4,
    6,11, 92, 78, 72, 64, 38, CEU_CHUVA, 0 }
};

/* ============================================================================
   [3] TIPOS DE ENTIDADES
============================================================================ */

enum { C_AGUA=0, C_TERRA=1, C_ILHA=2 };

static uint8_t g_mapa[RIO_ROWS][RIO_COLS];

/* ---- inimigos ---- */
enum {
    I_NAVIO=0, I_HELI, I_AVIAO, I_JIPE, I_TORRE,
    N_INIM_TIPOS
};

typedef struct {
    const char* nome;
    int   w,h;
    int   pts;
    int   move;      /* 0 parado 1 horizontal 2 desce 3 zigzag */
    int   atira;
    int   aqua;
    int   terra;
    float vel;
    int   rajada;    /* [v2] quantos tiros por rajada */
} TipoInim;

static const TipoInim g_inim_t[N_INIM_TIPOS] = {
  /* nome          w  h  pts mov ati aqu ter vel  raj */
  { "NAVIO",      40,18,  30, 1, 1, 1, 0, 0.8f, 1 },
  { "HELICOPTERO",32,16,  60, 1, 1, 0, 0, 1.5f, 1 },
  { "AVIAO",      30,14, 100, 2, 1, 0, 0, 2.8f, 1 },
  { "JIPE",       24,16,  40, 1, 1, 0, 1, 1.2f, 1 },
  { "TORRE",      22,22,  80, 0, 1, 0, 1, 0.0f, 1 }
};

typedef struct {
    float x,y,vx,vy;
    int   tipo;
    bool  ativo;
    int   dir, anim, timer, tiro_cool;
    int   vida;
    int   rajada_resta;
    int   rajada_cool;
} Inimigo;

/* ---- postos ---- */
typedef struct {
    float x,y;
    int   w,h;
    bool  ativo;
    int   anim;
} Posto;

/* ---- pontes ---- */
typedef struct {
    float y;
    int   c0,c1;
    bool  ativa;
    int   vida;
    int   anim;
} Ponte;

/* ---- [v2] rochas: obstaculos flutuantes no meio do rio ---- */
typedef struct {
    float x,y;
    int   w,h;
    bool  ativa;
    int   vida;
    int   anim;
    int   tipo;      /* 0 rocha 1 tronco 2 gelo */
} Rocha;

/* ---- bonus ---- */
enum { B_VIDA=0, B_COMB, B_ESCUDO, B_TIRO_DUPLO, B_TELEG, B_PONTOS, N_BONUS };

typedef struct {
    float x,y;
    int   tipo;
    bool  ativo;
    int   anim;
} Bonus;

static const char* g_bonus_nome[N_BONUS] = {
    "VIDA","COMBUSTIVEL","ESCUDO","TIRO DUPLO","TELEGUIADO","PONTOS"
};
static const uint32_t g_bonus_cor[N_BONUS] = {
    0xE04050, 0x40C0E0, 0xC0C0F0, 0xFFC040, 0x40FF90, 0xE060FF
};

/* ---- tiros ---- */
typedef struct {
    float x,y,vx,vy;
    int   vida;
    bool  duplo;
    bool  teleg;      /* [v2] persegue inimigos */
    int   alvo;       /* indice do inimigo perseguido, -1 nenhum */
} Tiro;

typedef struct { float x,y,vx,vy; int vida; } TiroE;

/* ---- efeitos ---- */
typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
typedef struct { float x,y,w,vel; int tipo; } Nuvem;
typedef struct { float x,y; int fase,brilho; } Estrela;
typedef struct { float x,y,vx,vy; int tam,cam; } Floco;
typedef struct { float x,y,vx,vy; int comp; } Pingo;
typedef struct { float x,y,vx,fase; int tam,n; } Bando;
typedef struct { float x,y,dx,dy; int vida,maxvida; uint32_t cor; } FogoArt;
typedef struct { float x,y,vx,vy; int fase,tam; uint32_t cor; } Confete;
typedef struct { float y; int c0,larg,fase; } Onda;

/* ============================================================================
   [4] ESTADO
============================================================================ */

static Inimigo g_inim[MAX_INIM];
static Posto   g_posto[MAX_POSTOS];
static Ponte   g_ponte[MAX_PONTES];
static Rocha   g_rocha[MAX_ROCHAS];
static Bonus   g_bonus[MAX_BONUS];
static Tiro    g_tiro[MAX_TIROS];
static TiroE   g_tiroe[MAX_TIROS_E];
static Particula g_parts[MAX_PARTS];
static Nuvem   g_nuv[RR_MAX_NUVENS];
static Estrela g_est[RR_MAX_ESTRELAS];
static Floco   g_flo[RR_MAX_FLOCOS];
static Pingo   g_pin[RR_MAX_PINGOS];
static Bando   g_ave[RR_MAX_AVES];
static FogoArt g_fart[RR_MAX_FOGO_ART];
static Confete g_conf[RR_MAX_CONFETE];
static Onda    g_onda[RR_MAX_ONDAS];

static int g_n_nuv=0,g_n_est=0,g_n_flo=0,g_n_pin=0,g_n_ave=0;
static int g_relampago=0,g_relampago_cool=0;

/* ---- o aviao ---- */
typedef struct {
    float x;
    float vx;
    int   w,h;
    int   face;
    int   anim;
    int   invenc;
    int   tiro_cool;
    int   escudo;
    int   duplo;
    int   tiro_nivel;      /* [v3] 1 normal, 2 duplo, 3 triplo */
    int   teleg_municao;   /* [v2] tiros teleguiados disponiveis */
    int   teleg_cool;
    bool  vivo;
} Aviao;

static Aviao g_p;

/* ---- scroll e progresso ---- */
static float scroll_y;
static int   scroll_iy;
static float vel_scroll;
static int   fase_atual;
static int   pontes_destruidas;

/* [v2] geracao continua: ultima linha ja povoada e contador */
static int   spawn_linha;      /* proxima linha a povoar */
static int   spawn_cont;

/* ---- recursos ---- */
static int   comb;
static int   comb_cont;
static bool  comb_baixo;
static int   vida;
static int   tentativas;
static int   score,hiscore;

/* ---- estados ---- */
static bool  pausado=false,mudo=false;
static bool  fase_limpa=false,jogo_vencido=false,game_over=false;
static int   fim_timer=0,morte_timer=0;
static int   countdown=0,count_num=0,count_vai_timer=0;
static int   tick=0,msg_timer=0,shake=0,flash=0;
static char  msg[80];

/* ---- celebracao ---- */
static bool  celebrando=false;
static int   celeb_timer=0,prox_fogo=0;

/* ---- input ---- */
static bool  k_esq,k_dir,k_cima,k_baixo,k_tiro,k_corre;

static uint32_t rng_state=0x52495645u;

/* prototipos antecipados */
static void Tocar(int id,int prio);
static void Msg(const char* m);
static uint32_t Shade(uint32_t c,int d);
static uint32_t Mistura(uint32_t a,uint32_t b,int pct);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void ArenaRect(int x,int y,int w,int h,uint32_t cor);
static void Spawn_Parts(float cx,float cy,uint32_t cor,int n);
static void Montar_Fase(int f);
static void Iniciar_Fase(int f);
static void Novo_Jogo(void);
static void Tratar_Fechamento(void);
static void Render_Cenario(void);
static void Render_Painel(void);
static void Audio_Stop(void);
static void Gerar_Musica(int f);
static void Salvar_Hiscore(void);
static void Atirar_Teleguiado(void);
static void Limites_Rio(int r,int* c0,int* c1);
static float Linha_Fundo(void);
static int  Mundo_Para_Ecran(float wy);

/* ============================================================================
   [5] HELPERS
============================================================================ */

static void s_copy(char* o,size_t n,const char* i){
    if(!o||n==0) return;
    if(!i) i="";
    strncpy(o,i,n-1); o[n-1]='\0';
}
static void s_cat(char* o,size_t n,const char* i){
    if(!o||n==0||!i) return;
    size_t u=strlen(o);
    if(u>=n-1) return;
    strncat(o,i,n-u-1); o[n-1]='\0';
}
static void num_cat(char* o,size_t n,int v){
    char b[16]; itoa((uint64_t)(uint32_t)v,b,10); s_cat(o,n,b);
}
static void Msg(const char* m){ s_copy(msg,sizeof(msg),m); msg_timer=110; }

static float frand(void){
    rng_state=rng_state*1103515245u+12345u;
    return (float)((rng_state>>16)&0x7FFF)/32767.0f;
}
static int rand_int(int n){ return n<=0?0:(int)(frand()*(float)n)%n; }

static float msin(float x){
    while(x> M_PI_F) x-=2.0f*M_PI_F;
    while(x<-M_PI_F) x+=2.0f*M_PI_F;
    float x2=x*x,x3=x*x2,x5=x3*x2,x7=x5*x2;
    return x-x3/6.0f+x5/120.0f-x7/5040.0f;
}
static float mcos(float x){ return msin(x+M_PI_F*0.5f); }
static float fabsf_(float a){ return a<0?-a:a; }

static uint32_t Shade(uint32_t c,int d){
    int r=(int)((c>>16)&0xFF)+d,g=(int)((c>>8)&0xFF)+d,b=(int)(c&0xFF)+d;
    if(r<0)r=0; if(r>255)r=255;
    if(g<0)g=0; if(g>255)g=255;
    if(b<0)b=0; if(b>255)b=255;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}
static uint32_t Mistura(uint32_t a,uint32_t b,int pct){
    if(pct<0)pct=0; if(pct>100)pct=100;
    int ar=(a>>16)&0xFF,ag=(a>>8)&0xFF,ab=a&0xFF;
    int br=(b>>16)&0xFF,bg=(b>>8)&0xFF,bb=b&0xFF;
    int r=ar+(br-ar)*pct/100,g=ag+(bg-ag)*pct/100,l=ab+(bb-ab)*pct/100;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)l;
}
static void Borda(int x,int y,int w,int h,uint32_t cor){
    if(w<=0||h<=0) return;
    graphics_fill_rect(x,y,w,1,cor);
    graphics_fill_rect(x,y+h-1,w,1,cor);
    graphics_fill_rect(x,y,1,h,cor);
    graphics_fill_rect(x+w-1,y,1,h,cor);
}
static void ArenaRect(int x,int y,int w,int h,uint32_t cor){
    if(w<1)w=1; if(h<1)h=1;
    if(x<GX){ w-=(GX-x); x=GX; }
    if(y<GY){ h-=(GY-y); y=GY; }
    if(x+w>GX+GW) w=(GX+GW)-x;
    if(y+h>GY+GH) h=(GY+GH)-y;
    if(w>0&&h>0) graphics_fill_rect(x,y,w,h,cor);
}

static uint32_t hash2(uint32_t x,uint32_t y,uint32_t s){
    uint32_t h=x*374761393u+y*668265263u+s*2246822519u;
    h=(h^(h>>13))*1274126177u;
    return h^(h>>16);
}
static float ruido1(int x,int per,uint32_t s){
    int i0=x/per,frac=x-i0*per;
    float t=(float)frac/(float)per;
    t=t*t*(3.0f-2.0f*t);
    float a=(float)(hash2((uint32_t)i0,0,s)&0xFFFF)/65535.0f;
    float b=(float)(hash2((uint32_t)(i0+1),0,s)&0xFFFF)/65535.0f;
    return a+(b-a)*t;
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    if(!cfg_particulas) return;
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*3.6f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.2f;
            g_parts[i].vida=12+rand_int(18);
            g_parts[i].cor=cor;
            break;
        }
}

/* ============================================================================
   [6] AUDIO — HDA NAO-BLOCANTE
============================================================================ */

#define MIX_FRAMES      CFG_MIX_FRAMES
#define MIX_MAX_BLOCOS  CFG_MIX_MAX_BLOCOS
#define SFX_MAX         CFG_SFX_MAX
#define EV_SLOTS        CFG_EV_SLOTS
#define MUS_FRAMES      CFG_MUS_FRAMES
#define HDA_CHUNK       CFG_HDA_CHUNK

static uint64_t aud_t0=0,aud_ms_feitos=0;
static int aud_iniciado=0;

enum {
    S_TIRO=0,S_EXPLOSAO,S_EXPLO_GRANDE,S_BONUS,S_ABASTECE,
    S_DANO,S_MORTE,S_FASE,S_GAMEOVER,S_PONTE,S_BIP,S_INICIO,
    S_COMBO,S_CAMPEAO,S_FOGO_ART,S_AVISO,
    S_TELEG,S_ROCHA,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));
static int16_t g_musica[MUS_FRAMES*2] __attribute__((aligned(4096)));

static uint32_t mus_pos=0;
static bool mus_pronta=false;
static int  mus_fase=-1;

typedef struct { int id; uint32_t pos; int prio; float vol; } EvSlot;
static EvSlot ev[EV_SLOTS];
static int ev_cool=0;
static int hda_sid=-1;
static bool hda_activo=false;

static void hda_enviar_nb(const int16_t* buf,uint32_t bytes){
    if(hda_sid<0){
        int s=sys_audio_open();
        if(s<0){ hda_activo=false; return; }
        hda_sid=s; hda_activo=true;
    }
    uint32_t off=0;
    while(off<bytes){
        uint32_t resto=bytes-off;
        uint32_t chunk=(resto<HDA_CHUNK)?resto:HDA_CHUNK;
        chunk &= ~3u;
        if(chunk==0) break;
        int w=sys_audio_write(hda_sid,(uint8_t*)buf+off,chunk);
        if(w<=0) break;
        off+=(uint32_t)w;
        if(w<(int)chunk) break;
    }
}
static void hda_abrir(void){
    if(hda_sid>=0) return;
    int s=sys_audio_open();
    if(s>=0){ hda_sid=s; hda_activo=true; }
    else { hda_sid=-1; hda_activo=false; }
}
static void hda_fechar(void){
    if(hda_sid>=0){ sys_audio_close(hda_sid); hda_sid=-1; }
    hda_activo=false;
}
static bool hda_em_uso(void){ return (hda_sid>=0); }

static void Gerar_SFX(void){
    const float sr=48000.0f;
    for(int s=0;s<N_SFX;s++){
        int n;
        switch(s){
            case S_TIRO:      n=5000;  break;
            case S_TELEG:     n=8000;  break;
            case S_ROCHA:     n=7000;  break;
            case S_BIP:       n=6000;  break;
            case S_AVISO:     n=7000;  break;
            case S_BONUS: case S_COMBO:
            case S_ABASTECE:  n=9000;  break;
            case S_EXPLOSAO:  n=11000; break;
            case S_DANO:      n=8000;  break;
            case S_PONTE: case S_EXPLO_GRANDE:
            case S_FOGO_ART:  n=14000; break;
            default:          n=15000; break;
        }
        if(n>SFX_MAX) n=SFX_MAX;
        sfx_frames[s]=(uint32_t)n;

        float acc=0.0f, lp=0.0f;
        for(int i=0;i<n;i++){
            float t=(float)i/(float)n;
            float env=1.0f-t;
            float freq,val;
            switch(s){
                case S_TIRO:
                    freq=1600.0f-1100.0f*t;
                    val=(msin(acc)*0.45f+(frand()-0.5f)*0.55f)
                        *11000.0f*env*env;
                    break;
                case S_TELEG:
                    /* missil: assobio ascendente com vibrato */
                    freq=700.0f+900.0f*t+90.0f*msin(t*60.0f);
                    val=(msin(acc)*0.55f+(frand()-0.5f)*0.45f)
                        *12000.0f*(1.0f-t*0.4f);
                    break;
                case S_ROCHA:
                    freq=260.0f-180.0f*t;
                    lp=lp*0.55f+(frand()-0.5f)*0.45f;
                    val=(msin(acc)*0.35f+lp*0.65f)*13000.0f*env*env;
                    break;
                case S_EXPLOSAO:
                    freq=340.0f-280.0f*t;
                    lp=lp*0.62f+(frand()-0.5f)*0.38f;
                    val=(msin(acc)*0.30f+lp*0.70f)*15000.0f*env*env;
                    break;
                case S_EXPLO_GRANDE:
                    freq=180.0f-140.0f*t;
                    lp=lp*0.78f+(frand()-0.5f)*0.22f;
                    val=(msin(acc)*0.35f+lp*0.65f)*17000.0f*env;
                    break;
                case S_PONTE:
                    freq=(t<0.4f)?420.0f-300.0f*t:200.0f-120.0f*t;
                    lp=lp*0.68f+(frand()-0.5f)*0.32f;
                    val=(msin(acc)*0.32f+lp*0.68f)*16000.0f*env;
                    break;
                case S_BONUS:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.26f,1.59f};
                    freq=660.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)
                        *12000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_ABASTECE:
                    freq=280.0f+520.0f*t+60.0f*msin(t*44.0f);
                    val=(msin(acc)*0.7f+msin(acc*1.5f)*0.3f)
                        *10000.0f*(0.4f+0.6f*env);
                    break;
                case S_COMBO:
                    freq=900.0f+520.0f*msin(t*26.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)
                        *12000.0f*env;
                    break;
                case S_DANO:
                    freq=420.0f-300.0f*t;
                    lp=lp*0.5f+(frand()-0.5f)*0.5f;
                    val=(msin(acc)*0.5f+lp*0.5f)*15000.0f*env;
                    break;
                case S_MORTE:
                    freq=700.0f-640.0f*t;
                    if(freq<40.0f) freq=40.0f;
                    lp=lp*0.7f+(frand()-0.5f)*0.3f;
                    val=(msin(acc)*0.5f+lp*0.5f)*17000.0f*env;
                    break;
                case S_FASE:{
                    int d=(int)(t*7.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,1.5f,2.0f,2.5f};
                    freq=440.0f*m[d>6?6:d];
                    float loc=(t*7.0f)-(float)d;
                    val=msin(acc)*15000.0f*(1.0f-loc*0.35f);
                    break;}
                case S_GAMEOVER:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,0.8f,0.63f,0.5f};
                    freq=380.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)
                        *16000.0f*(1.0f-t*0.4f);
                    break;}
                case S_BIP:
                    freq=880.0f;
                    val=msin(acc)*14000.0f*(1.0f-t*0.7f);
                    if(t<0.02f) val*=t/0.02f;
                    break;
                case S_AVISO:
                    freq=((int)(t*4.0f)%2==0)?1040.0f:780.0f;
                    val=msin(acc)*11000.0f*(1.0f-t*0.5f);
                    break;
                case S_INICIO:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.5f,2.0f};
                    freq=523.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=msin(acc)*14000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_CAMPEAO:{
                    int d=(int)(t*7.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f,4.0f};
                    freq=440.0f*m[d>6?6:d];
                    float loc=(t*7.0f)-(float)d;
                    val=(msin(acc)*0.55f+msin(acc*2.0f)*0.30f
                         +msin(acc*3.0f)*0.15f)
                        *15000.0f*(1.0f-loc*0.35f)*(1.0f-t*0.25f);
                    break;}
                case S_FOGO_ART:
                    if(t<0.10f){
                        freq=900.0f;
                        val=(frand()-0.5f)*16000.0f*(1.0f-t/0.10f);
                    } else {
                        freq=1500.0f-1100.0f*t;
                        val=(msin(acc)*0.4f+(frand()-0.5f)*0.6f)
                            *11000.0f*env*env;
                    }
                    break;
                default:
                    freq=440.0f; val=msin(acc)*10000.0f*env; break;
            }
            acc+=(2.0f*M_PI_F*freq)/sr;
            if(acc>2.0f*M_PI_F) acc-=2.0f*M_PI_F;
            sfx[s][i]=(int16_t)val;
        }
    }
    for(int i=0;i<EV_SLOTS;i++){
        ev[i].id=-1; ev[i].pos=0; ev[i].prio=0; ev[i].vol=0.8f;
    }
}

/* ============================================================================
   [7] MUSICA — TEMA TENSO DE VOO
============================================================================ */

#define MUS_BPM         132
#define MUS_PASSOS_COMP 8
#define MUS_COMPASSOS   16
#define MUS_TOTAL       (MUS_PASSOS_COMP*MUS_COMPASSOS)

static const int8_t mus_mel[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    { 12,-1,12,-1, 15,-1,12,-1 },
    { 10,-1,-1,10, -1, 8,-1,-1 },
    {  7,-1, 7,-1, 10,-1, 7,-1 },
    {  5,-1,-1, 5, -1, 3,-1,-1 },
    { 12,-1,12,-1, 15,-1,17,-1 },
    { 19,-1,-1,17, -1,15,-1,-1 },
    { 12,-1,10,-1,  8,-1, 7,-1 },
    {  5,-1,-1,-1, -1,-1, 7,-1 },
    { 19,-1,19,-1, 22,-1,19,-1 },
    { 17,-1,-1,17, -1,15,-1,-1 },
    { 15,-1,15,-1, 19,-1,15,-1 },
    { 12,-1,-1,12, -1,10,-1,-1 },
    { 17,-1,19,-1, 22,-1,24,-1 },
    { 22,-1,-1,19, -1,17,-1,-1 },
    { 15,-1,12,-1, 10,-1, 8,-1 },
    {  7,-1,-1,-1, -1,-1,-1,-1 }
};

static const int8_t mus_baixo[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    {  0, 0,12, 0,  0, 0,12, 0 },
    {  0, 0,12, 0,  0, 0,12, 0 },
    { -5,-5, 7,-5, -5,-5, 7,-5 },
    { -5,-5, 7,-5, -5,-5, 7,-5 },
    { -3,-3, 9,-3, -3,-3, 9,-3 },
    { -3,-3, 9,-3, -3,-3, 9,-3 },
    { -5,-5, 7,-5, -5,-5, 7,-5 },
    { -7,-7, 5,-7, -7,-7, 5,-7 },
    {  0, 0,12, 0,  0, 0,12, 0 },
    {  0, 0,12, 0,  0, 0,12, 0 },
    { -5,-5, 7,-5, -5,-5, 7,-5 },
    { -5,-5, 7,-5, -5,-5, 7,-5 },
    { -3,-3, 9,-3, -3,-3, 9,-3 },
    { -3,-3, 9,-3, -3,-3, 9,-3 },
    { -5,-5, 7,-5, -5,-5, 7,-5 },
    {  0, 0,12, 0,  0, 0, 7, 0 }
};

static const int8_t mus_harm[MUS_COMPASSOS] = {
     7, 7, 3, 3,  9, 9, 3, 0,
     7, 7, 3, 3,  9, 9, 3, 7
};

static const int8_t mus_bat[MUS_PASSOS_COMP] = {
    1, 3, 2, 3,  1, 3, 2, 3
};

static const int mus_transp[NUM_FASES] = {
    0, -3, -5, +5, +2, -7, +7, -1
};

static float mus_freq(float base,int semitons){
    float f=base; int n=semitons,subir=1;
    if(n<0){ n=-n; subir=0; }
    for(int k=0;k<n;k++) f*= subir?1.059463094f:0.943874313f;
    return f;
}

static void Gerar_Musica(int f){
    if(f<0) f=0;
    if(f>=NUM_FASES) f=NUM_FASES-1;
    if(mus_pronta && mus_fase==f) return;

    const float sr=48000.0f;
    const float passo_frames=(sr*60.0f)/((float)MUS_BPM*2.0f);
    float f_base=mus_freq(220.0f,mus_transp[f]);

    float am=0,ab=0,ah=0,ar=0;
    float fm=f_base,fb=f_base*0.5f,fh=f_base;
    int mel_ant=-2,bx_ant=-2;
    float env_m=0,env_b=0,env_h=0;
    float noise_lp=0;

    for(int i=0;i<MUS_FRAMES;i++){
        float pos_f=(float)i/passo_frames;
        int pos=(int)pos_f;
        while(pos>=MUS_TOTAL) pos-=MUS_TOTAL;
        float frac=pos_f-(float)(int)pos_f;
        while(frac>=1.0f) frac-=1.0f;

        int comp=pos/MUS_PASSOS_COMP;
        int sub =pos%MUS_PASSOS_COMP;

        int nm=mus_mel[comp][sub];
        if(nm!=mel_ant){
            if(nm>=0){ fm=mus_freq(f_base,nm+12); env_m=1.0f; }
            else env_m*=0.4f;
            mel_ant=nm;
        }
        if(env_m>0.0f){
            env_m-=1.0f/(passo_frames*0.72f);
            if(env_m<0.0f) env_m=0.0f;
        }

        int nb=mus_baixo[comp][sub];
        if(nb!=bx_ant || sub%2==0){
            fb=mus_freq(f_base,nb-12);
            env_b=0.92f;
            bx_ant=nb;
        }
        if(env_b>0.0f){
            env_b-=1.0f/(passo_frames*0.85f);
            if(env_b<0.0f) env_b=0.0f;
        }

        if(sub==2||sub==6){
            fh=mus_freq(f_base,(int)mus_harm[comp]);
            env_h=0.75f;
        }
        if(env_h>0.0f){
            env_h-=1.0f/(passo_frames*0.45f);
            if(env_h<0.0f) env_h=0.0f;
        }

        int bat=mus_bat[sub];
        float vbat=0.0f;
        if(bat>0 && frac<0.26f){
            float tb=frac/0.26f;
            float eb=(1.0f-tb)*(1.0f-tb);
            noise_lp=noise_lp*0.70f+(frand()-0.5f)*0.30f;
            if(bat==1){
                float fbk=120.0f-76.0f*tb;
                ar+=(2.0f*M_PI_F*fbk)/sr;
                if(ar>2.0f*M_PI_F) ar-=2.0f*M_PI_F;
                vbat=msin(ar)*0.56f*eb;
            } else if(bat==2){
                vbat=noise_lp*0.62f*eb;
            } else {
                vbat=(frand()-0.5f)*0.20f*eb*eb;
            }
        }

        am+=(2.0f*M_PI_F*fm)/sr; if(am>2.0f*M_PI_F) am-=2.0f*M_PI_F;
        ab+=(2.0f*M_PI_F*fb)/sr; if(ab>2.0f*M_PI_F) ab-=2.0f*M_PI_F;
        ah+=(2.0f*M_PI_F*fh)/sr; if(ah>2.0f*M_PI_F) ah-=2.0f*M_PI_F;

        float mel=msin(am)*0.62f+msin(am*2.0f)*0.24f+msin(am*3.0f)*0.12f;
        float baixo=msin(ab)*0.84f+msin(ab*2.0f)*0.12f;
        float harm=msin(ah)*0.52f+msin(ah*1.498f)*0.30f;

        float v = mel   * env_m * 0.34f
                + baixo * env_b * 0.34f
                + harm  * env_h * 0.14f
                + vbat  * 0.24f;

        float tg=(float)i/(float)MUS_FRAMES;
        if(tg<0.003f)      v*=tg/0.003f;
        else if(tg>0.997f) v*=(1.0f-tg)/0.003f;

        int16_t sv=(int16_t)(v*8000.0f);
        g_musica[i*2]=sv;
        g_musica[i*2+1]=(int16_t)((int32_t)sv*94/100);
    }
    mus_pos=0; mus_pronta=true; mus_fase=f;
}

/* ============================================================================
   [8] MISTURA E ENVIO
============================================================================ */

static float Vol_Do_Evento(int id){
    switch(id){
        case S_TIRO:                    return CFG_VOL_TIRO/100.0f;
        case S_TELEG:                   return CFG_VOL_TELEG/100.0f;
        case S_EXPLOSAO: case S_EXPLO_GRANDE:
        case S_PONTE: case S_COMBO:
        case S_ROCHA:                   return CFG_VOL_EXPLOSAO/100.0f;
        case S_BONUS:                   return CFG_VOL_BONUS/100.0f;
        case S_ABASTECE:                return CFG_VOL_COMB/100.0f;
        case S_DANO:                    return CFG_VOL_DANO/100.0f;
        case S_MORTE: case S_GAMEOVER:  return CFG_VOL_MORTE/100.0f;
        case S_FASE: case S_INICIO:
        case S_CAMPEAO: case S_FOGO_ART:return CFG_VOL_FASE/100.0f;
        case S_BIP: case S_AVISO:       return CFG_VOL_BIP/100.0f;
        default:                        return 0.80f;
    }
}

static void Tocar(int id,int prio){
    if(mudo||id<0||id>=N_SFX) return;
    if(prio==0 && ev_cool>0) return;
    int livre=-1;
    for(int i=0;i<EV_SLOTS;i++) if(ev[i].id<0){ livre=i; break; }
    if(livre<0){
        int pior=0;
        for(int i=1;i<EV_SLOTS;i++) if(ev[i].prio<ev[pior].prio) pior=i;
        if(prio<=ev[pior].prio) return;
        livre=pior;
    }
    ev[livre].id=id; ev[livre].pos=0; ev[livre].prio=prio;
    ev[livre].vol=Vol_Do_Evento(id);
    if(prio==0) ev_cool=2;
}

static void Audio_Stop(void){
    for(int i=0;i<EV_SLOTS;i++){ ev[i].id=-1; ev[i].pos=0; ev[i].prio=0; }
    if(hda_em_uso()){
        memset(g_mix,0,sizeof(g_mix));
        hda_enviar_nb(g_mix,(uint32_t)(MIX_FRAMES*4));
    } else sys_audio_stop();
    aud_iniciado=0;
}

static void Mixar_E_Tocar(void){
    float mus_vol=CFG_VOL_MUSICA/100.0f;
    if(pausado)     mus_vol*=0.35f;
    if(game_over)   mus_vol*=0.25f;
    if(fase_limpa)  mus_vol*=0.45f;
    if(celebrando)  mus_vol*=0.30f;
    if(countdown>0) mus_vol*=0.50f;
    if(comb_baixo)  mus_vol*=0.80f;

    for(int i=0;i<MIX_FRAMES;i++){
        float v=0.0f;
        if(mus_pronta){
            uint32_t idx=mus_pos+(uint32_t)i;
            while(idx>=MUS_FRAMES) idx-=MUS_FRAMES;
            v+=(float)g_musica[idx*2]*mus_vol;
        }
        for(int s=0;s<EV_SLOTS;s++){
            if(ev[s].id<0) continue;
            uint32_t idx=ev[s].pos+(uint32_t)i;
            if(idx<sfx_frames[ev[s].id])
                v+=(float)sfx[ev[s].id][idx]*ev[s].vol;
        }
        if(v> 32000.0f) v= 32000.0f;
        if(v<-32000.0f) v=-32000.0f;
        int16_t sv=(int16_t)v;
        g_mix[i*2]=sv; g_mix[i*2+1]=sv;
    }
    if(mus_pronta){
        mus_pos+=MIX_FRAMES;
        while(mus_pos>=MUS_FRAMES) mus_pos-=MUS_FRAMES;
    }
    for(int s=0;s<EV_SLOTS;s++){
        if(ev[s].id<0) continue;
        ev[s].pos+=MIX_FRAMES;
        if(ev[s].pos>=sfx_frames[ev[s].id]){
            ev[s].id=-1; ev[s].pos=0; ev[s].prio=0;
        }
    }
    hda_enviar_nb(g_mix,(uint32_t)(MIX_FRAMES*4));
}

static void Audio_Tick(void){
    if(ev_cool>0) ev_cool--;
    if(mudo||CFG_SEM_AUDIO){
        if(hda_em_uso()){
            memset(g_mix,0,sizeof(g_mix));
            hda_enviar_nb(g_mix,(uint32_t)(MIX_FRAMES*4));
        } else sys_audio_stop();
        aud_iniciado=0;
        return;
    }
    uint64_t agora=get_system_ticks();
    if(!aud_iniciado){
        aud_t0=agora; aud_ms_feitos=0; aud_iniciado=1; return;
    }
    uint64_t passou=agora-aud_t0;
    uint64_t alvo=(passou*40ULL)/45ULL;
    if(alvo<=aud_ms_feitos) return;
    uint64_t falta=alvo-aud_ms_feitos;
    int blocos=(int)(falta/40ULL);
    if(blocos<=0) return;
    if(blocos>MIX_MAX_BLOCOS){
        blocos=MIX_MAX_BLOCOS;
        aud_ms_feitos=alvo-(uint64_t)(blocos*40);
    }
    for(int b=0;b<blocos;b++) Mixar_E_Tocar();
    aud_ms_feitos+=(uint64_t)(blocos*40);
}
/* ============================================================================
   [9] ACESSO AO MAPA DO RIO
   
   O mapa corre de BAIXO para CIMA: a linha RIO_ROWS-1 e o inicio
   da fase, a linha 0 e o fim. O scroll_y conta quantos pixels ja
   passaram; a linha visivel no fundo do ecra e
   
       r_fundo = (RIO_ROWS-1) - scroll_y/TILE
============================================================================ */

static inline int Cel(int c,int r){
    if(c<0||c>=RIO_COLS) return C_TERRA;
    if(r<0||r>=RIO_ROWS) return C_AGUA;
    return g_mapa[r][c];
}
static inline void Set(int c,int r,int t){
    if(c<0||c>=RIO_COLS||r<0||r>=RIO_ROWS) return;
    g_mapa[r][c]=(uint8_t)t;
}

static float Linha_Fundo(void){
    return (float)(RIO_ROWS-1) - scroll_y/(float)TILE;
}

static int Mundo_Para_Ecran(float wy){
    float lf=Linha_Fundo();
    return GY + GH - (int)((lf*TILE - wy)) - TILE;
}

/* limites de agua navegavel numa linha */
static void Limites_Rio(int r,int* c0,int* c1){
    *c0=0; *c1=RIO_COLS-1;
    if(r<0||r>=RIO_ROWS) return;
    int a=-1,b=-1;
    for(int c=0;c<RIO_COLS;c++){
        if(g_mapa[r][c]==C_AGUA){ if(a<0)a=c; b=c; }
    }
    if(a<0){ *c0=RIO_COLS/2; *c1=RIO_COLS/2; return; }
    *c0=a; *c1=b;
}

/* ============================================================================
   [10] GERACAO DO RIO
   
   [v2] Ilhas maiores e mais frequentes conforme o tema. As fases
        7 e 8 tem rio estreito e serpenteante — muito mais dificil.
   
   Regras de seguranca mantidas:
     - largura minima garantida, nunca fecha
     - margens movem-se no maximo 1 celula por linha
     - primeiros 20 linhas largos e rectos
============================================================================ */

static void Gerar_Rio(int f){
    const TemaFase* T=&g_temas[f];
    uint32_t s=(uint32_t)(0x9E3779B9u ^ (uint32_t)f*2654435761u);

    for(int r=0;r<RIO_ROWS;r++)
        for(int c=0;c<RIO_COLS;c++)
            g_mapa[r][c]=C_TERRA;

    int centro_ant=RIO_COLS/2;
    int larg_ant=(T->larg_min+T->larg_max)/2;

    for(int r=RIO_ROWS-1;r>=0;r--){
        int dist=(RIO_ROWS-1)-r;

        float n1=ruido1(dist,26,s);
        float n2=ruido1(dist,9,s^0x51ED2701u);
        float nl=n1*0.70f+n2*0.30f;

        int larg=T->larg_min+(int)(nl*(float)(T->larg_max-T->larg_min));
        if(larg<T->larg_min) larg=T->larg_min;
        if(larg>T->larg_max) larg=T->larg_max;

        float nc=ruido1(dist,34,s^0x2545F491u);
        float amp=(float)T->sinuosidade/100.0f;
        int alvo=RIO_COLS/2+
                 (int)((nc-0.5f)*2.0f*amp*(float)(RIO_COLS-larg-2)*0.5f);

        if(dist<20){
            larg=(T->larg_max+2);
            if(larg>RIO_COLS-4) larg=RIO_COLS-4;
            alvo=RIO_COLS/2;
        }

        int centro=centro_ant;
        if(alvo>centro) centro++;
        else if(alvo<centro) centro--;
        if(larg>larg_ant+1) larg=larg_ant+1;
        if(larg<larg_ant-1) larg=larg_ant-1;
        if(larg<T->larg_min) larg=T->larg_min;

        int c0=centro-larg/2;
        int c1=c0+larg-1;
        if(c0<1){ c0=1; c1=c0+larg-1; }
        if(c1>RIO_COLS-2){ c1=RIO_COLS-2; c0=c1-larg+1; }
        if(c0<1) c0=1;

        for(int c=c0;c<=c1;c++) g_mapa[r][c]=C_AGUA;

        /* [v2] ilhas: mais frequentes e maiores nas fases finais.
           Deixa sempre passagem de 2 celulas de cada lado. */
        if(dist>26 && larg>=T->larg_min+3){
            uint32_t h=hash2((uint32_t)dist,777u,s^0xABCD1234u);
            if((int)(h%100) < T->ilhas/2){
                int iw=2+(int)((h>>8)%3);
                int espaco=larg-iw-4;
                if(espaco<1) espaco=1;
                int ic=c0+2+(int)((h>>4)%(unsigned)espaco);
                int ih=3+(int)((h>>12)%5);
                for(int k=0;k<ih;k++){
                    int rr=r-k;
                    if(rr<2) break;
                    for(int c=ic;c<ic+iw && c<=c1-2;c++)
                        if(c>c0+1) g_mapa[rr][c]=C_ILHA;
                }
            }
        }

        centro_ant=centro;
        larg_ant=larg;
    }
}

/* ============================================================================
   [11] POVOAR A FASE — pontes, postos, bonus, rochas
   
   [v2] Os INIMIGOS nao sao todos criados aqui. Criamos os do
        primeiro troco e depois o Spawn_Continuo gera mais a frente
        conforme o scroll avanca. Era por isso que depois da primeira
        ponte ja nao aparecia ninguem: os 40 slots esgotavam na
        geracao inicial e nunca eram libertados.
============================================================================ */

static void Add_Inimigo(int tipo,float x,float y){
    for(int i=0;i<MAX_INIM;i++){
        if(g_inim[i].ativo) continue;
        g_inim[i].tipo=tipo;
        g_inim[i].x=x; g_inim[i].y=y;
        g_inim[i].vx=0; g_inim[i].vy=0;
        g_inim[i].ativo=true;
        g_inim[i].dir=(frand()<0.5f)?-1:1;
        g_inim[i].anim=rand_int(60);
        g_inim[i].timer=0;
        g_inim[i].tiro_cool=90+rand_int(150);
        g_inim[i].rajada_resta=0;
        g_inim[i].rajada_cool=0;
        g_inim[i].vida=(tipo==I_NAVIO||tipo==I_TORRE)?2:1;
        return;
    }
}

static void Add_Posto(float x,float y){
    for(int i=0;i<MAX_POSTOS;i++){
        if(g_posto[i].ativo) continue;
        g_posto[i].x=x; g_posto[i].y=y;
        g_posto[i].w=30; g_posto[i].h=44;
        g_posto[i].ativo=true;
        g_posto[i].anim=rand_int(60);
        return;
    }
}

static void Add_Bonus(int tipo,float x,float y){
    for(int i=0;i<MAX_BONUS;i++){
        if(g_bonus[i].ativo) continue;
        g_bonus[i].tipo=tipo;
        g_bonus[i].x=x; g_bonus[i].y=y;
        g_bonus[i].ativo=true;
        g_bonus[i].anim=rand_int(60);
        return;
    }
}

static void Add_Rocha(int tipo,float x,float y){
    for(int i=0;i<MAX_ROCHAS;i++){
        if(g_rocha[i].ativa) continue;
        g_rocha[i].tipo=tipo;
        g_rocha[i].x=x; g_rocha[i].y=y;
        g_rocha[i].w=(tipo==1)?34:24;
        g_rocha[i].h=(tipo==1)?16:22;
        g_rocha[i].ativa=true;
        g_rocha[i].vida=(tipo==2)?1:2;
        g_rocha[i].anim=rand_int(60);
        return;
    }
}

static void Limpar_Entidades(void){
    for(int i=0;i<MAX_INIM;i++)    g_inim[i].ativo=false;
    for(int i=0;i<MAX_POSTOS;i++)  g_posto[i].ativo=false;
    for(int i=0;i<MAX_PONTES;i++)  g_ponte[i].ativa=false;
    for(int i=0;i<MAX_ROCHAS;i++)  g_rocha[i].ativa=false;
    for(int i=0;i<MAX_BONUS;i++)   g_bonus[i].ativo=false;
    for(int i=0;i<MAX_TIROS;i++)   g_tiro[i].vida=0;
    for(int i=0;i<MAX_TIROS_E;i++) g_tiroe[i].vida=0;
    for(int i=0;i<MAX_PARTS;i++)   g_parts[i].vida=0;
}

/* escolhe um tipo de inimigo valido para a fase */
static int Tipo_Inim_Fase(int f,uint32_t h){
    int pool[5];
    int np=0;
    pool[np++]=I_NAVIO;
    pool[np++]=I_HELI;
    if(f>=1) pool[np++]=I_AVIAO;
    if(f>=2) pool[np++]=I_JIPE;
    if(f>=3) pool[np++]=I_TORRE;
    int t=pool[(int)(h%(unsigned)np)];

    /* [BAL] O NAVIO e o alvo de 2 tiros: so fica em 1 de cada 3
       sorteios que cairiam nele. Nos outros dois e trocado por um
       alvo de 1 tiro. Reduz os barcos a cerca de um terco. */
    if(t==I_NAVIO && (int)((h>>17)%3)!=0){
        t=(f>=1 && ((h>>21)&1)) ? I_AVIAO : I_HELI;
    }
    return t;
}

/* [BAL] tecto de inimigos vivos em simultaneo.
   Fase 1: 4  ->  Fase 8: 7.  Facil -1, Dificil +1.
   E este tecto que garante que o ecra nunca enche, independentemente
   da densidade ou da velocidade de scroll. */
static int Inim_Cap(void){
    int cap=4+fase_atual/2;
    if(cfg_dif==1) cap-=1;
    if(cfg_dif==3) cap+=1;
    if(cap<3) cap=3;
    return cap;
}
static int Inim_Vivos(void){
    int n=0;
    for(int i=0;i<MAX_INIM;i++) if(g_inim[i].ativo) n++;
    return n;
}

/* coloca um inimigo numa linha, respeitando terreno e pontes */
static bool Colocar_Inim_Linha(int f,int r,uint32_t h){
    /* [BAL] nunca acima do tecto */
    if(Inim_Vivos()>=Inim_Cap()) return false;

    int c0,c1;
    Limites_Rio(r,&c0,&c1);
    int larg=c1-c0+1;
    if(larg<4) return false;

    for(int k=0;k<MAX_PONTES;k++){
        if(!g_ponte[k].ativa) continue;
        int pr=(int)(g_ponte[k].y/TILE);
        if(r>pr-3 && r<pr+3) return false;
    }

    int tipo=Tipo_Inim_Fase(f,h>>6);
    const TipoInim* TI=&g_inim_t[tipo];
    int c;
    if(TI->terra){
        c=((h>>10)&1)? (c0-2) : (c1+2);
        if(c<1) c=1;
        if(c>RIO_COLS-2) c=RIO_COLS-2;
        if(Cel(c,r)==C_AGUA) return false;
    } else {
        int esp=larg-2; if(esp<1) esp=1;
        c=c0+1+(int)((h>>10)%(unsigned)esp);
    }
    Add_Inimigo(tipo,(float)(c*TILE),(float)(r*TILE));
    return true;
}

static void Povoar_Fase(int f){
    const TemaFase* T=&g_temas[f];
    uint32_t s=(uint32_t)(0x1234567u ^ (uint32_t)f*2246822519u);

    Limpar_Entidades();

    /* ---- PONTES ---- */
    int n_pontes=3+f/3;
    if(n_pontes>MAX_PONTES) n_pontes=MAX_PONTES;
    int passo=(RIO_ROWS-60)/n_pontes;

    for(int k=0;k<n_pontes;k++){
        int r=(RIO_ROWS-40)-(k+1)*passo;
        if(r<12) r=12+k*4;
        int c0,c1;
        Limites_Rio(r,&c0,&c1);
        g_ponte[k].y=(float)(r*TILE);
        g_ponte[k].c0=c0;
        g_ponte[k].c1=c1;
        g_ponte[k].ativa=true;
        g_ponte[k].vida=3+f/2;
        g_ponte[k].anim=0;

        int rp=r+12;
        if(rp<RIO_ROWS-4){
            int pc0,pc1;
            Limites_Rio(rp,&pc0,&pc1);
            int larg=pc1-pc0+1;
            int pc=pc0+larg/2-1;
            Add_Posto((float)(pc*TILE),(float)(rp*TILE));
        }
    }

    /* ---- ROCHAS: obstaculos flutuantes ---- */
    for(int r=RIO_ROWS-30;r>14;r-=4){
        uint32_t h=hash2((uint32_t)r,53u,s^0x77AA33u);
        if((int)(h%100)>=T->rochas) continue;
        int c0,c1;
        Limites_Rio(r,&c0,&c1);
        int larg=c1-c0+1;
        if(larg<5) continue;
        int esp=larg-4; if(esp<1) esp=1;
        int c=c0+2+(int)((h>>7)%(unsigned)esp);
        int tipo=(int)((h>>13)%3);
        Add_Rocha(tipo,(float)(c*TILE),(float)(r*TILE));
    }

    /* ---- INIMIGOS do primeiro troco (ate ~40 linhas a frente) ----
       [BAL] escalada mais suave e tecto mais baixo. */
    int dens=T->dens_inim + f*2;
    if(dens>68) dens=68;
    for(int r=RIO_ROWS-26;r>RIO_ROWS-70 && r>10;r-=2){
        uint32_t h=hash2((uint32_t)r,31u,s);
        if((int)(h%100)>=dens) continue;
        Colocar_Inim_Linha(f,r,h);
    }
    spawn_linha=RIO_ROWS-70;
    spawn_cont=0;

    /* ---- BONUS ---- */
    int n_bonus=8+f;
    if(n_bonus>MAX_BONUS) n_bonus=MAX_BONUS;
    for(int k=0;k<n_bonus;k++){
        int r=20+(int)(hash2((uint32_t)k,99u,s)%(unsigned)(RIO_ROWS-40));
        int c0,c1;
        Limites_Rio(r,&c0,&c1);
        int larg=c1-c0+1;
        if(larg<3) continue;
        int esp=larg-2; if(esp<1) esp=1;
        int c=c0+1+(int)(hash2((uint32_t)k,131u,s)%(unsigned)esp);

        int sorte=(int)(hash2((uint32_t)k,177u,s)%100);
        int tipo;
        if(sorte<26)      tipo=B_VIDA;
        else if(sorte<48) tipo=B_COMB;
        else if(sorte<64) tipo=B_ESCUDO;
        else if(sorte<80) tipo=B_TIRO_DUPLO;
        else if(sorte<92) tipo=B_TELEG;
        else              tipo=B_PONTOS;
        Add_Bonus(tipo,(float)(c*TILE),(float)(r*TILE));
    }

    /* ---- ONDAS ---- */
    for(int i=0;i<RR_MAX_ONDAS;i++){
        int r=(int)(hash2((uint32_t)i,211u,s)%(unsigned)RIO_ROWS);
        int c0,c1;
        Limites_Rio(r,&c0,&c1);
        int larg=c1-c0+1;
        g_onda[i].c0=c0;
        g_onda[i].larg=(larg>2)?
            (2+(int)(hash2((uint32_t)i,223u,s)%(unsigned)(larg-2))):1;
        g_onda[i].y=(float)(r*TILE);
        g_onda[i].fase=rand_int(240);
    }
}

static void Montar_Fase(int f){
    if(f<0) f=0;
    if(f>=NUM_FASES) f=NUM_FASES-1;
    Gerar_Rio(f);
    Povoar_Fase(f);
}

/* ---------------------------------------------------------------------------
   [v2] RECICLAGEM E SPAWN CONTINUO
   
   Reciclar: inimigos e rochas que ficaram muito abaixo do ecra sao
             desactivados, libertando slots.
   
   Spawn_Continuo: gera novos inimigos a frente, na linha que esta
             a entrar no topo do ecra. Assim ha adversarios do
             principio ao fim de TODAS as fases.
--------------------------------------------------------------------------- */
static void Reciclar_Entidades(void){
    float lf=Linha_Fundo();
    float limite_baixo=(lf+3.0f)*(float)TILE;   /* abaixo do ecra */

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].ativo) continue;
        if(g_inim[i].y > limite_baixo) g_inim[i].ativo=false;
    }
    for(int i=0;i<MAX_ROCHAS;i++){
        if(!g_rocha[i].ativa) continue;
        if(g_rocha[i].y > limite_baixo) g_rocha[i].ativa=false;
    }
    for(int i=0;i<MAX_BONUS;i++){
        if(!g_bonus[i].ativo) continue;
        if(g_bonus[i].y > limite_baixo) g_bonus[i].ativo=false;
    }
}

static void Spawn_Continuo(void){
    const TemaFase* T=&g_temas[fase_atual];
    int dens=T->dens_inim + fase_atual*2;
    if(dens>68) dens=68;

    /* linha que esta a entrar no topo do ecra, com margem */
    float lf=Linha_Fundo();
    int r_alvo=(int)(lf - (float)VIEW_ROWS - 4.0f);
    if(r_alvo<8) return;
    if(r_alvo>=spawn_linha) return;

    /* gera todas as linhas entre o alvo e a ultima povoada */
    int de=spawn_linha-1;
    int ate=r_alvo;
    if(de-ate>10) ate=de-10;      /* limita o trabalho por frame */

    uint32_t s=(uint32_t)(0x1234567u ^ (uint32_t)fase_atual*2246822519u);
    for(int r=de;r>=ate;r--){
        /* [BAL] inimigos de 2 em 2 linhas, igual ao Povoar_Fase.
           Antes era em TODAS as linhas: densidade efectiva a dobrar
           a meio da fase. Era essa a causa do ecra cheio. */
        if((r%2)==0){
            uint32_t h=hash2((uint32_t)r,31u,s);
            if((int)(h%100)<dens) Colocar_Inim_Linha(fase_atual,r,h);
        }

        /* rochas tambem continuam a aparecer — inalterado */
        uint32_t hr=hash2((uint32_t)r,53u,s^0x77AA33u);
        if((r%4)==0 && (int)(hr%100)<T->rochas){
            int c0,c1;
            Limites_Rio(r,&c0,&c1);
            int larg=c1-c0+1;
            if(larg>=5){
                int esp=larg-4; if(esp<1) esp=1;
                int c=c0+2+(int)((hr>>7)%(unsigned)esp);
                Add_Rocha((int)((hr>>13)%3),
                          (float)(c*TILE),(float)(r*TILE));
            }
        }
    }
    spawn_linha=ate;
}

/* ============================================================================
   [12] ATMOSFERA POR FASE
============================================================================ */

static void Init_Atmosfera(int f){
    const TemaFase* T=&g_temas[f];
    g_n_nuv=0; g_n_est=0; g_n_flo=0; g_n_pin=0; g_n_ave=0;
    g_relampago=0; g_relampago_cool=160+rand_int(240);

    if(!cfg_atmosfera) return;
    int ct=T->ceu_tipo;

    if(ct==CEU_DIA||ct==CEU_SOL||ct==CEU_ALPINO||
       ct==CEU_TROPICAL||ct==CEU_POEIRA){
        int n=(ct==CEU_DIA)?10:(ct==CEU_TROPICAL)?8:5;
        if(n>RR_MAX_NUVENS) n=RR_MAX_NUVENS;
        g_n_nuv=n;
        for(int i=0;i<n;i++){
            g_nuv[i].x=frand()*(float)(GW+240)-120.0f;
            g_nuv[i].y=(float)(10+rand_int(120));
            g_nuv[i].w=(float)(44+rand_int(58));
            g_nuv[i].vel=0.05f+frand()*0.14f;
            g_nuv[i].tipo=rand_int(3);
        }
    }
    if(ct==CEU_NOITE){
        g_n_est=RR_MAX_ESTRELAS;
        for(int i=0;i<g_n_est;i++){
            g_est[i].x=frand()*(float)GW;
            g_est[i].y=frand()*(float)GH;
            g_est[i].fase=rand_int(240);
            g_est[i].brilho=40+rand_int(60);
        }
    }
    if(ct==CEU_NEVE){
        g_n_flo=RR_MAX_FLOCOS;
        for(int i=0;i<g_n_flo;i++){
            int cam=i%3;
            g_flo[i].cam=cam;
            g_flo[i].x=frand()*(float)GW;
            g_flo[i].y=frand()*(float)GH;
            g_flo[i].vy=0.6f+(float)cam*0.8f+frand()*0.4f;
            g_flo[i].vx=(frand()-0.5f)*0.5f;
            g_flo[i].tam=1+cam;
        }
    }
    if(ct==CEU_CHUVA){
        g_n_pin=RR_MAX_PINGOS;
        for(int i=0;i<g_n_pin;i++){
            g_pin[i].x=frand()*(float)(GW+120)-60.0f;
            g_pin[i].y=frand()*(float)GH;
            g_pin[i].vy=8.0f+frand()*5.0f;
            g_pin[i].vx=-1.4f-frand()*1.2f;
            g_pin[i].comp=6+rand_int(8);
        }
        g_n_nuv=8;
        for(int i=0;i<g_n_nuv;i++){
            g_nuv[i].x=frand()*(float)(GW+200)-100.0f;
            g_nuv[i].y=(float)(6+rand_int(70));
            g_nuv[i].w=(float)(70+rand_int(50));
            g_nuv[i].vel=0.16f+frand()*0.20f;
            g_nuv[i].tipo=rand_int(3);
        }
    }
    if(ct==CEU_DIA||ct==CEU_ALPINO||ct==CEU_TROPICAL){
        int n=(ct==CEU_TROPICAL)?5:3;
        if(n>RR_MAX_AVES) n=RR_MAX_AVES;
        g_n_ave=n;
        for(int i=0;i<n;i++){
            g_ave[i].x=frand()*(float)GW;
            g_ave[i].y=(float)(20+rand_int(110));
            g_ave[i].vx=(frand()<0.5f?-1.0f:1.0f)*(0.28f+frand()*0.42f);
            g_ave[i].fase=frand()*2.0f*M_PI_F;
            g_ave[i].tam=3+rand_int(3);
            g_ave[i].n=2+rand_int(4);
        }
    }
}

static void Update_Atmosfera(void){
    if(!cfg_atmosfera) return;
    const TemaFase* T=&g_temas[fase_atual];

    for(int i=0;i<g_n_nuv;i++){
        g_nuv[i].x-=g_nuv[i].vel;
        g_nuv[i].y+=vel_scroll*0.06f;
        float lim=g_nuv[i].w+140.0f;
        if(g_nuv[i].x<-lim) g_nuv[i].x=(float)GW+90.0f+frand()*70.0f;
        if(g_nuv[i].y>(float)GH*0.55f){
            g_nuv[i].y=-30.0f;
            g_nuv[i].x=frand()*(float)(GW+200)-100.0f;
        }
    }
    for(int i=0;i<g_n_est;i++){
        g_est[i].fase++;
        if(g_est[i].fase>=240) g_est[i].fase=0;
        g_est[i].y+=vel_scroll*0.02f;
        if(g_est[i].y>(float)GH) g_est[i].y-=(float)GH;
    }

    for(int i=0;i<g_n_flo;i++){
        g_flo[i].y+=g_flo[i].vy+vel_scroll*0.30f;
        g_flo[i].x+=g_flo[i].vx-g_p.vx*0.08f;
        if(g_flo[i].y>(float)GH){ g_flo[i].y=-4.0f; g_flo[i].x=frand()*(float)GW; }
        if(g_flo[i].x<-6.0f) g_flo[i].x=(float)GW+4.0f;
        if(g_flo[i].x>(float)GW+6) g_flo[i].x=-4.0f;
    }
    for(int i=0;i<g_n_pin;i++){
        g_pin[i].y+=g_pin[i].vy+vel_scroll*0.45f;
        g_pin[i].x+=g_pin[i].vx-g_p.vx*0.06f;
        if(g_pin[i].y>(float)GH){
            g_pin[i].y=-12.0f;
            g_pin[i].x=frand()*(float)(GW+120)-20.0f;
        }
        if(g_pin[i].x<-70.0f) g_pin[i].x=(float)GW+40.0f;
    }

    if(T->ceu_tipo==CEU_CHUVA){
        if(g_relampago>0) g_relampago--;
        if(g_relampago_cool>0) g_relampago_cool--;
        else {
            g_relampago=3+rand_int(4);
            g_relampago_cool=200+rand_int(340);
            flash=3;
        }
    }

    for(int i=0;i<g_n_ave;i++){
        g_ave[i].x+=g_ave[i].vx;
        g_ave[i].fase+=0.14f;
        if(g_ave[i].fase>2.0f*M_PI_F) g_ave[i].fase-=2.0f*M_PI_F;
        g_ave[i].y+=msin(g_ave[i].fase*0.35f)*0.22f+vel_scroll*0.10f;
        if(g_ave[i].x<-40.0f) g_ave[i].x=(float)GW+30.0f;
        if(g_ave[i].x>(float)GW+40) g_ave[i].x=-30.0f;
        if(g_ave[i].y>(float)GH*0.5f){
            g_ave[i].y=-20.0f;
            g_ave[i].x=frand()*(float)GW;
        }
        if(g_ave[i].y<-30.0f) g_ave[i].y=(float)GH*0.4f;
    }

    for(int i=0;i<RR_MAX_ONDAS;i++){
        g_onda[i].fase++;
        if(g_onda[i].fase>=240) g_onda[i].fase=0;
    }
}

/* ============================================================================
   [13] COLISAO
============================================================================ */

static bool Ret_Solido(float x,float y,int w,int h){
    int c0=(int)(x/TILE), c1=(int)((x+w-1)/TILE);
    int r0=(int)(y/TILE), r1=(int)((y+h-1)/TILE);
    for(int r=r0;r<=r1;r++)
        for(int c=c0;c<=c1;c++){
            int t=Cel(c,r);
            if(t==C_TERRA||t==C_ILHA) return true;
        }
    return false;
}

static bool Ret_Toca(float ax,float ay,int aw,int ah,
                     float bx,float by,int bw,int bh){
    return (ax<bx+bw && ax+aw>bx && ay<by+bh && ay+ah>by);
}

/* ============================================================================
   [14] DANO, MORTE E COMBUSTIVEL
============================================================================ */

static void Machucar(int dano){
    if(g_p.invenc>0 || morte_timer>0) return;
    if(g_p.escudo>0){
        g_p.escudo=0;
        g_p.invenc=40;
        flash=4; shake=3;
        Tocar(S_DANO,1);
        Msg("ESCUDO ABSORVEU!");
        return;
    }
    int d=(int)((float)dano*Dif_Dano());
    if(d<1) d=1;
    vida-=d;
    g_p.invenc=INVENC_FRAMES;
    flash=6; shake=5;
    Tocar(S_DANO,2);
    if(vida<=0){
        vida=0;
        morte_timer=MORTE_FRAMES;
        g_p.vivo=false;
        shake=14; flash=10;
        Spawn_Parts(RIO_OX+g_p.x+g_p.w*0.5f, GY+AVIAO_Y+g_p.h*0.5f,
                    Av_Corpo(),26);
        Spawn_Parts(RIO_OX+g_p.x+g_p.w*0.5f, GY+AVIAO_Y+g_p.h*0.5f,
                    0xFF8030,20);
        Tocar(S_MORTE,2);
        Parar_Celebracao();
    }
}

static void Reiniciar_Fase(void){
    Montar_Fase(fase_atual);
    Init_Atmosfera(fase_atual);
    scroll_y=0;
    scroll_iy=0;
    vel_scroll=(float)CFG_DEF_VEL_CRUZ/100.0f;
    g_p.x=(float)(RIO_COLS*TILE/2 - 14);
    g_p.vx=0;
    g_p.w=28; g_p.h=32;
    g_p.face=0;
    g_p.invenc=90;
    g_p.tiro_cool=0;
    g_p.escudo=0;
    g_p.duplo=0;
    g_p.tiro_nivel=1; 
    g_p.teleg_municao=3;
    g_p.teleg_cool=0;
    g_p.vivo=true;
    vida=VIDA_MAX;
    comb=COMB_MAX;
    comb_cont=0;
    comb_baixo=false;
    morte_timer=0;
    countdown=COUNT_FRAMES; count_num=3; count_vai_timer=0;
    Tocar(S_BIP,2);
}

static void Apos_Morte(void){
    tentativas--;
    if(tentativas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
        return;
    }
    Reiniciar_Fase();
    Msg("TENTATIVA PERDIDA");
}

static void Update_Combustivel(void){
    if(morte_timer>0 || !g_p.vivo) return;

    float razao=vel_scroll/((float)CFG_DEF_VEL_CRUZ/100.0f);
    if(razao<0.2f) razao=0.2f;
    int custo=(int)((float)COMB_TICK_BASE*Dif_Comb()/razao);
    if(custo<6) custo=6;

    comb_cont++;
    if(comb_cont>=custo){
        comb_cont=0;
        if(comb>COMB_PISO){
            comb--;
            if(comb==COMB_AVISO){
                Msg("COMBUSTIVEL BAIXO — PROCURA UM POSTO");
                Tocar(S_AVISO,1);
            }
        }
    }

    bool era=comb_baixo;
    comb_baixo=(comb<=COMB_AVISO);
    if(comb_baixo && (tick%90)==0) Tocar(S_BIP,0);
    if(comb_baixo && !era) Tocar(S_AVISO,1);
}

static void Update_Postos(void){
    float py_mundo=(Linha_Fundo()*TILE) - (float)(GH-AVIAO_Y);

    for(int i=0;i<MAX_POSTOS;i++){
        Posto* p=&g_posto[i];
        if(!p->ativo) continue;
        p->anim++;

        int sy=Mundo_Para_Ecran(p->y);
        if(sy<GY-80 || sy>GY+GH+80) continue;

        if(Ret_Toca(g_p.x,py_mundo,g_p.w,g_p.h,
                    p->x,p->y,p->w,p->h)){
            if(comb<COMB_MAX){
                comb+=COMB_POSTO_GAIN;
                if(comb>COMB_MAX) comb=COMB_MAX;
                comb_baixo=(comb<=COMB_AVISO);
                if((tick%6)==0) Tocar(S_ABASTECE,0);
                if(comb==COMB_MAX) Msg("TANQUE CHEIO!");
            }
        }
    }
}

/* ============================================================================
   [14b] TIROS — normais, duplos e teleguiados
============================================================================ */

static void Atirar(void){
    if(countdown>0 || morte_timer>0 || !g_p.vivo) return;
    if(g_p.tiro_cool>0) return;

    int ativos=0;
    for(int i=0;i<MAX_TIROS;i++) if(g_tiro[i].vida>0) ativos++;

    int quer=g_p.tiro_nivel;
    if(quer<1) quer=1;
    if(quer>3) quer=3;

    /* espaco livre na pool e limite de tiros activos */
    int livres=MAX_TIROS-ativos;
    int maximo=TIRO_MAX_ACTIVOS+(quer-1)*2;
    if(ativos>=maximo) return;
    if(quer>livres) quer=livres;
    if(quer>maximo-ativos) quer=maximo-ativos;
    if(quer<1) return;

    float py_mundo=(Linha_Fundo()*TILE) - (float)(GH-AVIAO_Y);
    float vel=(float)TIRO_VEL*1.25f;      /* [v3] projectil mais rapido */
    int disparados=0;

    for(int i=0;i<MAX_TIROS && disparados<quer;i++){
        if(g_tiro[i].vida>0) continue;
        float off=0.0f;
        if(quer==2)      off=(disparados==0)?-7.0f:7.0f;
        else if(quer==3) off=(float)(disparados-1)*9.0f;
        g_tiro[i].x=g_p.x+g_p.w*0.5f-2+off;
        g_tiro[i].y=py_mundo-4;
        g_tiro[i].vx=0;
        g_tiro[i].vy=-vel;
        g_tiro[i].vida=110;
        g_tiro[i].duplo=(quer>=2);
        g_tiro[i].teleg=false;
        g_tiro[i].alvo=-1;
        disparados++;
    }
    if(disparados>0){
        int cool=(int)((TIRO_COOL*50)/100);  /* [v3] cadencia 2x mais rapida */
        if(cool<5) cool=5;
        g_p.tiro_cool=cool;
        Tocar(S_TIRO,0);
    }
}

/* ---------------------------------------------------------------------------
   [v2] TIRO TELEGUIADO
   
   Persegue o inimigo mais proximo a frente. Corrige o rumo a cada
   frame com forca TELEG_CURVA. Se o alvo morre, procura outro.
--------------------------------------------------------------------------- */
static int Alvo_Mais_Proximo(float x,float y){
    int melhor=-1;
    float md=TILE*16.0f;
    for(int i=0;i<MAX_INIM;i++){
        Inimigo* e=&g_inim[i];
        if(!e->ativo) continue;
        if(e->y>y) continue;                 /* so a frente (acima) */
        const TipoInim* T=&g_inim_t[e->tipo];
        float dx=(e->x+T->w*0.5f)-x;
        float dy=(e->y+T->h*0.5f)-y;
        float d=fabsf_(dx)+fabsf_(dy);
        if(d<md){ md=d; melhor=i; }
    }
    return melhor;
}

static void Atirar_Teleguiado(void){
    if(countdown>0 || morte_timer>0 || !g_p.vivo) return;
    if(g_p.teleg_municao<=0){ Msg("SEM MISSEIS — PEGA NO BONUS VERDE"); return; }
    if(g_p.teleg_cool>0) return;

    int activos=0;
    for(int i=0;i<MAX_TIROS;i++)
        if(g_tiro[i].vida>0 && g_tiro[i].teleg) activos++;
    if(activos>=TELEG_MAX_ACTIVOS) return;

    float py_mundo=(Linha_Fundo()*TILE)-(float)(GH-AVIAO_Y);
    float px=g_p.x+g_p.w*0.5f;

    for(int i=0;i<MAX_TIROS;i++){
        if(g_tiro[i].vida>0) continue;
        g_tiro[i].x=px-3;
        g_tiro[i].y=py_mundo-6;
        g_tiro[i].vx=0;
        g_tiro[i].vy=-TELEG_VEL;
        g_tiro[i].vida=TELEG_VIDA;
        g_tiro[i].duplo=false;
        g_tiro[i].teleg=true;
        g_tiro[i].alvo=Alvo_Mais_Proximo(px,py_mundo);
        g_p.teleg_municao--;
        g_p.teleg_cool=20;
        Tocar(S_TELEG,1);
        Msg("MISSIL LANCADO");
        return;
    }
}

static void Inimigo_Atira(Inimigo* e){
    for(int i=0;i<MAX_TIROS_E;i++){
        if(g_tiroe[i].vida>0) continue;
        const TipoInim* T=&g_inim_t[e->tipo];
        g_tiroe[i].x=e->x+T->w*0.5f-2;
        g_tiroe[i].y=e->y+T->h;
        float py_mundo=(Linha_Fundo()*TILE)-(float)(GH-AVIAO_Y);
        float dx=(g_p.x+g_p.w*0.5f)-(e->x+T->w*0.5f);
        float dy=py_mundo-e->y;
        float mag=fabsf_(dx)+fabsf_(dy);
        if(mag<1.0f) mag=1.0f;
        g_tiroe[i].vx=(dx/mag)*TIRO_E_VEL*0.7f;
        g_tiroe[i].vy=(dy/mag)*TIRO_E_VEL;
        if(g_tiroe[i].vy<0.6f) g_tiroe[i].vy=0.6f;
        g_tiroe[i].vida=170;
        return;
    }
}

static void Update_Tiros(void){
    if(g_p.tiro_cool>0) g_p.tiro_cool--;
    if(g_p.teleg_cool>0) g_p.teleg_cool--;

    float py_mundo=(Linha_Fundo()*TILE)-(float)(GH-AVIAO_Y);

    /* ---- tiros do aviao ---- */
    for(int i=0;i<MAX_TIROS;i++){
        Tiro* t=&g_tiro[i];
        if(t->vida<=0) continue;
        t->vida--;

        /* correccao de rumo do teleguiado */
        if(t->teleg){
            if(t->alvo<0 || !g_inim[t->alvo].ativo)
                t->alvo=Alvo_Mais_Proximo(t->x,t->y);
            if(t->alvo>=0 && g_inim[t->alvo].ativo){
                Inimigo* e=&g_inim[t->alvo];
                const TipoInim* TI=&g_inim_t[e->tipo];
                float dx=(e->x+TI->w*0.5f)-(t->x+2);
                float dy=(e->y+TI->h*0.5f)-(t->y+5);
                float mag=fabsf_(dx)+fabsf_(dy);
                if(mag<1.0f) mag=1.0f;
                float dvx=(dx/mag)*TELEG_VEL;
                float dvy=(dy/mag)*TELEG_VEL;
                t->vx += (dvx-t->vx)*TELEG_CURVA;
                t->vy += (dvy-t->vy)*TELEG_CURVA;
                if(t->vy>-1.0f) t->vy=-1.0f;
            }
            /* rasto de fumo */
            if((tick%3)==0){
                int sy=Mundo_Para_Ecran(t->y);
                Spawn_Parts(RIO_OX+t->x+2,sy+8,0x90A0B0,1);
            }
        }

        t->x+=t->vx;
        t->y+=t->vy;

        int sy=Mundo_Para_Ecran(t->y);
        if(sy<GY-30 || sy>GY+GH+20){ t->vida=0; continue; }

        if(Ret_Solido(t->x,t->y,4,10)){
            t->vida=0;
            Spawn_Parts(RIO_OX+t->x,sy,t->teleg?0xFFA040:0xC0A060,
                        t->teleg?10:4);
            if(t->teleg) Tocar(S_EXPLOSAO,0);
            continue;
        }

        /* inimigos */
        bool acertou=false;
        for(int k=0;k<MAX_INIM;k++){
            Inimigo* e=&g_inim[k];
            if(!e->ativo) continue;
            const TipoInim* TI=&g_inim_t[e->tipo];
            if(!Ret_Toca(t->x,t->y,4,10,e->x,e->y,TI->w,TI->h)) continue;
            e->vida -= t->teleg?3:1;
            t->vida=0;
            acertou=true;
            int ey=Mundo_Para_Ecran(e->y);
            if(e->vida<=0){
                e->ativo=false;
                score+=TI->pts;
                Spawn_Parts(RIO_OX+e->x+TI->w*0.5f,ey+TI->h*0.5f,
                            0xFF8030,t->teleg?22:14);
                Tocar(t->teleg?S_EXPLO_GRANDE:S_EXPLOSAO,1);
                shake=t->teleg?5:2;
            } else {
                Spawn_Parts(RIO_OX+e->x+TI->w*0.5f,ey+TI->h*0.5f,0xFFC060,5);
                Tocar(S_EXPLOSAO,0);
            }
            break;
        }
        if(acertou) continue;

        /* rochas */
        for(int k=0;k<MAX_ROCHAS;k++){
            Rocha* rc=&g_rocha[k];
            if(!rc->ativa) continue;
            if(!Ret_Toca(t->x,t->y,4,10,rc->x,rc->y,rc->w,rc->h)) continue;
            rc->vida -= t->teleg?3:1;
            t->vida=0;
            acertou=true;
            int ry=Mundo_Para_Ecran(rc->y);
            if(rc->vida<=0){
                rc->ativa=false;
                score+=PTS_ROCHA;
                Spawn_Parts(RIO_OX+rc->x+rc->w*0.5f,ry+rc->h*0.5f,
                            0xA09080,14);
                Tocar(S_ROCHA,1);
                shake=3;
            } else {
                Spawn_Parts(RIO_OX+rc->x+rc->w*0.5f,ry+rc->h*0.5f,0xC0B0A0,5);
                Tocar(S_ROCHA,0);
            }
            break;
        }
        if(acertou) continue;

        /* postos */
        for(int k=0;k<MAX_POSTOS;k++){
            Posto* p=&g_posto[k];
            if(!p->ativo) continue;
            if(!Ret_Toca(t->x,t->y,4,10,p->x,p->y,p->w,p->h)) continue;
            p->ativo=false;
            t->vida=0;
            score+=PTS_POSTO;
            int psy=Mundo_Para_Ecran(p->y);
            Spawn_Parts(RIO_OX+p->x+p->w*0.5f,psy+p->h*0.5f,0x40C0E0,18);
            Tocar(S_EXPLO_GRANDE,1);
            shake=4;
            Msg("POSTO DESTRUIDO");
            break;
        }
        if(t->vida<=0) continue;

        /* pontes */
        for(int k=0;k<MAX_PONTES;k++){
            Ponte* b=&g_ponte[k];
            if(!b->ativa) continue;
            float bx=(float)(b->c0*TILE);
            int bw=(b->c1-b->c0+1)*TILE;
            if(!Ret_Toca(t->x,t->y,4,10,bx,b->y,bw,TILE)) continue;
            b->vida -= t->teleg?2:1;
            t->vida=0;
            int bsy=Mundo_Para_Ecran(b->y);
            Spawn_Parts(RIO_OX+t->x,bsy+TILE/2,0xC0C0C8,8);
            if(b->vida<=0){
                b->ativa=false;
                pontes_destruidas++;
                score+=PTS_PONTE;
                Spawn_Parts(RIO_OX+bx+bw*0.5f,bsy+TILE/2,0xFFD040,30);
                Tocar(S_PONTE,2);
                shake=8; flash=4;
                Msg("PONTE DESTRUIDA!");
            } else {
                Tocar(S_EXPLOSAO,0);
                shake=2;
            }
            break;
        }
    }

    /* ---- tiros dos inimigos ---- */
    for(int i=0;i<MAX_TIROS_E;i++){
        TiroE* t=&g_tiroe[i];
        if(t->vida<=0) continue;
        t->vida--;
        t->x+=t->vx;
        t->y+=t->vy;
        int sy=Mundo_Para_Ecran(t->y);
        if(sy>GY+GH+20 || sy<GY-40){ t->vida=0; continue; }
        if(Ret_Solido(t->x,t->y,5,5)){ t->vida=0; continue; }
        if(g_p.vivo && morte_timer==0 &&
           Ret_Toca(t->x,t->y,5,5,g_p.x,py_mundo,g_p.w,g_p.h)){
            t->vida=0;
            Machucar(DANO_TIRO);
        }
    }
}

/* ============================================================================
   [14c] INIMIGOS
============================================================================ */

static void Update_Inimigos(void){
    float py_mundo=(Linha_Fundo()*TILE)-(float)(GH-AVIAO_Y);
    float dif=Dif_Inim();
    float cool_mul=Dif_TiroCool();

    for(int i=0;i<MAX_INIM;i++){
        Inimigo* e=&g_inim[i];
        if(!e->ativo) continue;

        int sy=Mundo_Para_Ecran(e->y);
        if(sy<GY-140 || sy>GY+GH+140) continue;

        const TipoInim* T=&g_inim_t[e->tipo];
        e->anim++;
        e->timer++;
        if(e->tiro_cool>0) e->tiro_cool--;
        if(e->rajada_cool>0) e->rajada_cool--;

        float vel=T->vel*dif;

        switch(T->move){
        case 1: {
            e->vx=e->dir*vel;
            float nx=e->x+e->vx;
            int r=(int)(e->y/TILE);
            int c0,c1;
            Limites_Rio(r,&c0,&c1);
            float lim_e=(float)(c0*TILE);
            float lim_d=(float)((c1+1)*TILE-T->w);
            if(T->terra){
                lim_e=0;
                lim_d=(float)(RIO_COLS*TILE-T->w);
                if(!Ret_Solido(nx,e->y,T->w,T->h)){
                    e->dir=-e->dir;
                    break;
                }
            }
            if(nx<lim_e){ nx=lim_e; e->dir=1; }
            if(nx>lim_d){ nx=lim_d; e->dir=-1; }
            e->x=nx;
            break; }
        case 2:
            e->vy=vel;
            e->y+=e->vy;
            e->x+=msin((float)e->anim*0.04f)*1.2f;
            break;
        case 3:
            e->vx=e->dir*vel;
            e->x+=e->vx;
            e->y+=msin((float)e->anim*0.06f)*0.8f;
            break;
        default:
            break;
        }

        /* [v3] MENOS TIROS: cooldown maior, alcance menor, rajada curta */
        if(T->atira && e->y<py_mundo-16){
            float dx=fabsf_((e->x+T->w*0.5f)-(g_p.x+g_p.w*0.5f));
            float alcance=(float)TIRO_E_ALCANCE*0.72f;
            if(dx<TILE*alcance){
                if(e->rajada_resta>0){
                    if(e->rajada_cool==0){
                        Inimigo_Atira(e);
                        e->rajada_resta--;
                        e->rajada_cool=10;
                    }
                } else if(e->tiro_cool==0){
                    e->rajada_resta=T->rajada;
                    e->rajada_cool=0;
                    e->tiro_cool=(int)((float)(TIRO_E_COOL_MIN+
                                     rand_int(TIRO_E_COOL_VAR))*cool_mul*2.0f);
                    if(e->tiro_cool<50) e->tiro_cool=50;
                }
            }
        }

        /* colisao com o aviao */
        if(g_p.vivo && morte_timer==0 &&
           Ret_Toca(e->x,e->y,T->w,T->h,g_p.x,py_mundo,g_p.w,g_p.h)){
            Machucar(DANO_INIMIGO);
            e->ativo=false;
            Spawn_Parts(RIO_OX+e->x+T->w*0.5f,sy+T->h*0.5f,0xFF6030,16);
            Tocar(S_EXPLOSAO,1);
        }
    }
}

/* rochas: obstaculos que magoam ao bater */
static void Update_Rochas(void){
    float py_mundo=(Linha_Fundo()*TILE)-(float)(GH-AVIAO_Y);
    for(int i=0;i<MAX_ROCHAS;i++){
        Rocha* rc=&g_rocha[i];
        if(!rc->ativa) continue;
        rc->anim++;
        int sy=Mundo_Para_Ecran(rc->y);
        if(sy<GY-60 || sy>GY+GH+60) continue;
        /* troncos derivam devagar */
        if(rc->tipo==1){
            rc->x += msin((float)rc->anim*0.02f)*0.4f;
        }
        if(g_p.vivo && morte_timer==0 &&
           Ret_Toca(g_p.x,py_mundo,g_p.w,g_p.h,rc->x,rc->y,rc->w,rc->h)){
            Machucar(DANO_ROCHA);
            Spawn_Parts(RIO_OX+rc->x+rc->w*0.5f,sy+rc->h*0.5f,0xA09080,10);
        }
    }
}

/* ============================================================================
   [14d] BONUS
============================================================================ */

static void Update_Bonus(void){
    float py_mundo=(Linha_Fundo()*TILE)-(float)(GH-AVIAO_Y);

    for(int i=0;i<MAX_BONUS;i++){
        Bonus* b=&g_bonus[i];
        if(!b->ativo) continue;
        b->anim++;

        int sy=Mundo_Para_Ecran(b->y);
        if(sy<GY-60 || sy>GY+GH+60) continue;

        if(!Ret_Toca(b->x,b->y,20,20,g_p.x,py_mundo,g_p.w,g_p.h)) continue;

        b->ativo=false;
        score+=PTS_BONUS;
        Spawn_Parts(RIO_OX+b->x+10,sy+10,g_bonus_cor[b->tipo],16);

        switch(b->tipo){
        case B_VIDA:
            vida+=30;
            if(vida>VIDA_MAX) vida=VIDA_MAX;
            Msg("VIDA +30");
            Tocar(S_BONUS,2);
            break;
        case B_COMB:
            comb=COMB_MAX;
            comb_baixo=false;
            Msg("TANQUE CHEIO!");
            Tocar(S_ABASTECE,2);
            break;
        case B_ESCUDO:
            g_p.escudo=600;
            Msg("ESCUDO ACTIVO!");
            Tocar(S_BONUS,2);
            break;
        case B_TIRO_DUPLO:
            g_p.duplo=720;
            if(g_p.tiro_nivel<2){
                g_p.tiro_nivel=2;
                Msg("TIRO DUPLO!");
            } else {
                g_p.tiro_nivel=3;
                Msg("TIRO TRIPLO!");
            }
            Tocar(S_BONUS,2);
            break;
        case B_TELEG:
            g_p.teleg_municao+=5;
            if(g_p.teleg_municao>15) g_p.teleg_municao=15;
            Msg("MISSEIS +5 — TECLA G");
            Tocar(S_BONUS,2);
            break;
        default:
            score+=500;
            Msg("PONTOS EXTRA!");
            Tocar(S_COMBO,2);
            break;
        }
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    }
}

/* ============================================================================
   [14e] CELEBRACAO FINAL
============================================================================ */

static void Explodir_FogoArt(float cx,float cy){
    static const uint32_t cores[8]={
        0xFF4060,0xFFD040,0x40E080,0x40A0FF,
        0xE060FF,0xFF8030,0x60FFE0,0xFFFF80
    };
    uint32_t cor=cores[rand_int(8)];
    int n=18+rand_int(12);
    for(int k=0;k<n;k++)
        for(int i=0;i<RR_MAX_FOGO_ART;i++){
            if(g_fart[i].vida>0) continue;
            float ang=(float)k*(2.0f*M_PI_F/(float)n)+frand()*0.2f;
            float spd=1.6f+frand()*2.8f;
            g_fart[i].x=cx; g_fart[i].y=cy;
            g_fart[i].dx=mcos(ang)*spd;
            g_fart[i].dy=msin(ang)*spd;
            g_fart[i].maxvida=34+rand_int(22);
            g_fart[i].vida=g_fart[i].maxvida;
            g_fart[i].cor=(k%4==0)?0xFFFFFF:cor;
            break;
        }
    Tocar(S_FOGO_ART,1);
}

static void Iniciar_Celebracao(void){
    if(!cfg_final_rico) return;
    celebrando=true;
    celeb_timer=0; prox_fogo=0;
    for(int i=0;i<RR_MAX_FOGO_ART;i++) g_fart[i].vida=0;
    static const uint32_t cc[10]={
        0xFF4060,0xFFD040,0x40E080,0x40A0FF,0xE060FF,
        0xFF8030,0x60FFE0,0xFFFF80,0xFF80C0,0x80FF80
    };
    for(int i=0;i<RR_MAX_CONFETE;i++){
        g_conf[i].x=GX+frand()*GW;
        g_conf[i].y=GY-frand()*GH;
        g_conf[i].vy=1.0f+frand()*2.0f;
        g_conf[i].vx=(frand()-0.5f)*0.8f;
        g_conf[i].fase=rand_int(240);
        g_conf[i].tam=2+rand_int(3);
        g_conf[i].cor=cc[rand_int(10)];
    }
    Explodir_FogoArt(GX+GW*0.5f,GY+GH*0.32f);
    Explodir_FogoArt(GX+GW*0.25f,GY+GH*0.42f);
    Explodir_FogoArt(GX+GW*0.75f,GY+GH*0.42f);
    Tocar(S_CAMPEAO,2);
}

static void Parar_Celebracao(void){
    celebrando=false;
    for(int i=0;i<RR_MAX_FOGO_ART;i++) g_fart[i].vida=0;
}

static void Update_Celebracao(void){
    if(!celebrando) return;
    celeb_timer++;
    prox_fogo--;
    if(prox_fogo<=0){
        Explodir_FogoArt(GX+60.0f+frand()*(GW-120.0f),
                         GY+50.0f+frand()*(GH*0.55f));
        if(rand_int(100)<45)
            Explodir_FogoArt(GX+60.0f+frand()*(GW-120.0f),
                             GY+50.0f+frand()*(GH*0.55f));
        prox_fogo=18+rand_int(16);
    }
    for(int i=0;i<RR_MAX_FOGO_ART;i++){
        FogoArt* f=&g_fart[i];
        if(f->vida<=0) continue;
        f->x+=f->dx; f->y+=f->dy;
        f->dy+=0.09f;
        f->dx*=0.975f; f->dy*=0.975f;
        f->vida--;
    }
    for(int i=0;i<RR_MAX_CONFETE;i++){
        Confete* c=&g_conf[i];
        c->fase++;
        if(c->fase>=240) c->fase=0;
        c->y+=c->vy;
        c->x+=c->vx+msin((float)c->fase*0.06f)*0.7f;
        if(c->y>GY+GH){ c->y=GY-8.0f; c->x=GX+frand()*GW; }
        if(c->x<GX-6.0f) c->x=GX+GW+4.0f;
        if(c->x>GX+GW+6.0f) c->x=GX-4.0f;
    }
}

/* ============================================================================
   [15] MOVIMENTO DO AVIAO E UPDATE GERAL
============================================================================ */

static void Mover_Aviao(void){
    float alvo=0;
    if(k_esq) alvo-=1;
    if(k_dir) alvo+=1;

    float vmax=(k_corre?(float)CFG_VEL_LAT_MAX:(float)CFG_DEF_VEL_LAT)/100.0f;

    if(alvo!=0){
        g_p.vx+=alvo*CFG_LAT_ACEL;
        if(g_p.vx> vmax) g_p.vx= vmax;
        if(g_p.vx<-vmax) g_p.vx=-vmax;
        g_p.face=(alvo>0)?1:-1;
        g_p.anim++;
    } else {
        if(g_p.vx>0){ g_p.vx-=CFG_LAT_ATRITO; if(g_p.vx<0) g_p.vx=0; }
        if(g_p.vx<0){ g_p.vx+=CFG_LAT_ATRITO; if(g_p.vx>0) g_p.vx=0; }
        if(fabsf_(g_p.vx)<0.3f) g_p.face=0;
    }

    float nx=g_p.x+g_p.vx;
    if(nx<0){ nx=0; g_p.vx=0; }
    float max_x=(float)(RIO_COLS*TILE-g_p.w);
    if(nx>max_x){ nx=max_x; g_p.vx=0; }
    g_p.x=nx;

    float v_alvo=(float)CFG_DEF_VEL_CRUZ/100.0f;
    if(k_cima)  v_alvo=(float)CFG_VEL_MAX/100.0f;
    if(k_baixo) v_alvo=(float)CFG_VEL_MIN/100.0f;
    float dv=(float)CFG_VEL_ACEL/100.0f;
    if(vel_scroll<v_alvo){ vel_scroll+=dv; if(vel_scroll>v_alvo) vel_scroll=v_alvo; }
    if(vel_scroll>v_alvo){ vel_scroll-=dv; if(vel_scroll<v_alvo) vel_scroll=v_alvo; }
}

static void Checar_Margens(void){
    if(!g_p.vivo || morte_timer>0) return;
    float py_mundo=(Linha_Fundo()*TILE)-(float)(GH-AVIAO_Y);
    if(Ret_Solido(g_p.x+3,py_mundo+4,g_p.w-6,g_p.h-8)){
        Machucar(DANO_MARGEM);
        int r=(int)((py_mundo+g_p.h*0.5f)/TILE);
        int c0,c1;
        Limites_Rio(r,&c0,&c1);
        float centro=(float)((c0+c1+1)*TILE)/2.0f;
        float px=g_p.x+g_p.w*0.5f;
        g_p.vx += (px<centro)? 2.2f : -2.2f;
    }
}

static void Checar_Pontes(void){
    if(!g_p.vivo || morte_timer>0) return;
    float py_mundo=(Linha_Fundo()*TILE)-(float)(GH-AVIAO_Y);
    for(int k=0;k<MAX_PONTES;k++){
        Ponte* b=&g_ponte[k];
        if(!b->ativa) continue;
        float bx=(float)(b->c0*TILE);
        int bw=(b->c1-b->c0+1)*TILE;
        if(Ret_Toca(g_p.x,py_mundo,g_p.w,g_p.h,bx,b->y,bw,TILE)){
            Machucar(DANO_PONTE);
            scroll_y-=TILE*1.5f;
            if(scroll_y<0) scroll_y=0;
            Msg("DESTROI A PONTE!");
            break;
        }
    }
}

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.20f; p->dx*=0.98f;
        p->vida--;
    }
}

static void Checar_Fim_Fase(void){
    bool todas=true;
    for(int k=0;k<MAX_PONTES;k++)
        if(g_ponte[k].ativa){ todas=false; break; }

    float percorrido=scroll_y/(float)((RIO_ROWS-8)*TILE);
    if(!todas || percorrido<1.0f) return;

    fase_limpa=true;
    int bonus_comb=comb*PTS_COMB_EXTRA;
    score+=PTS_FASE+bonus_comb;
    fim_timer=FIM_FRAMES;

    if(fase_atual>=NUM_FASES-1){
        jogo_vencido=true;
        Iniciar_Celebracao();
        Msg("CAMPEAO DAS 8 FASES! ESPACO PARA JOGAR OUTRA VEZ");
    } else {
        jogo_vencido=false;
        Tocar(S_FASE,2);
        Msg("FASE CONCLUIDA!");
    }
    if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
}

static void Iniciar_Fase(int f){
    if(f<0) f=0;
    if(f>=NUM_FASES) f=NUM_FASES-1;
    fase_atual=f;
    pontes_destruidas=0;
    fase_limpa=false;
    Montar_Fase(f);
    Init_Atmosfera(f);
    Gerar_Musica(f);

    scroll_y=0; scroll_iy=0;
    vel_scroll=(float)CFG_DEF_VEL_CRUZ/100.0f;
    g_p.x=(float)(RIO_COLS*TILE/2-14);
    g_p.vx=0;
    g_p.w=28; g_p.h=32;
    g_p.face=0;
    g_p.invenc=90;
    g_p.tiro_cool=0;
    g_p.escudo=0;
    g_p.duplo=0;
    g_p.teleg_municao=3;
    g_p.teleg_cool=0;
    g_p.vivo=true;
    vida=VIDA_MAX;
    comb=COMB_MAX;
    comb_cont=0;
    comb_baixo=false;
    morte_timer=0;
    countdown=COUNT_FRAMES; count_num=3; count_vai_timer=0;
    Tocar(S_BIP,2);
}

static void Novo_Jogo(void){
    fase_atual=cfg_fase_ini-1;
    if(fase_atual<0) fase_atual=0;
    if(fase_atual>=NUM_FASES) fase_atual=NUM_FASES-1;
    tentativas=cfg_tent_ini;
    score=0;
    game_over=false;
    jogo_vencido=false;
    fase_limpa=false;
    pausado=false;
    Parar_Celebracao();
    Iniciar_Fase(fase_atual);
    Msg("BOA SORTE, PILOTO!");
}

static void Update_Game(void){
    tick++;
    Audio_Tick();

    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    if(count_vai_timer>0) count_vai_timer--;

    Update_Parts();
    Update_Atmosfera();
    Update_Celebracao();

    if(game_over||pausado) return;

    if(fase_limpa){
        if(fim_timer>0){
            fim_timer--;
            if(fim_timer==0 && !jogo_vencido && fase_atual<NUM_FASES-1){
                Iniciar_Fase(fase_atual+1);
                return;
            }
        }
        scroll_y+=1.4f;
        scroll_iy=(int)(scroll_y+0.5f);
        return;
    }

    if(morte_timer>0){
        morte_timer--;
        if(morte_timer==0) Apos_Morte();
        return;
    }

    if(countdown>0){
        countdown--;
        if(countdown==0){
            count_num--;
            if(count_num>0){
                countdown=COUNT_FRAMES;
                Tocar(S_BIP,2);
            } else {
                count_vai_timer=36;
                Tocar(S_INICIO,2);
                Msg("VAI!");
            }
        }
        return;
    }

    if(g_p.invenc>0) g_p.invenc--;
    if(g_p.escudo>0) g_p.escudo--;
    if(g_p.duplo>0){
        g_p.duplo--;
        if(g_p.duplo==0) g_p.tiro_nivel=1;   /* [v3] fim do duplo/triplo */
    }

    Mover_Aviao();

    scroll_y+=vel_scroll;
    float max_scroll=(float)((RIO_ROWS-6)*TILE);
    if(scroll_y>max_scroll) scroll_y=max_scroll;
    scroll_iy=(int)(scroll_y+0.5f);

    /* [v2] recicla o que passou e gera novos a frente */
    Reciclar_Entidades();
    Spawn_Continuo();

    Update_Combustivel();
    Update_Tiros();
    Update_Inimigos();
    Update_Rochas();
    Update_Postos();
    Update_Bonus();
    Checar_Margens();
    Checar_Pontes();
    Checar_Fim_Fase();
}
/* ============================================================================
   [16] SPRITES — AVIAO, INIMIGOS, ROCHAS, POSTOS, PONTES, BONUS
============================================================================ */

static void Draw_Aviao(int px,int py){
    if(g_p.invenc>0 && (tick/3)%2==0) return;

    uint32_t corpo=Av_Corpo(), asa=Av_Asa(), det=Av_Detalhe();
    int inc=g_p.face;
    int w=g_p.w, h=g_p.h;

    /* sombra na agua */
    ArenaRect(px+4,py+h+3,w-8,2,
              Mistura(0x000000,g_temas[fase_atual].agua_base,55));

    /* fuselagem */
    ArenaRect(px+w/2-3,py+2,6,h-6,corpo);
    ArenaRect(px+w/2-2,py,4,4,det);
    ArenaRect(px+w/2-3,py+2,2,h-6,Shade(corpo,35));

    /* asas inclinam conforme o movimento lateral */
    int ay=py+12;
    if(inc<0){
        ArenaRect(px-2,ay+2,12,5,asa);
        ArenaRect(px+w-8,ay,10,5,Shade(asa,-25));
    } else if(inc>0){
        ArenaRect(px-2,ay,10,5,Shade(asa,-25));
        ArenaRect(px+w-10,ay+2,12,5,asa);
    } else {
        ArenaRect(px-2,ay,12,5,asa);
        ArenaRect(px+w-10,ay,12,5,asa);
    }
    ArenaRect(px-2,ay,12,1,Shade(asa,40));
    ArenaRect(px+w-10,ay,12,1,Shade(asa,40));

    /* cauda */
    ArenaRect(px+w/2-7,py+h-8,14,4,asa);
    ArenaRect(px+w/2-1,py+h-12,2,6,Shade(corpo,-30));

    /* cabina */
    ArenaRect(px+w/2-2,py+7,4,5,0x60C8F0);
    ArenaRect(px+w/2-2,py+7,4,2,0xC0F0FF);

    /* chama do motor: maior quando mais rapido */
    {
        int f=(tick/3)%3;
        int alt=4+f*2+(int)(vel_scroll*1.2f);
        uint32_t fc=(f==0)?0xFFE080:(f==1)?0xFFA030:0xFF6020;
        ArenaRect(px+w/2-2,py+h-4,4,alt,fc);
        ArenaRect(px+w/2-1,py+h-4,2,alt-2,0xFFFFC0);
    }

    /* escudo activo */
    if(g_p.escudo>0){
        bool pisca=(g_p.escudo<120 && (tick/4)%2==0);
        if(!pisca){
            uint32_t ec=(tick/6)%2?0x80C0FF:0xC0E0FF;
            Borda(px-4,py-4,w+8,h+8,ec);
            Borda(px-5,py-5,w+10,h+10,Mistura(ec,0x000000,45));
        }
    }

    /* [v2] indicador de missil pronto */
    if(g_p.teleg_municao>0 && (tick/20)%2==0){
        ArenaRect(px+w/2-1,py-6,2,4,0x40FF90);
    }
}

static void Draw_Inimigo(Inimigo* e,int px,int py){
    const TipoInim* T=&g_inim_t[e->tipo];
    int w=T->w,h=T->h;
    int bal=(e->anim/8)%2;

    switch(e->tipo){

    case I_NAVIO: {
        ArenaRect(px+2,py+8,w-4,h-8,0x607080);
        ArenaRect(px,py+10,w,h-12,0x50606E);
        ArenaRect(px+2,py+8,w-4,2,0x8898A8);
        ArenaRect(px+w/2-8,py+2,16,7,0x909CA8);
        ArenaRect(px+w/2-6,py+3,4,3,0x405060);
        ArenaRect(px+w/2+2,py+3,4,3,0x405060);
        ArenaRect(px+w/2-2,py-3,4,6,0xC04030);
        int ox=(e->dir>0)?px+w-4:px;
        ArenaRect(ox,py+h-3,4,2,0xA8D8E8);
        break; }

    case I_HELI: {
        ArenaRect(px+6,py+5,w-14,h-8,0x4C7C40);
        ArenaRect(px+8,py+4,w-18,h-6,0x5C9450);
        ArenaRect(px+(e->dir>0?w-12:4),py+6,8,5,0x88D0F0);
        ArenaRect(px+(e->dir>0?0:w-10),py+7,10,3,0x3C6030);
        ArenaRect(px+(e->dir>0?0:w-3),py+4,3,7,0x4C7C40);
        int f=(e->anim/2)%4;
        int rw=(f==0)?w+8:((f==2)?10:w);
        ArenaRect(px+w/2-rw/2,py+1,rw,2,0xD0D8E0);
        ArenaRect(px+w/2-1,py+2,2,4,0x606870);
        ArenaRect(px+7,py+h-3,w-16,2,0x404850);
        break; }

    case I_AVIAO: {
        ArenaRect(px+w/2-3,py+2,6,h-4,0xC04040);
        ArenaRect(px+w/2-2,py+h-4,4,4,0xFFD040);
        ArenaRect(px+1,py+5,w-2,4,0xE0E0E8);
        ArenaRect(px+1,py+5,w-2,1,0xFFFFFF);
        ArenaRect(px+w/2-6,py+1,12,3,0xA03030);
        ArenaRect(px+w/2-2,py+8,4,4,0x60C8F0);
        break; }

    case I_JIPE: {
        ArenaRect(px+2,py+5,w-4,h-8,0x6C7848);
        ArenaRect(px+3,py+3,w-6,4,0x808C58);
        ArenaRect(px+(e->dir>0?w-9:3),py+4,6,4,0x90D8F0);
        ArenaRect(px+w/2-1,py,2,5,0x404850);
        ArenaRect(px+2,py+h-4,5,4,0x282C30);
        ArenaRect(px+w-7,py+h-4,5,4,0x282C30);
        if(bal){
            ArenaRect(px+3,py+h-3,3,2,0x505860);
            ArenaRect(px+w-6,py+h-3,3,2,0x505860);
        }
        break; }

    case I_TORRE: {
        ArenaRect(px+1,py+h-8,w-2,8,0x707880);
        ArenaRect(px+1,py+h-8,w-2,2,0x909AA0);
        ArenaRect(px+4,py+4,w-8,h-10,0x586068);
        ArenaRect(px+5,py+3,w-10,4,0x788088);
        int dx=(int)((g_p.x+g_p.w*0.5f)-(e->x+w*0.5f));
        int bx=(dx>0)?px+w-4:px;
        ArenaRect(bx,py+7,4,3,0x303840);
        if((tick/12)%2==0) ArenaRect(px+w/2-1,py+1,3,3,0xFF4040);
        break; }
    }
}

/* [v2] rochas, troncos e blocos de gelo */
static void Draw_Rocha(Rocha* rc,int px,int py){
    int w=rc->w,h=rc->h;
    unsigned hh=hash2((uint32_t)(rc->x),(uint32_t)(rc->y),0x99u);

    /* espuma a volta */
    ArenaRect(px-2,py+h-3,w+4,3,
              Mistura(g_temas[fase_atual].agua_reflexo,
                      g_temas[fase_atual].agua_base,45));

    if(rc->tipo==0){          /* rocha */
        ArenaRect(px+2,py+4,w-4,h-4,0x6C6458);
        ArenaRect(px,py+8,w,h-10,0x585048);
        ArenaRect(px+3,py+3,w-6,4,0x888074);
        ArenaRect(px+5,py+9,6,5,0x484038);
        ArenaRect(px+w-11,py+12,5,4,0x484038);
        if(g_temas[fase_atual].cume_nevado)
            ArenaRect(px+3,py+3,w-6,2,0xF0F8FF);
    }
    else if(rc->tipo==1){     /* tronco a derivar */
        ArenaRect(px,py+3,w,h-6,0x6C4828);
        ArenaRect(px,py+3,w,3,0x8C6038);
        ArenaRect(px,py+h-5,w,2,0x4C3018);
        for(int k=0;k<3;k++){
            int ox=4+k*10;
            ArenaRect(px+ox,py+5,2,h-10,0x5C3C20);
        }
        /* aneis nas pontas */
        ArenaRect(px+1,py+5,3,h-10,0x8C6848);
        ArenaRect(px+w-4,py+5,3,h-10,0x8C6848);
        /* musgo */
        if((hh&3)==0) ArenaRect(px+8,py+2,8,2,0x4C7838);
    }
    else {                    /* bloco de gelo */
        ArenaRect(px+1,py+2,w-2,h-4,0xA8D8F0);
        ArenaRect(px+2,py+1,w-4,h-2,0xC8E8FF);
        ArenaRect(px+3,py+3,w-8,4,0xF0FFFF);
        ArenaRect(px+5,py+9,5,6,0x88B8D8);
        ArenaRect(px+w-10,py+11,4,5,0x88B8D8);
        Borda(px+1,py+2,w-2,h-4,0xE0F4FF);
    }

    /* barra de resistencia se ja foi atingida */
    int vmax=(rc->tipo==2)?1:2;
    if(rc->vida<vmax){
        ArenaRect(px,py-3,w,2,0x301818);
        ArenaRect(px,py-3,(w*rc->vida)/vmax,2,0xFF8040);
    }
}

static void Draw_Posto(Posto* p,int px,int py){
    int w=p->w,h=p->h;
    ArenaRect(px,py+h-6,w,6,0x606870);
    ArenaRect(px,py+h-6,w,2,0x808890);
    ArenaRect(px+3,py+4,w-6,h-10,0xD04030);
    ArenaRect(px+3,py+4,w-6,3,0xF06050);
    ArenaRect(px+5,py+8,w-10,h-18,0xA02820);
    /* letra F */
    ArenaRect(px+w/2-4,py+11,3,12,0xFFFFFF);
    ArenaRect(px+w/2-4,py+11,8,3,0xFFFFFF);
    ArenaRect(px+w/2-4,py+16,6,3,0xFFFFFF);
    int f=(p->anim/10)%3;
    ArenaRect(px+w-4,py+10+f,3,8,0x404850);
    if(comb<COMB_MAX){
        float lf=Linha_Fundo()*TILE-(float)(GH-AVIAO_Y);
        if(Ret_Toca(g_p.x,lf,g_p.w,g_p.h,p->x,p->y,w,h)){
            if((tick/4)%2==0) Borda(px-2,py-2,w+4,h+4,0x40E0FF);
        }
    }
}

static void Draw_Ponte(Ponte* b,int py){
    int x0=RIO_OX+b->c0*TILE;
    int larg=(b->c1-b->c0+1)*TILE;
    ArenaRect(x0,py+6,larg,TILE-12,0x8C7050);
    ArenaRect(x0,py+6,larg,3,0xAC9070);
    ArenaRect(x0,py+TILE-8,larg,2,0x5C4830);
    for(int k=0;k<larg;k+=16)
        ArenaRect(x0+k,py+6,2,TILE-12,0x6C5840);
    ArenaRect(x0-4,py+2,6,TILE-4,0x707880);
    ArenaRect(x0+larg-2,py+2,6,TILE-4,0x707880);
    int vmax=3+fase_atual/2;
    int pct=b->vida*100/(vmax>0?vmax:1);
    if(pct>100) pct=100;
    ArenaRect(x0,py+1,larg,2,0x301818);
    ArenaRect(x0,py+1,(larg*pct)/100,2,
              pct>60?0x40E060:(pct>30?0xFFC040:0xFF4040));
}

static void Draw_Bonus(Bonus* b,int px,int py){
    uint32_t cor=g_bonus_cor[b->tipo];
    int pulso=(b->anim/8)%3;
    int ex=pulso;

    ArenaRect(px+2,py+2,16,16,Mistura(cor,0x000000,45));
    ArenaRect(px+3,py+3,14,14,cor);
    Borda(px+1-ex,py+1-ex,18+ex*2,18+ex*2,Shade(cor,50));

    switch(b->tipo){
    case B_VIDA:
        ArenaRect(px+5,py+6,4,3,0xFFFFFF);
        ArenaRect(px+11,py+6,4,3,0xFFFFFF);
        ArenaRect(px+5,py+8,10,3,0xFFFFFF);
        ArenaRect(px+7,py+11,6,2,0xFFFFFF);
        ArenaRect(px+9,py+13,2,2,0xFFFFFF);
        break;
    case B_COMB:
        ArenaRect(px+9,py+4,2,4,0xFFFFFF);
        ArenaRect(px+7,py+7,6,7,0xFFFFFF);
        ArenaRect(px+8,py+13,4,2,0xFFFFFF);
        break;
    case B_ESCUDO:
        ArenaRect(px+6,py+5,8,7,0xFFFFFF);
        ArenaRect(px+7,py+12,6,2,0xFFFFFF);
        ArenaRect(px+9,py+14,2,2,0xFFFFFF);
        break;
    case B_TIRO_DUPLO:
        ArenaRect(px+6,py+5,2,10,0xFFFFFF);
        ArenaRect(px+12,py+5,2,10,0xFFFFFF);
        ArenaRect(px+5,py+4,4,2,0xFFFFFF);
        ArenaRect(px+11,py+4,4,2,0xFFFFFF);
        break;
    case B_TELEG:      /* [v2] missil com aletas */
        ArenaRect(px+9,py+4,3,11,0xFFFFFF);
        ArenaRect(px+9,py+3,3,2,0xE0FFE0);
        ArenaRect(px+6,py+12,3,4,0xFFFFFF);
        ArenaRect(px+12,py+12,3,4,0xFFFFFF);
        ArenaRect(px+10,py+15,1,3,0xC0FFC0);
        break;
    default:
        ArenaRect(px+9,py+4,2,12,0xFFFFFF);
        ArenaRect(px+4,py+9,12,2,0xFFFFFF);
        ArenaRect(px+6,py+6,8,8,Mistura(cor,0xFFFFFF,60));
        break;
    }
}

static void Draw_Ave(int bx,int by,int tam,uint32_t cor,float fase){
    if(bx<GX-20||bx>GX+GW+20) return;
    int flap=(int)(msin(fase)*3.0f);
    for(int k=0;k<tam;k++){
        int px=bx-k, py=by-(k*flap)/(tam>0?tam:1);
        ArenaRect(px,py,2,1,cor);
    }
    for(int k=0;k<tam;k++){
        int px=bx+k, py=by-(k*flap)/(tam>0?tam:1);
        ArenaRect(px,py,2,1,cor);
    }
    ArenaRect(bx,by,2,2,cor);
}

/* ============================================================================
   [17] RENDER — CEU E VEGETACAO DAS MARGENS
============================================================================ */

static void Draw_Nuvem(int bx,int by,int w,uint32_t cor,uint32_t sombra,int tipo){
    if(bx+w<GX||bx>GX+GW) return;
    int h=w*30/100; if(h<5)h=5;
    #define NB(x,y,ww,hh,c) ArenaRect((x),(y),(ww),(hh),(c))
    if(tipo==0){
        NB(bx,by+h*55/100,w,h*45/100,cor);
        NB(bx+w*12/100,by+h*25/100,w*32/100,h*45/100,cor);
        NB(bx+w*48/100,by,w*36/100,h*70/100,cor);
        NB(bx+w*6/100,by+h*88/100,w*88/100,h*14/100,sombra);
    } else if(tipo==1){
        NB(bx,by+h*50/100,w,h*50/100,cor);
        NB(bx+w*8/100,by+h*20/100,w*24/100,h*45/100,cor);
        NB(bx+w*36/100,by,w*28/100,h*65/100,cor);
        NB(bx+w*66/100,by+h*22/100,w*26/100,h*45/100,cor);
        NB(bx+w*5/100,by+h*90/100,w*90/100,h*12/100,sombra);
    } else {
        NB(bx,by+h*45/100,w,h*55/100,cor);
        NB(bx+w*22/100,by,w*52/100,h*65/100,cor);
        NB(bx+w*10/100,by+h*88/100,w*80/100,h*14/100,sombra);
    }
    #undef NB
}

static void Draw_Ceu(void){
    const TemaFase* T=&g_temas[fase_atual];
    int ct=T->ceu_tipo;

    for(int i=0;i<10;i++){
        int fh=GH/10, fy=GY+i*fh;
        if(i==9) fh=GH-9*(GH/10);
        graphics_fill_rect(GX,fy,GW,fh,Mistura(T->ceu_topo,T->ceu_base,i*100/9));
    }
    if(!cfg_atmosfera) return;

    if(ct==CEU_NOITE){
        for(int i=0;i<g_n_est;i++){
            int b=g_est[i].brilho+
                  (int)(msin((float)g_est[i].fase*2.0f*M_PI_F/240.0f)*35.0f);
            if(b<20)b=20; if(b>100)b=100;
            uint32_t ec=Mistura(0x101828,0xFFFFFF,b);
            int px=GX+(int)g_est[i].x, py=GY+(int)g_est[i].y;
            if(px<GX||px>=GX+GW||py<GY||py>=GY+GH) continue;
            int sz=(b>75)?2:1;
            ArenaRect(px,py,sz,sz,ec);
        }
        int cx=GX+GW*80/100, cy=GY+52, raio=18;
        for(int yy=-raio;yy<=raio;yy++){
            int dy=yy<0?-yy:yy;
            int hw=raio-(dy*dy*raio)/(raio*raio);
            if(hw<1) continue;
            ArenaRect(cx-hw,cy+yy,hw*2,1,0xE8E8DC);
        }
        ArenaRect(cx-5,cy-4,6,5,0xC8C8BC);
        ArenaRect(cx+3,cy+3,5,4,0xD0D0C4);
    }

    if(ct==CEU_SOL||ct==CEU_POEIRA||ct==CEU_TROPICAL||ct==CEU_DIA){
        int cx=GX+GW*(ct==CEU_POEIRA?26:76)/100;
        int cy=GY+(ct==CEU_POEIRA?96:52);
        int raio=(ct==CEU_POEIRA)?22:24;
        uint32_t nuc=(ct==CEU_POEIRA)?0xFFC878:0xFFF4C0;
        uint32_t halo=(ct==CEU_POEIRA)?0xE07838:0xFFD060;
        for(int k=3;k>=1;k--){
            int rr=raio+k*raio/3;
            uint32_t hc=Mistura(halo,nuc,12+(3-k)*12);
            for(int yy=-rr;yy<=rr;yy++){
                int dy=yy<0?-yy:yy;
                int hw=rr-(dy*dy*rr)/(rr*rr);
                if(hw<1) continue;
                ArenaRect(cx-hw,cy+yy,hw*2,1,hc);
            }
        }
        for(int yy=-raio;yy<=raio;yy++){
            int dy=yy<0?-yy:yy;
            int hw=raio-(dy*dy*raio)/(raio*raio);
            if(hw<1) continue;
            ArenaRect(cx-hw,cy+yy,hw*2,1,nuc);
        }
    }

    if(g_relampago>0){
        uint32_t fc=(g_relampago%2)?0x6058A0:0x8880C8;
        graphics_fill_rect(GX,GY,GW,GH*45/100,Mistura(T->ceu_topo,fc,55));
        int rx=GX+GW*30/100+(tick*7)%200, ry=GY+10;
        for(int k=0;k<7;k++){
            int sy=ry+k*12;
            if(sy>=GY+GH*0.6f) break;
            int sx=rx+((k%2)?7:-7);
            ArenaRect(sx,sy,3,12,0xF0F0FF);
            rx=sx;
        }
    }

    for(int i=0;i<g_n_nuv;i++){
        uint32_t nc=Mistura(T->nuvem,T->ceu_base,30);
        if(ct==CEU_CHUVA) nc=Mistura(nc,0x100818,45);
        int w=(int)g_nuv[i].w;
        if(ct==CEU_SOL) w=w*7/10;
        Draw_Nuvem(GX+(int)g_nuv[i].x,GY+(int)g_nuv[i].y,
                   w,nc,Mistura(nc,T->ceu_base,45),g_nuv[i].tipo);
    }

    if(ct==CEU_DIA||ct==CEU_ALPINO||ct==CEU_TROPICAL){
        uint32_t ac=(ct==CEU_TROPICAL)?0xF8F8FF:0x28303C;
        for(int i=0;i<g_n_ave;i++){
            int bx=GX+(int)g_ave[i].x, by=GY+(int)g_ave[i].y;
            for(int k=0;k<g_ave[i].n;k++){
                int ox=(k%2==0)?(k/2+1)*9:-(k/2+1)*9;
                int oy=(k/2+1)*5;
                Draw_Ave(bx+ox,by+oy,g_ave[i].tam,ac,
                         g_ave[i].fase+(float)k*0.4f);
            }
            Draw_Ave(bx,by,g_ave[i].tam+1,ac,g_ave[i].fase);
        }
    }
}

/* vegetacao das margens: 0 arvore 1 cacto 2 pinheiro 3 palmeira 4 rocha */
static void Draw_Veg(int px,int py,int tipo,uint32_t cor,uint32_t esc,
                     int nevado,unsigned semente_h){
    int v=(int)(semente_h%5);
    switch(tipo){
    case 0:
        ArenaRect(px+9,py+8,5,14,0x584030);
        ArenaRect(px+9,py+8,2,14,0x785844);
        ArenaRect(px+2,py-4,20,10,esc);
        ArenaRect(px+4,py-9,16,8,cor);
        ArenaRect(px+7,py-12,10,5,Shade(cor,22));
        if(nevado) ArenaRect(px+4,py-9,16,3,0xF0F8FF);
        break;
    case 1:
        ArenaRect(px+9,py-6,6,28,cor);
        ArenaRect(px+10,py-6,2,26,Shade(cor,30));
        ArenaRect(px+3,py+4,6,4,cor);
        ArenaRect(px+3,py-2,4,8,esc);
        ArenaRect(px+15,py+2,6,4,cor);
        ArenaRect(px+17,py-4,4,8,esc);
        break;
    case 2:
        ArenaRect(px+10,py+12,5,10,0x503828);
        for(int k=0;k<4;k++){
            int w=6+k*5;
            int yy=py-10+k*6;
            ArenaRect(px+12-w/2,yy,w,6,(k%2==0)?esc:cor);
            if(nevado && k<2) ArenaRect(px+12-w/2,yy,w,2,0xE8F4FF);
        }
        break;
    case 3:
        for(int s=0;s<6;s++)
            ArenaRect(px+10+s/2,py+16-s*5,5,6,(s%2==0)?0x6E5640:0x886C52);
        ArenaRect(px+2,py-14,10,4,cor);
        ArenaRect(px+14,py-14,10,4,cor);
        ArenaRect(px+5,py-18,16,4,Shade(cor,25));
        ArenaRect(px+9,py-21,8,4,esc);
        break;
    default:
        ArenaRect(px+4,py+6+v,16,14-v,cor);
        ArenaRect(px+6,py+3+v,12,6,Shade(cor,20));
        ArenaRect(px+7,py+8+v,5,4,esc);
        if(nevado) ArenaRect(px+6,py+3+v,12,2,0xF0F8FF);
        break;
    }
}

static void Render_Precipitacao(void){
    if(!cfg_atmosfera) return;
    int ct=g_temas[fase_atual].ceu_tipo;

    if(ct==CEU_NEVE){
        for(int i=0;i<g_n_flo;i++){
            int px=GX+(int)g_flo[i].x, py=GY+(int)g_flo[i].y;
            if(px<GX||px>=GX+GW||py<GY||py>=GY+GH) continue;
            int t=g_flo[i].tam;
            uint32_t fc=(g_flo[i].cam==0)?0xC8D8E8:
                        (g_flo[i].cam==1)?0xE8F0F8:0xFFFFFF;
            ArenaRect(px,py,t,t,fc);
            if(t>=3){
                ArenaRect(px-1,py+1,1,1,fc);
                ArenaRect(px+t,py+1,1,1,fc);
            }
        }
    }
    else if(ct==CEU_CHUVA){
        for(int i=0;i<g_n_pin;i++){
            int px=GX+(int)g_pin[i].x, py=GY+(int)g_pin[i].y;
            for(int k=0;k<g_pin[i].comp;k++){
                int sx=px-k/3, sy=py+k;
                if(sx<GX||sx>=GX+GW||sy<GY||sy>=GY+GH) continue;
                ArenaRect(sx,sy,1,1,0xB8C8E8);
            }
        }
        for(int k=0;k<10;k++){
            int sx=GX+((tick*13+k*67)%GW);
            int sy=GY+GH-8-(k%4)*3;
            if((tick+k)%7<3) ArenaRect(sx,sy,2,1,0xC0CCE0);
        }
    }
}

/* ============================================================================
   [18] RENDER — CENARIO
============================================================================ */

static void Render_Cenario(void){
    const TemaFase* T=&g_temas[fase_atual];
    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    Draw_Ceu();

    float lf=Linha_Fundo();
    int r_bot=(int)lf+1;
    int r_top=r_bot-VIEW_ROWS-3;
    if(r_top<-2) r_top=-2;
    if(r_bot>RIO_ROWS+2) r_bot=RIO_ROWS+2;

    graphics_fill_rect(RIO_OX,GY,RIO_COLS*TILE,GH,T->agua_base);

    for(int r=r_bot;r>=r_top;r--){
        int py=Mundo_Para_Ecran((float)(r*TILE))+sy;
        if(py<GY-TILE||py>GY+GH) continue;

        for(int c=0;c<RIO_COLS;c++){
            int t=Cel(c,r);
            int px=RIO_OX+c*TILE+sx;
            unsigned h=hash2((uint32_t)c,(uint32_t)r,0x4321u);

            if(t==C_AGUA){
                ArenaRect(px,py,TILE,TILE,T->agua_base);
                int onda=(int)(msin((float)tick*0.05f+(float)c*0.6f
                                    +(float)r*0.2f)*2.0f);
                if(((h>>3)&7)==0)
                    ArenaRect(px+3,py+8+onda,TILE-6,2,T->agua_clara);
                if(((h>>6)&15)==0)
                    ArenaRect(px+6,py+16+onda,8,1,T->agua_reflexo);
                ArenaRect(px,py+TILE-2,TILE,2,T->agua_escura);
            }
            else {
                uint32_t base=T->terra_base;
                uint32_t clara=T->terra_clara;
                uint32_t escura=T->terra_escura;
                if(t==C_ILHA){
                    base=Shade(base,-18);
                    clara=Shade(clara,-18);
                }
                ArenaRect(px,py,TILE,TILE,base);
                ArenaRect(px,py,TILE,3,clara);
                ArenaRect(px,py+TILE-3,TILE,3,escura);
                for(int k=0;k<3;k++){
                    int ox=(int)((h>>(k*4))&0xF);
                    int oy=(int)((h>>(k*3+2))&0xF);
                    ArenaRect(px+3+ox,py+5+oy,3,2,Shade(base,-14));
                }
                if(Cel(c+1,r)==C_AGUA) ArenaRect(px+TILE-3,py,3,TILE,clara);
                if(Cel(c-1,r)==C_AGUA) ArenaRect(px,py,3,TILE,clara);
                if(T->ceu_tipo==CEU_NEVE)
                    ArenaRect(px,py,TILE,3,0xF4FAFF);

                if(t==C_TERRA && ((h>>9)&7)==0){
                    Draw_Veg(px,py,T->veg_tipo,T->veg_cor,T->veg_escuro,
                             T->cume_nevado,h>>12);
                }
            }
        }
    }

    /* ondas de superficie */
    for(int i=0;i<RR_MAX_ONDAS;i++){
        int oy=Mundo_Para_Ecran(g_onda[i].y)+sy;
        if(oy<GY-4||oy>GY+GH) continue;
        int ox=RIO_OX+g_onda[i].c0*TILE+sx;
        int larg=g_onda[i].larg*TILE;
        int f=g_onda[i].fase;
        int off=(int)(msin((float)f*2.0f*M_PI_F/240.0f)*3.0f);
        ArenaRect(ox+4,oy+10+off,larg-8,1,
                  Mistura(T->agua_reflexo,T->agua_base,40));
    }

    /* pontes */
    for(int k=0;k<MAX_PONTES;k++){
        Ponte* b=&g_ponte[k];
        if(!b->ativa) continue;
        int by=Mundo_Para_Ecran(b->y)+sy;
        if(by<GY-TILE||by>GY+GH) continue;
        Draw_Ponte(b,by);
    }

    /* rochas */
    for(int i=0;i<MAX_ROCHAS;i++){
        Rocha* rc=&g_rocha[i];
        if(!rc->ativa) continue;
        int ry=Mundo_Para_Ecran(rc->y)+sy;
        if(ry<GY-40||ry>GY+GH) continue;
        Draw_Rocha(rc,RIO_OX+(int)rc->x+sx,ry);
    }

    /* postos */
    for(int i=0;i<MAX_POSTOS;i++){
        Posto* p=&g_posto[i];
        if(!p->ativo) continue;
        int py=Mundo_Para_Ecran(p->y)+sy;
        if(py<GY-60||py>GY+GH) continue;
        Draw_Posto(p,RIO_OX+(int)p->x+sx,py);
    }

    /* bonus */
    for(int i=0;i<MAX_BONUS;i++){
        Bonus* b=&g_bonus[i];
        if(!b->ativo) continue;
        int py=Mundo_Para_Ecran(b->y)+sy;
        if(py<GY-30||py>GY+GH) continue;
        Draw_Bonus(b,RIO_OX+(int)b->x+sx,py);
    }

    /* inimigos */
    for(int i=0;i<MAX_INIM;i++){
        Inimigo* e=&g_inim[i];
        if(!e->ativo) continue;
        int py=Mundo_Para_Ecran(e->y)+sy;
        if(py<GY-40||py>GY+GH+20) continue;
        Draw_Inimigo(e,RIO_OX+(int)e->x+sx,py);
    }

    /* tiros dos inimigos */
    for(int i=0;i<MAX_TIROS_E;i++){
        TiroE* t=&g_tiroe[i];
        if(t->vida<=0) continue;
        int ty=Mundo_Para_Ecran(t->y)+sy;
        if(ty<GY-6||ty>GY+GH) continue;
        int tx=RIO_OX+(int)t->x+sx;
        ArenaRect(tx,ty,5,5,0xFF6040);
        ArenaRect(tx+1,ty+1,3,3,0xFFD080);
    }

    /* tiros do aviao: normal, duplo e teleguiado */
    for(int i=0;i<MAX_TIROS;i++){
        Tiro* t=&g_tiro[i];
        if(t->vida<=0) continue;
        int ty=Mundo_Para_Ecran(t->y)+sy;
        if(ty<GY-16||ty>GY+GH) continue;
        int tx=RIO_OX+(int)t->x+sx;
        if(t->teleg){
            /* missil verde com chama atras */
            ArenaRect(tx,ty,6,12,0x40FF90);
            ArenaRect(tx+1,ty,4,4,0xE0FFE0);
            ArenaRect(tx-1,ty+8,2,4,0x30C070);
            ArenaRect(tx+5,ty+8,2,4,0x30C070);
            int f=(tick/2)%3;
            ArenaRect(tx+1,ty+12,4,3+f,0xFFC040);
            ArenaRect(tx+2,ty+12,2,2+f,0xFFFFC0);
        } else {
            ArenaRect(tx,ty,4,10,t->duplo?0x80FFC0:0xFFE060);
            ArenaRect(tx+1,ty,2,6,0xFFFFFF);
        }
    }

    /* o aviao */
    if(morte_timer==0 || (tick/4)%2==0)
        Draw_Aviao(RIO_OX+(int)g_p.x+sx, GY+AVIAO_Y+sy);

    /* particulas */
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        ArenaRect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    Render_Precipitacao();

    /* celebracao final */
    if(celebrando){
        for(int i=0;i<RR_MAX_CONFETE;i++){
            Confete* c=&g_conf[i];
            int giro=(c->fase/10)%4;
            int w=(giro%2==0)?c->tam:c->tam+2;
            int h=(giro%2==0)?c->tam+2:c->tam;
            ArenaRect((int)c->x,(int)c->y,w,h,c->cor);
        }
        for(int i=0;i<RR_MAX_FOGO_ART;i++){
            FogoArt* f=&g_fart[i];
            if(f->vida<=0) continue;
            float frac=(float)f->vida/(float)(f->maxvida>0?f->maxvida:1);
            int sz=(frac>0.6f)?3:((frac>0.3f)?2:1);
            uint32_t cor=f->cor;
            if(frac<0.35f) cor=Shade(cor,-70);
            ArenaRect((int)f->x,(int)f->y,sz,sz,cor);
        }
    }

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,0x30A0E0);
    Borda(GX-1,GY-1,GW+2,GH+2,0x18486C);
}

/* ============================================================================
   [19] CONTAGEM REGRESSIVA
============================================================================ */

static void Render_Countdown(void){
    int cx=GX+GW/2, cy=GY+GH/2-40;

    if(countdown>0 && count_num>0){
        int fase=COUNT_FRAMES-countdown;
        int escala=(fase<8)?4:3;
        int bw=150,bh=110;
        graphics_fill_rect(cx-bw/2,cy-bh/2,bw,bh,0x08101C);
        Borda(cx-bw/2,cy-bh/2,bw,bh,0x30A0E0);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x18486C);
        for(int k=0;k<3;k++){
            int lx=cx-34+k*34, ly=cy-bh/2+12;
            bool acesa=(k>=count_num-1);
            graphics_fill_rect(lx-7,ly-7,14,14,acesa?0x40D0FF:0x183040);
            Borda(lx-8,ly-8,16,16,0x205060);
        }
        char nb[8]; nb[0]='\0'; num_cat(nb,sizeof(nb),count_num);
        int tw=(int)strlen(nb)*8*escala;
        sys_draw_string(cx-tw/2,cy-4*escala+14,nb,
                        (count_num==1)?0xFFE040:0xFFFFFF,escala);
        sys_draw_string(cx-48,cy+bh/2-18,"PREPARADO...",0x8090A0,1);
    }
    else if(count_vai_timer>0){
        int bw=190,bh=76;
        graphics_fill_rect(cx-bw/2,cy-bh/2,bw,bh,0x083018);
        Borda(cx-bw/2,cy-bh/2,bw,bh,0x40E080);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x208048);
        sys_draw_string(cx-64,cy-16,"VAI!",0x60FFA0,4);
    }
}

/* ============================================================================
   [20] PAINEL
============================================================================ */

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x0C1420);
    Borda(PX,PY,PW,GH,0x30A0E0);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"RIVER RAID",0x40C0E0,1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,0x607090,1);
    graphics_fill_rect(PX+PW-40,y-1,12,10,Av_Corpo());
    graphics_fill_rect(PX+PW-28,y-1,12,10,Av_Asa());
    Borda(PX+PW-41,y-2,26,12,0x406070);
    y+=18;

    sys_draw_string(PX+12,y,"FASE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),fase_atual+1);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),NUM_FASES);
    s_cat(b,sizeof(b),"  "); s_cat(b,sizeof(b),Dif_Nome());
    sys_draw_string(PX+12,y,b,0x40D0FF,1); y+=12;
    sys_draw_string(PX+12,y,g_temas[fase_atual].nome,0xA0C0E0,1); y+=16;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=14;
    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    /* VIDA: barra de 100 */
    sys_draw_string(PX+12,y,"VIDA",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),vida); s_cat(b,sizeof(b),"%");
    sys_draw_string(PX+PW-52,y,b,vida<30?0xFF5040:0x60E080,1);
    y+=12;
    graphics_fill_rect(PX+12,y,PW-24,9,0x203040);
    {
        int w=(int)(((uint64_t)(PW-24)*(uint32_t)vida)/VIDA_MAX);
        uint32_t vc=(vida>60)?0x40E060:(vida>30?0xFFC040:0xFF4040);
        if(vida<30 && (tick/8)%2==0) vc=Shade(vc,60);
        graphics_fill_rect(PX+12,y,w,9,vc);
        graphics_fill_rect(PX+12,y,w,2,Shade(vc,50));
    }
    Borda(PX+12,y,PW-24,9,0x405868);
    y+=14;

    /* COMBUSTIVEL: para nos 50%, pisca */
    sys_draw_string(PX+12,y,"COMBUSTIVEL",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),comb); s_cat(b,sizeof(b),"%");
    sys_draw_string(PX+PW-52,y,b,comb_baixo?0xFF8040:0x40C0E0,1);
    y+=12;
    graphics_fill_rect(PX+12,y,PW-24,9,0x203040);
    {
        int w=(int)(((uint64_t)(PW-24)*(uint32_t)comb)/COMB_MAX);
        uint32_t cc=comb_baixo?0xFF8030:0x40C0E0;
        if(comb_baixo && (tick/10)%2==0) cc=0xFFE060;
        graphics_fill_rect(PX+12,y,w,9,cc);
        graphics_fill_rect(PX+12,y,w,2,Shade(cc,50));
        int mx=PX+12+(PW-24)/2;
        graphics_fill_rect(mx,y-2,1,13,0xFF6040);
    }
    Borda(PX+12,y,PW-24,9,0x405868);
    y+=13;
    if(comb_baixo){
        if((tick/12)%2==0)
            sys_draw_string(PX+12,y,"COMBUSTIVEL BAIXO!",0xFF6040,1);
        else
            sys_draw_string(PX+12,y,"PROCURA UM POSTO",0xC08030,1);
        y+=12;
    } else y+=2;

    /* tentativas */
    sys_draw_string(PX+12,y,"TENTATIVAS",0x8090A0,1); y+=12;
    for(int i=0;i<tentativas && i<6;i++){
        int nx=PX+12+i*18;
        graphics_fill_rect(nx+4,y,4,10,Av_Corpo());
        graphics_fill_rect(nx,y+4,12,3,Av_Asa());
        graphics_fill_rect(nx+3,y+9,6,2,Av_Asa());
    }
    y+=16;

    /* velocidade */
    sys_draw_string(PX+12,y,"VELOCIDADE",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y,PW-24,5,0x203040);
    {
        float vmin=(float)CFG_VEL_MIN/100.0f;
        float vmax=(float)CFG_VEL_MAX/100.0f;
        int pct=(int)((vel_scroll-vmin)*100.0f/(vmax-vmin));
        if(pct<0)pct=0; if(pct>100)pct=100;
        uint32_t vc=(pct>70)?0xFF8040:((pct<30)?0x60C0A0:0x40C0E0);
        graphics_fill_rect(PX+12,y,((PW-24)*pct)/100,5,vc);
    }
    y+=10;
    {
        const char* vn=(vel_scroll>4.2f)?"RAPIDO":
                       (vel_scroll<2.4f)?"LENTO":"CRUZEIRO";
        sys_draw_string(PX+12,y,vn,0x708090,1); y+=13;
    }

    /* [v2] misseis teleguiados */
    sys_draw_string(PX+12,y,"MISSEIS",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),g_p.teleg_municao);
    sys_draw_string(PX+80,y,b,g_p.teleg_municao>0?0x40FF90:0x606870,1);
    sys_draw_string(PX+110,y,"G lanca",0x607080,1);
    y+=13;

    /* poderes activos */
    if(g_p.escudo>0 || g_p.duplo>0){
        b[0]='\0';
        if(g_p.escudo>0){
            s_copy(b,sizeof(b),"ESCUDO ");
            num_cat(b,sizeof(b),g_p.escudo/60);
        }
        if(g_p.duplo>0){
            if(b[0]) s_cat(b,sizeof(b)," ");
            s_cat(b,sizeof(b),(g_p.tiro_nivel>=3)?"TRIPLO ":"DUPLO ");
            num_cat(b,sizeof(b),g_p.duplo/60);
        }
        sys_draw_string(PX+12,y,b,0xC0C0F0,1); y+=13;
    }

    /* pontes */
    {
        int restantes=0;
        for(int k=0;k<MAX_PONTES;k++) if(g_ponte[k].ativa) restantes++;
        sys_draw_string(PX+12,y,"PONTES",0x8090A0,1);
        b[0]='\0'; num_cat(b,sizeof(b),pontes_destruidas);
        s_cat(b,sizeof(b)," destruidas");
        sys_draw_string(PX+70,y,b,0xFFD040,1); y+=12;
        if(restantes>0){
            b[0]='\0'; num_cat(b,sizeof(b),restantes);
            s_cat(b,sizeof(b)," por destruir");
            sys_draw_string(PX+12,y,b,0x8090A0,1); y+=12;
        }
    }

    /* percurso */
    sys_draw_string(PX+12,y,"PERCURSO",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
    {
        float total=(float)((RIO_ROWS-6)*TILE);
        int w=(int)((PW-24)*(scroll_y/total));
        if(w>PW-24)w=PW-24;
        graphics_fill_rect(PX+12,y,w,6,0x40C0E0);
    }
    y+=11;
    b[0]='\0';
    num_cat(b,sizeof(b),(int)(scroll_y/(float)((RIO_ROWS-6)*TILE)*100.0f));
    s_cat(b,sizeof(b),"%");
    sys_draw_string(PX+12,y,b,0x8090A0,1); y+=16;

    /* controlos */
    sys_draw_string(PX+12,y,"CONTROLOS",0x8090A0,1); y+=12;
    sys_draw_string(PX+12,y,"A/D  desviar",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"W/S  velocidade",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"ESPACO/F tiro",0xE0C060,1); y+=10;
    sys_draw_string(PX+12,y,"G    missil",0x40FF90,1); y+=10;
    sys_draw_string(PX+12,y,"SHIFT turbo lat",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"P pausa  M som",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"R reiniciar",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"ESC sair",0x607080,1); y+=14;

    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
}

/* ============================================================================
   [21] RENDER DO JOGO, HIGH SCORE, MAIN
============================================================================ */

static void Render_Game(void){
    Render_Cenario();
    Render_Countdown();

    if(msg_timer>0){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    if(pausado){
        int cx=GX+GW/2, cy=GY+GH/2;
        graphics_fill_rect(cx-110,cy-30,220,60,0x0C1C30);
        Borda(cx-110,cy-30,220,60,0x30A0E0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"P para continuar",0xFFD700,1);
    }

    if(game_over){
        int cx=GX+GW/2, cy=GY+GH/2;
        graphics_fill_rect(cx-150,cy-58,300,116,0x201018);
        Borda(cx-150,cy-58,300,116,0xE04040);
        Borda(cx-148,cy-56,296,112,0x601820);
        sys_draw_string(cx-72,cy-44,"FIM DE JOGO",0xFF6060,2);
        char b[48]; b[0]='\0';
        s_copy(b,sizeof(b),"PONTOS "); num_cat(b,sizeof(b),score);
        int tw=(int)strlen(b)*8;
        sys_draw_string(cx-tw/2,cy-12,b,0xFFFFFF,1);
        b[0]='\0'; s_copy(b,sizeof(b),"RECORDE "); num_cat(b,sizeof(b),hiscore);
        tw=(int)strlen(b)*8;
        sys_draw_string(cx-tw/2,cy+4,b,0xFFD700,1);
        /* [v2] ESPACO agora tambem reinicia */
        if((tick/20)%2==0)
            sys_draw_string(cx-104,cy+26,"ESPACO ou R para jogar",0x60FFA0,1);
        else
            sys_draw_string(cx-104,cy+26,"                       ",0x60FFA0,1);
        sys_draw_string(cx-64,cy+42,"ESC para sair",0x8090A0,1);
    }

    if(jogo_vencido && fase_limpa){
        int cx=GX+GW/2, cy=GY+120;
        graphics_fill_rect(cx-170,cy-34,340,68,0x102818);
        Borda(cx-170,cy-34,340,68,0x40E080);
        sys_draw_string(cx-104,cy-24,"CAMPEAO DO RIO!",0x60FFA0,2);
        sys_draw_string(cx-96,cy+4,"8 fases concluidas",0xC0E0D0,1);
        if((tick/20)%2==0)
            sys_draw_string(cx-112,cy+20,"ESPACO para jogar outra vez",0xFFD700,1);
    }

    Render_Painel();
}

static void Flush(void){
    if(my_app_slot<0||!MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    Render_Game();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

static void Tratar_Fechamento(void){
    if(my_app_slot<0) return;
    Audio_Stop();
    hda_fechar();
    if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0) memset(b0,0,WIN_W*WIN_H*4);
    if(b1) memset(b1,0,WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

/* ---- high score em disco ---- */
static void Carregar_Hiscore(void){
    hiscore=0;
    file_info_t fi;
    if(sys_fat_stat(CFG_HS_FILE,&fi)!=0) return;
    if(fi.size<1||fi.size>64) return;
    char buf[64];
    int n=sys_fat_read(CFG_HS_FILE,buf,fi.size);
    if(n<1) return;
    if(n>63) n=63;
    buf[n]='\0';
    hiscore=atoi(buf);
    if(hiscore<0) hiscore=0;
}

static void Salvar_Hiscore(void){
    char buf[32]; buf[0]='\0';
    num_cat(buf,sizeof(buf),hiscore);
    s_cat(buf,sizeof(buf),"\n");
    sys_fat_write(CFG_HS_FILE,buf,(uint32_t)strlen(buf));
}

/* ============================================================================
   MAIN
   
   [v2] ESPACO reinicia quando game_over ou jogo_vencido.
        G lanca o missil teleguiado.
============================================================================ */

int main(int argc,char** argv){
    (void)argc; (void)argv;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();

    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1) return -1;

    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,0x060C14);

    Gerar_SFX();
    hda_abrir();
    Carregar_Hiscore();
    Novo_Jogo();

    Msg("BOA SORTE, PILOTO!");
    Flush();

    bool ultimo_foco=false;
    uint64_t kb_ant=0;

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){ Tratar_Fechamento(); break; }

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow) ((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            if(!focado){
                k_esq=k_dir=k_cima=k_baixo=k_tiro=k_corre=false;
                kb_ant=0;
            }
        }

        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        if(focado){
            k_esq   =(kb&KB_LEFT)!=0;
            k_dir   =(kb&KB_RIGHT)!=0;
            k_cima  =(kb&KB_UP)!=0;
            k_baixo =(kb&KB_DOWN)!=0;
            k_corre =(kb&KB_SHIFT)!=0;
            k_tiro  =(kb&KB_SPACE)!=0;

            /* ----------------------------------------------------------
               [v2] ESPACO: reinicia no fim, dispara durante o jogo
               ---------------------------------------------------------- */
            bool esp_novo = k_tiro && !(kb_ant&KB_SPACE);
            if(esp_novo && (game_over || (jogo_vencido && fase_limpa))){
                Parar_Celebracao();
                Novo_Jogo();
                Msg("NOVA PARTIDA");
            }
            else if(k_tiro && !pausado && !game_over && !fase_limpa){
                Atirar();
            }

#ifdef KB_F
            if((kb&KB_F)&&!(kb_ant&KB_F) && !pausado && !game_over) Atirar();
#endif
#ifdef KB_G
            if((kb&KB_G)&&!(kb_ant&KB_G) && !pausado && !game_over)
                Atirar_Teleguiado();
#endif
#ifdef KB_P
            if((kb&KB_P)&&!(kb_ant&KB_P)){
                pausado=!pausado;
                if(pausado) Audio_Stop(); else aud_iniciado=0;
                Msg(pausado?"PAUSADO":"A CONTINUAR");
            }
#endif
#ifdef KB_M
            if((kb&KB_M)&&!(kb_ant&KB_M)){
                mudo=!mudo;
                if(mudo) Audio_Stop(); else aud_iniciado=0;
                Msg(mudo?"SOM DESLIGADO":"SOM LIGADO");
            }
#endif
#ifdef KB_R
            if((kb&KB_R)&&!(kb_ant&KB_R)){
                Parar_Celebracao();
                Novo_Jogo();
                Msg("NOVA PARTIDA");
            }
#endif
            if((kb&KB_ESC)&&!(kb_ant&KB_ESC)){ 
              // Tratar_Fechamento(); break; //desabilitado o fechamento
              pausado=!pausado;
              if(pausado) Audio_Stop(); else aud_iniciado=0;
            }

            kb_ant=kb;

            /* canal de caracteres: reserva para teclas sem KB_* */
            char key=get_key();
            if(key=='p'||key=='P'){
                pausado=!pausado;
                if(pausado) Audio_Stop(); else aud_iniciado=0;
            }
            else if(key=='m'||key=='M'){
                mudo=!mudo;
                if(mudo) Audio_Stop(); else aud_iniciado=0;
            }
            else if(key=='r'||key=='R'){
                Parar_Celebracao();
                Novo_Jogo();
                Msg("NOVA PARTIDA");
            }
            else if(key=='g'||key=='G'){
                if(!pausado && !game_over) Atirar_Teleguiado();
            }
            else if(key=='f'||key=='F'){
                if(!pausado && !game_over) Atirar();
            }
            else if(key==' '){
                /* ESPACO pelo canal de caracteres */
                if(game_over || (jogo_vencido && fase_limpa)){
                    Parar_Celebracao();
                    Novo_Jogo();
                    Msg("NOVA PARTIDA");
                } else if(!pausado){
                    Atirar();
                }
            }
        }

        /* rato: clique na arena dispara; no fim, reinicia */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
            int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
            if(focado && rx>=GX && rx<GX+GW && ry>=GY && ry<GY+GH){
                if(game_over || (jogo_vencido && fase_limpa)){
                    Parar_Celebracao();
                    Novo_Jogo();
                    Msg("NOVA PARTIDA");
                } else if(!pausado){
                    Atirar();
                }
            }
            events_process_mouse(rx,ry,1,0);
            GUI_ProcessMouseClick(&MyApp,rx,ry);
        }

        Update_Game();
        Flush();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
