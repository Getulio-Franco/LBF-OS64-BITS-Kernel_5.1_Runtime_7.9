/* ============================================================================
   LBF-CRAFT v2.0 — MINECRAFT DE LADO PARA O LBF-OS
   
   Mundo procedural 512x128, oito biomas, cavernas, minerios.
   Criaturas por bioma, passarinhos, agua corrente, crafting, clima.
   Fisica do Mario v4.3 adaptada ao TILE=24.
   
   ---------------------------------------------------------------------------
   MIRA POR MARCACAO — DOIS CLIQUES
     1o clique marca a celula, 2o executa. O cursor do sistema e a mira.
   
   NASCIMENTO — no_chao=false, um bloco acima do solo. A fisica aterra.
   MORTE — nao perde nada. Volta ao nascimento e continua.
   
   ---------------------------------------------------------------------------
   CONTROLOS
     A/D ou setas      andar        ESPACO/cima    pular, nadar, subir
     SHIFT             correr       baixo          descer (voo)
     F                 voar (criativo)
     G                 alternar criativo/sobrevivencia
     Q / E / 1..9      escolher bloco
     clique 1 / 2      marcar / executar
     X / C             partir / colocar na marca
     T                 abrir crafting    Z/X navegar    ENTER criar
     B                 balde de agua (se tiveres)
     N                 novo mundo   P pausa   M som   ESC sair
============================================================================ */

#include "../sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/liblib.h"
#include "../system/sysutils.h"
#include "../components/TOS_IPC.h"

#include "CF_CONFIG.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

#define APP_TITLE   CFG_NOME_JOGO " 2.0"
#define M_PI_F      3.14159265358979f

/* limites locais das novas entidades */
#define MAX_MOBS      18
#define MAX_AVES       9
#define MAX_CHUVA    130
#define MAX_FLOCOS   100
#define MAX_FUMACA    40
#define NUM_RECEITAS  10

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [1] TIPOS DE BLOCO
============================================================================ */

enum {
    B_AR=0, B_RELVA, B_TERRA, B_PEDRA, B_AREIA, B_MADEIRA, B_FOLHA,
    B_AGUA, B_CARVAO, B_FERRO, B_OURO, B_DIAMANTE, B_TIJOLO,
    B_TOCHA, B_BEDROCK, B_VIDRO,
    B_TABUA, B_BANCADA, B_FOGUEIRA, B_NEVE,
    B_MACA, B_CARNE, B_PAO, 
    N_BLOCOS
};

typedef struct {
    const char* nome;
    uint32_t cor, cor_luz, cor_sombra;
    int      dureza;
    int      solido;
    int      textura;
    int      emite_luz;
    int      recolhivel;
} TipoBloco;

static const TipoBloco g_blocos[N_BLOCOS] = {
  /* nome        cor       luz       sombra    dur sol tex luz rec */
  { "AR",       0x000000, 0x000000, 0x000000,  0, 0, 0,  0, 0 },
  { "RELVA",    0x4C9040, 0x6CBC58, 0x2C6024, 12, 1, 1,  0, 1 },
  { "TERRA",    0x8C6038, 0xA87848, 0x5C3C20, 10, 1, 2,  0, 1 },
  { "PEDRA",    0x808890, 0x9CA4AC, 0x585C64, 30, 1, 3,  0, 1 },
  { "AREIA",    0xD8C88C, 0xF0E0A8, 0xA89858,  8, 1, 4,  0, 1 },
  { "MADEIRA",  0x7C5830, 0x9C7040, 0x4C3418, 20, 1, 5,  0, 1 },
  { "FOLHA",    0x3C8830, 0x58A848, 0x24601C,  4, 0, 6,  0, 1 },
  { "AGUA",     0x2868C0, 0x4888E0, 0x184888,  0, 0, 7,  0, 0 },
  { "CARVAO",   0x484C54, 0x60646C, 0x282C34, 36, 1, 8,  0, 1 },
  { "FERRO",    0xA08878, 0xC0A898, 0x705848, 48, 1, 9,  0, 1 },
  { "OURO",     0xD8B040, 0xF8D060, 0xA88020, 54, 1,10,  0, 1 },
  { "DIAMANTE", 0x50D8D0, 0x80F8F0, 0x28A8A0, 72, 1,11,  0, 1 },
  { "TIJOLO",   0xB05838, 0xD07858, 0x803820, 34, 1,12,  0, 1 },
  { "TOCHA",    0xFFC040, 0xFFFF80, 0xC08020,  2, 0,13, 13, 1 },
  { "BEDROCK",  0x303438, 0x484C50, 0x181C20,  0, 1,14,  0, 0 },
  { "VIDRO",    0xC8E8F0, 0xF0FFFF, 0x98B8C0,  6, 1,15,  0, 1 },
  { "TABUA",    0xB08850, 0xD0A870, 0x806030, 16, 1,16,  0, 1 },
  { "BANCADA",  0x9C6838, 0xC08850, 0x6C4420, 22, 1,17,  0, 1 },
  { "FOGUEIRA", 0xE05820, 0xFFA040, 0x902810,  8, 0,18, 15, 1 },
  { "NEVE",     0xF0F8FF, 0xFFFFFF, 0xC0D0E0,  4, 1,19,  0, 1 },
  { "MACA",     0xE03040, 0xFF6070, 0x902020,  2, 0,20,  0, 1 },
  { "CARNE",    0xC06050, 0xE08070, 0x804030,  2, 0,21,  0, 1 },
  { "PAO",      0xD8A050, 0xF0C070, 0xA07030,  2, 0,22,  0, 1 }
};

/* ============================================================================
   [2] BIOMAS
============================================================================ */

typedef struct {
    const char* nome;
    uint32_t ceu_topo, ceu_base;
    uint32_t nuvem, nuvem_sombra;
    uint32_t montanha;
    int      superficie, subsolo;
    int      amplitude, freq;
    int      arvores, agua, neve;
    int      mob_tipo;      /* criatura dominante */
    int      clima;         /* 0 limpo 1 chuva 2 neve 3 tempestade */
} Bioma;

enum { CL_LIMPO=0, CL_CHUVA, CL_NEVE, CL_TEMPESTADE };

static const Bioma g_biomas[CF_NUM_BIOMAS] = {
  { "PLANICIE",  0x2868D0,0x78B8F8, 0xFCFCFF,0xC4D4E8, 0x2A8C46,
    B_RELVA, B_TERRA,  6, 3, 26, 1, 0, 0, CL_LIMPO },
  { "DESERTO",   0x5838A0,0xE8A060, 0xFFE8C0,0xD89870, 0x984438,
    B_AREIA, B_AREIA,  8, 2,  4, 0, 0, 1, CL_LIMPO },
  { "NEVE",      0x506888,0xA8C0D8, 0xD8E0EC,0xB0BCD0, 0x8098B8,
    B_NEVE,  B_TERRA,  7, 3, 18, 1, 1, 2, CL_NEVE },
  { "MONTANHA",  0x1C4878,0x68A8D8, 0xF4F8FF,0xBCCCE0, 0x305878,
    B_PEDRA, B_PEDRA, 22, 5, 10, 0, 1, 3, CL_LIMPO },
  { "CANYON",    0x704028,0xD08850, 0xE8B878,0xC08850, 0x884838,
    B_AREIA, B_PEDRA, 16, 4,  6, 0, 0, 1, CL_LIMPO },
  { "LITORAL",   0x1858A8,0x50C8E8, 0xFFFFFF,0xC0DCEC, 0x206088,
    B_AREIA, B_AREIA,  4, 2, 14, 1, 0, 3, CL_CHUVA },
  { "PANTANO",   0x284838,0x6898A0, 0xB8C8C0,0x8898A0, 0x2C5840,
    B_RELVA, B_TERRA,  3, 2, 30, 1, 0, 5, CL_TEMPESTADE },
  { "VULCAO",    0x180C18,0x502838, 0x604850,0x382830, 0x402028,
    B_PEDRA, B_PEDRA, 18, 5,  2, 0, 0, 4, CL_LIMPO }
};

/* ============================================================================
   [3] ESTADO DO MUNDO
============================================================================ */

static uint8_t g_tipo[WORLD_ROWS][WORLD_COLS];
static uint8_t g_luz[WORLD_ROWS][WORLD_COLS];
static uint8_t g_agua_n[WORLD_ROWS][WORLD_COLS];  /* nivel 0..8 para fluxo */
static uint8_t g_bioma_col[WORLD_COLS];
static int16_t g_altura[WORLD_COLS];

static float cam_x=0, cam_y=0;
static int   cam_ix=0, cam_iy=0;
static uint32_t semente=0x1A2B3C4Du;
static bool luz_suja=true;

static int tick=0, dia_timer=0;
static bool pausado=false, mudo=false;
static int blocos_partidos=0, blocos_postos=0, prof_max=0;
static int mobs_mortos=0, itens_criados=0;

static char msg[80];
static int msg_timer=0;
static int shake=0, flash=0;
static uint32_t rng_state=0xC0FFEE11u;

/* clima */
static int  g_clima=CL_LIMPO;
static int  g_clima_timer=0;
static int  g_relampago=0, g_relampago_cool=200;

typedef struct { float x,y,w,vel; int tipo; } Nuvem;
static Nuvem g_nuv[CF_MAX_NUVENS];
static int g_n_nuv=0;

typedef struct { float x,y; int fase,brilho; } Estrela;
static Estrela g_est[CF_MAX_ESTRELAS];
static int g_n_est=0;

typedef struct { float x,y,vx,vy; int comp; } Pingo;
static Pingo g_chuva[MAX_CHUVA];
static int g_n_chuva=0;

typedef struct { float x,y,vx,vy; int tam,cam; } Floco;
static Floco g_flo[MAX_FLOCOS];
static int g_n_flo=0;

typedef struct { float x,y,vy; int vida,tam; } Fumaca;
static Fumaca g_fum[MAX_FUMACA];

/* passarinhos */
typedef struct { float x,y,vx,fase; int tam,n; } Bando;
static Bando g_ave[MAX_AVES];
static int g_n_ave=0;

static void Atualizar_Cursor(void);
static void Colocar_Bloco(void);
static int  Inv_Contar(int tipo);
static bool Inv_Consumir(int tipo,int qtd);
static void Executar_Ferramenta(void);
static void Ciclar_Ferramenta(void);

/* ---------------------------------------------------------------------------
   PROTOTIPOS
   
   As criaturas (seccao 11) e o clima (seccao 14) usam colisao, particulas,
   inventario e dano, que so sao definidos mais abaixo. Sem estes prototipos
   o compilador geraria declaracoes implicitas com tipos errados e depois
   recusaria as definicoes static.
--------------------------------------------------------------------------- */
static int  Bioma_Em(int c);
static void Gerar_Musica(int bioma);
static void Tocar(int id,int prio);

static bool Ret_Solido(float x,float y,int w,int h,int* cc,int* cr);
static bool Toca_Agua(float x,float y,int w,int h);
static void Spawn_Parts(float cx,float cy,uint32_t cor,int n);
static bool Inv_Add(int tipo,int n);
static void Machucar(int dano);
static int  Luz_Global(void);

/* ============================================================================
   [4] JOGADOR, INVENTARIO, MARCA
============================================================================ */

#define PULO_FORTE_C   (-11.2f)
#define PULO_FRACO_C   (-10.2f)
#define COYOTE_C       CFG_COYOTE
#define JUMP_BUF_C     CFG_JUMP_BUF
#define QUEDA_MAX_C    CFG_QUEDA_MAX
#define PULO_CORTE_C   CFG_PULO_CORTE
#define ACEL_C         CFG_ACEL
#define ATRITO_C       CFG_ATRITO

enum { MODO_CRIATIVO=0, MODO_SOBREVIV };

typedef struct {
    float x,y,vx,vy;
    int   w,h;
    bool  no_chao, na_agua, voando, pulando;
    int   coyote,jump_buf,face,anim,invenc,vida,ar;
    float queda_inicio;
} JogadorCraft;

static JogadorCraft g_p;
static int g_modo=MODO_CRIATIVO;
static float spawn_x=0, spawn_y=0;
static int morte_timer=0;

typedef struct { int tipo,qtd; } Slot;
static Slot g_inv[CF_INV_SLOTS];
static int  g_slot=0;
static bool g_tem_balde=false;

static int  esc_c=-1,esc_r=-1,esc_prog=0,esc_total=0;
static int  mark_c=-1,mark_r=-1;
static bool mark_valido=false;
static int  cur_c=-1,cur_r=-1;
static bool cur_valido=false,cur_alcance=false;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } PartC;
static PartC g_parts[CF_MAX_PARTS];

static bool k_esq,k_dir,k_cima,k_baixo,k_corre,k_pulo;
static bool mouse_esq=false;
static int  acao_cool=0;
/* ---------------------------------------------------------------------------
   FOME E REGENERACAO
   
   Fome SUAVE: desce 1 ponto a cada ~24 segundos. De 20 a zero
   sao ~8 minutos — tempo de sobra para construir sem pressa.
   
   Com fome acima de 14, a vida regenera devagar (1 ponto a cada
   4 segundos). Perto de fogueira regenera 3x mais depressa.
   
   A fome zero tira vida muito devagar (1 a cada 8 segundos),
   nunca mata de repente. No criativo nao existe fome.
--------------------------------------------------------------------------- */
#define FOME_MAX        20
#define FOME_TICK       1440    /* ~24 s a 60 fps por ponto */
#define REGEN_TICK      240     /* ~4 s por ponto de vida */
#define REGEN_FOGO_MUL  3
#define FOME_DANO_TICK  480     /* ~8 s por ponto quando a zero */

static int  g_fome = FOME_MAX;
static int  g_fome_cont = 0;
static int  g_regen_cont = 0;
static int  g_fome_dano_cont = 0;
static bool g_perto_fogo = false;
static int  g_comidas = 0;
/* ---------------------------------------------------------------------------
   FERRAMENTA ACTIVA
   
   O jogo tem varias accoes possiveis sobre a mesma celula. Sem saber
   qual esta activa, o jogador nao sabe o que o clique vai fazer.
   
     Mao      -> parte ou coloca blocos (o default)
     Picareta -> parte mais depressa
     Balde    -> despeja agua
     Tocha    -> poe tocha directamente
     
   Tecla V cicla. O quadrado na barra mostra sempre qual esta activa.
--------------------------------------------------------------------------- */
enum { F_MAO=0, F_PICARETA, F_BALDE, F_TOCHA, N_FERR };

static const char* g_ferr_nome[N_FERR] = {
    "MAO", "PICARETA", "BALDE", "TOCHA"
};
static const uint32_t g_ferr_cor[N_FERR] = {
    0xE8B088, 0x9CA4AC, 0x4090D8, 0xFFC040
};

static int  g_ferr = F_MAO;

/* latch do botao: distingue pressao nova de continuacao.
   O Explorer reenvia has_click_event enquanto o botao esta down;
   sem isto um clique parecia marcar e executar ao mesmo tempo. */
static bool botao_ja_agiu = false;

/* ============================================================================
   [5] CRIATURAS
============================================================================ */

enum { MOB_COELHO=0, MOB_PORCO, MOB_OVELHA, MOB_GALINHA,
       MOB_MORCEGO, MOB_SLIME, N_MOBS_TIPOS };

typedef struct {
    const char* nome;
    uint32_t cor, cor2;
    int   w,h;
    int   hostil;
    int   voa;
    float vel;
    int   dano;
} TipoMob;

static const TipoMob g_mobs_t[N_MOBS_TIPOS] = {
  { "COELHO",   0xD8C0A0, 0xF0E0D0, 14,12, 0,0, 1.5f, 0 },
  { "PORCO",    0xF0A0B0, 0xD08090, 20,14, 0,0, 0.9f, 0 },
  { "OVELHA",   0xF0F0F0, 0xD0D0D0, 20,16, 0,0, 0.8f, 0 },
  { "GALINHA",  0xFFFFFF, 0xFFC040, 12,12, 0,0, 1.1f, 0 },
  { "MORCEGO",  0x4C3848, 0x6C5060, 12, 8, 0,1, 1.8f, 0 },
  { "SLIME",    0x50D060, 0x80F090, 18,14, 1,0, 1.2f, 3 }
};

typedef struct {
    float x,y,vx,vy;
    int   tipo;
    bool  ativo;
    int   dir, anim, timer, salto_cool;
    int   vida;
    bool  fugindo;
} Mob;

static Mob g_mob[MAX_MOBS];

/* ============================================================================
   [6] CRAFTING
============================================================================ */

typedef struct {
    const char* nome;
    int  in_tipo, in_qtd;
    int  in2_tipo, in2_qtd;
    int  out_tipo, out_qtd;
} Receita;

static const Receita g_rec[NUM_RECEITAS] = {
  { "TABUAS x4",      B_MADEIRA,1, B_AR,0,      B_TABUA,4 },
  { "BANCADA",        B_TABUA,4,   B_AR,0,      B_BANCADA,1 },
  { "TOCHAS x4",      B_CARVAO,1,  B_MADEIRA,1, B_TOCHA,4 },
  { "TIJOLOS x4",     B_PEDRA,4,   B_AR,0,      B_TIJOLO,4 },
  { "VIDRO x2",       B_AREIA,2,   B_CARVAO,1,  B_VIDRO,2 },
  { "FOGUEIRA",       B_MADEIRA,3, B_CARVAO,2,  B_FOGUEIRA,1 },
  { "BALDE DE AGUA",  B_FERRO,3,   B_AR,0,      B_AR,0 },
  { "NEVE x2",        B_VIDRO,1,   B_AGUA,0,    B_NEVE,2 },
  { "PAO x2",         B_MACA,3,    B_CARNE,1,   B_PAO,2 },
  { "CARNE ASSADA x2",B_CARNE,2,   B_CARVAO,1,  B_CARNE,3 }
};

static bool g_craft_aberto=false;
static int  g_craft_sel=0;

/* ============================================================================
   [7] HELPERS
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
static float ruido2(int x,int y,int per,uint32_t s){
    int ix=x/per,iy=y/per;
    float fx=(float)(x-ix*per)/(float)per;
    float fy=(float)(y-iy*per)/(float)per;
    fx=fx*fx*(3.0f-2.0f*fx); fy=fy*fy*(3.0f-2.0f*fy);
    float a=(float)(hash2((uint32_t)ix,(uint32_t)iy,s)&0xFFFF)/65535.0f;
    float b=(float)(hash2((uint32_t)(ix+1),(uint32_t)iy,s)&0xFFFF)/65535.0f;
    float c=(float)(hash2((uint32_t)ix,(uint32_t)(iy+1),s)&0xFFFF)/65535.0f;
    float d=(float)(hash2((uint32_t)(ix+1),(uint32_t)(iy+1),s)&0xFFFF)/65535.0f;
    float ab=a+(b-a)*fx,cd=c+(d-c)*fx;
    return ab+(cd-ab)*fy;
}

/* ============================================================================
   [8] AUDIO
============================================================================ */

#define MIX_FRAMES      CFG_MIX_FRAMES
#define MIX_MAX_BLOCOS  CFG_MIX_MAX_BLOCOS
#define SFX_MAX         CFG_SFX_MAX
#define EV_SLOTS        CFG_EV_SLOTS
#define MUS_FRAMES      CFG_MUS_FRAMES
#define HDA_CHUNK       CFG_HDA_CHUNK

static uint64_t aud_t0=0, aud_ms_feitos=0;
static int aud_iniciado=0;

enum {
    S_PASSO=0,S_PULO,S_ATERRA,S_PARTIR,S_COLOCAR,S_RECOLHER,
    S_AGUA,S_DANO,S_MORTE,S_MODO,S_NOVO,S_ESCAVA,
    S_MOB,S_CRAFT,S_TROVAO,S_PASSARO,
    S_COMER,S_CURA,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));
static int16_t g_musica[MUS_FRAMES*2] __attribute__((aligned(4096)));

static uint32_t mus_pos=0;
static bool mus_pronta=false;
static int  mus_bioma=-1, mus_bioma_actual=-1;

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
            case S_PASSO:   n=2600;  break;
            case S_ESCAVA:  n=3200;  break;
            case S_PASSARO: n=4200;  break;
            case S_PULO:    n=6000;  break;
            case S_ATERRA:  n=5000;  break;
            case S_COLOCAR: n=6500;  break;
            case S_RECOLHER:n=7000;  break;
            case S_MOB:     n=7500;  break;
            case S_AGUA:    n=8000;  break;
            case S_CRAFT:   n=10000; break;
            case S_PARTIR:  n=11000; break;
            case S_MODO:    n=10000; break;
            case S_TROVAO:  n=15000; break;
            case S_COMER:   n=8000;  break;
            case S_CURA:    n=9000;  break;
            default:        n=14000; break;
        }
        if(n>SFX_MAX) n=SFX_MAX;
        sfx_frames[s]=(uint32_t)n;

        float acc=0.0f, lp=0.0f;
        for(int i=0;i<n;i++){
            float t=(float)i/(float)n;
            float env=1.0f-t;
            float freq,val;
            switch(s){
                case S_PASSO:
                    freq=150.0f-60.0f*t;
                    lp=lp*0.6f+(frand()-0.5f)*0.4f;
                    val=lp*7000.0f*env*env; break;
                case S_ESCAVA:
                    freq=260.0f-120.0f*t;
                    lp=lp*0.7f+(frand()-0.5f)*0.3f;
                    val=(msin(acc)*0.3f+lp*0.7f)*6500.0f*env*env; break;
                case S_PASSARO:
                    freq=2200.0f+900.0f*msin(t*40.0f);
                    val=msin(acc)*6000.0f*env*env; break;
                case S_PULO:
                    freq=300.0f+380.0f*t;
                    val=msin(acc)*11000.0f*(1.0f-t*0.6f); break;
                case S_ATERRA:
                    freq=180.0f-100.0f*t;
                    lp=lp*0.55f+(frand()-0.5f)*0.45f;
                    val=(msin(acc)*0.4f+lp*0.6f)*11000.0f*env*env; break;
                case S_PARTIR:
                    freq=420.0f-300.0f*t;
                    lp=lp*0.65f+(frand()-0.5f)*0.35f;
                    val=(msin(acc)*0.35f+lp*0.65f)*14000.0f*env*env; break;
                case S_COLOCAR:
                    freq=240.0f-70.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.25f
                         +(frand()-0.5f)*0.15f)*12000.0f*env*env; break;
                case S_RECOLHER:{
                    int d=(int)(t*2.0f);
                    freq=(d==0)?740.0f:988.0f;
                    float loc=(t*2.0f)-(float)d;
                    val=msin(acc)*10000.0f*(1.0f-loc*0.4f); break;}
                case S_MOB:
                    freq=520.0f+240.0f*msin(t*22.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.7f)*0.4f)*9000.0f*env; break;
                case S_AGUA:
                    freq=520.0f-360.0f*t+120.0f*msin(t*30.0f);
                    lp=lp*0.75f+(frand()-0.5f)*0.25f;
                    val=(msin(acc)*0.5f+lp*0.5f)*9000.0f*env; break;
                case S_CRAFT:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.26f,1.59f};
                    freq=523.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)
                        *12000.0f*(1.0f-loc*0.3f); break;}
                case S_TROVAO:
                    freq=70.0f-40.0f*t;
                    lp=lp*0.85f+(frand()-0.5f)*0.15f;
                    val=(msin(acc)*0.3f+lp*0.7f)*18000.0f*env*env; break;
                case S_DANO:
                    freq=380.0f-260.0f*t;
                    val=(msin(acc)*0.6f+(frand()-0.5f)*0.4f)*15000.0f*env; break;
                case S_MORTE:
                    freq=620.0f-560.0f*t;
                    if(freq<40.0f) freq=40.0f;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*16000.0f*env; break;
                case S_MODO:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.335f,1.78f};
                    freq=440.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)
                        *12000.0f*(1.0f-loc*0.35f); break;}
                case S_NOVO:{
                    int d=(int)(t*5.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f};
                    freq=392.0f*m[d>4?4:d];
                    float loc=(t*5.0f)-(float)d;
                    val=msin(acc)*13000.0f*(1.0f-loc*0.3f); break;}
                                case S_COMER:
                    /* mastigar: dois pulsos abafados */
                    freq=180.0f+80.0f*msin(t*50.0f);
                    lp=lp*0.6f+(frand()-0.5f)*0.4f;
                    val=(msin(acc)*0.3f+lp*0.7f)*9000.0f*env
                        *(0.5f+0.5f*msin(t*40.0f));
                    break;
                case S_CURA:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.26f,1.5f};
                    freq=523.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.3f)
                        *10000.0f*(1.0f-loc*0.3f);
                    break;}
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

/* ---- musica: tema calmo, 8 transposicoes por bioma ---- */
#define MUS_BPM         76
#define MUS_PASSOS_COMP 8
#define MUS_COMPASSOS   16
#define MUS_TOTAL       (MUS_PASSOS_COMP*MUS_COMPASSOS)

static const int8_t mus_mel[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    { 12,-1,-1,-1,  9,-1,-1,-1 }, {  7,-1,-1,-1, -1,-1,-1,-1 },
    {  4,-1,-1,-1,  7,-1,-1,-1 }, {  9,-1,-1,-1, -1,-1,-1,-1 },
    { 12,-1,-1,-1, 14,-1,-1,-1 }, { 16,-1,-1,-1, 12,-1,-1,-1 },
    {  9,-1,-1,-1,  7,-1,-1,-1 }, {  4,-1,-1,-1, -1,-1,-1,-1 },
    {  7,-1,-1,-1, 12,-1,-1,-1 }, { 16,-1,-1,-1, -1,-1,-1,-1 },
    { 14,-1,-1,-1, 12,-1,-1,-1 }, {  9,-1,-1,-1, -1,-1,-1,-1 },
    { 11,-1,-1,-1, 14,-1,-1,-1 }, { 19,-1,-1,-1, 16,-1,-1,-1 },
    { 12,-1,-1,-1,  9,-1,-1,-1 }, {  7,-1,-1,-1, -1,-1,-1,-1 }
};
static const int8_t mus_baixo[MUS_COMPASSOS] = {
     0, 0,-5,-5,-3,-3,-5,-7, -5,-5, 0, 0,-3,-3,-5, 0
};
static const int8_t mus_pad[MUS_COMPASSOS] = {
     7, 7, 4, 4, 9, 9, 4, 2,  4, 4, 7, 7, 9, 9, 4, 7
};
static const int mus_transp[CF_NUM_BIOMAS] = { 0,-3,+5,+2,-7,+7,-5,-1 };

static float mus_freq(float base,int semitons){
    float f=base; int n=semitons,subir=1;
    if(n<0){ n=-n; subir=0; }
    for(int k=0;k<n;k++) f*= subir?1.059463094f:0.943874313f;
    return f;
}

static void Gerar_Musica(int bioma){
    if(bioma<0) bioma=0;
    if(bioma>=CF_NUM_BIOMAS) bioma=CF_NUM_BIOMAS-1;
    if(mus_pronta && mus_bioma==bioma) return;

    const float sr=48000.0f;
    const float passo_frames=(sr*60.0f)/((float)MUS_BPM*2.0f);
    float f_base=mus_freq(261.63f,mus_transp[bioma]);

    float am=0,ab=0,ap=0;
    float fm=f_base,fb=f_base*0.5f,fp=f_base;
    int mel_ant=-2,bx_ant=-2,pad_ant=-2;
    float env_m=0,env_b=0,env_p=0;

    for(int i=0;i<MUS_FRAMES;i++){
        float pos_f=(float)i/passo_frames;
        int pos=(int)pos_f;
        while(pos>=MUS_TOTAL) pos-=MUS_TOTAL;
        int comp=pos/MUS_PASSOS_COMP, sub=pos%MUS_PASSOS_COMP;

        int nm=mus_mel[comp][sub];
        if(nm!=mel_ant){
            if(nm>=0){ fm=mus_freq(f_base,nm); env_m=1.0f; }
            mel_ant=nm;
        }
        if(env_m>0.0f){
            env_m-=1.0f/(passo_frames*5.5f);
            if(env_m<0.0f) env_m=0.0f;
        }
        int nb=mus_baixo[comp];
        if(nb!=bx_ant){ fb=mus_freq(f_base,nb-12); env_b=1.0f; bx_ant=nb; }
        if(env_b>0.0f){
            env_b-=1.0f/(passo_frames*7.0f);
            if(env_b<0.0f) env_b=0.0f;
        }
        if(sub==0){
            int np=mus_pad[comp];
            if(np!=pad_ant||env_p<0.2f){
                fp=mus_freq(f_base,np); env_p=0.7f; pad_ant=np;
            }
        }
        if(env_p>0.0f){
            env_p-=1.0f/(passo_frames*6.0f);
            if(env_p<0.0f) env_p=0.0f;
        }

        am+=(2.0f*M_PI_F*fm)/sr; if(am>2.0f*M_PI_F) am-=2.0f*M_PI_F;
        ab+=(2.0f*M_PI_F*fb)/sr; if(ab>2.0f*M_PI_F) ab-=2.0f*M_PI_F;
        ap+=(2.0f*M_PI_F*fp)/sr; if(ap>2.0f*M_PI_F) ap-=2.0f*M_PI_F;

        float mel=msin(am)*0.72f+msin(am*2.0f)*0.16f+msin(am*3.0f)*0.06f;
        float baixo=msin(ab)*0.85f+msin(ab*2.0f)*0.10f;
        float pad=msin(ap)*0.5f+msin(ap*1.005f)*0.5f;
        float v=mel*env_m*0.38f+baixo*env_b*0.26f+pad*env_p*0.14f;

        float tg=(float)i/(float)MUS_FRAMES;
        if(tg<0.004f) v*=tg/0.004f;
        else if(tg>0.996f) v*=(1.0f-tg)/0.004f;

        int16_t sv=(int16_t)(v*7600.0f);
        g_musica[i*2]=sv;
        g_musica[i*2+1]=(int16_t)((int32_t)sv*92/100);
    }
    mus_pos=0; mus_pronta=true; mus_bioma=bioma;
}

static float Vol_Do_Evento(int id){
    switch(id){
        case S_PASSO: case S_ATERRA: return CFG_VOL_PASSO/100.0f;
        case S_PULO:    return CFG_VOL_PULO/100.0f;
        case S_PARTIR: case S_ESCAVA: return CFG_VOL_PARTIR/100.0f;
        case S_COLOCAR: return CFG_VOL_COLOCAR/100.0f;
        case S_RECOLHER:return CFG_VOL_RECOLHER/100.0f;
        case S_AGUA:    return CFG_VOL_AGUA/100.0f;
        case S_DANO: case S_MORTE: return CFG_VOL_DANO/100.0f;
        case S_MOB: case S_PASSARO: return CFG_VOL_MOB/100.0f;
        case S_MODO: case S_NOVO: case S_CRAFT: return CFG_VOL_MOB/100.0f;
        case S_TROVAO:  return CFG_VOL_DANO/100.0f;
        case S_COMER: case S_CURA: return CFG_VOL_RECOLHER/100.0f;
        default:        return 0.80f;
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
    if(pausado) mus_vol*=0.35f;
    if(morte_timer>0) mus_vol*=0.30f;
    if(g_p.na_agua) mus_vol*=0.70f;
    if(g_clima==CL_TEMPESTADE) mus_vol*=0.65f;
    if(g_craft_aberto) mus_vol*=0.55f;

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
   [9] ACESSO AO MUNDO
============================================================================ */

static inline int Cel(int c,int r){
    if(c<0||c>=WORLD_COLS) return B_BEDROCK;
    if(r<0) return B_AR;
    if(r>=WORLD_ROWS) return B_BEDROCK;
    return g_tipo[r][c];
}
static inline void Set(int c,int r,int t){
    if(c<0||c>=WORLD_COLS||r<0||r>=WORLD_ROWS) return;
    g_tipo[r][c]=(uint8_t)t;
    if(t!=B_AGUA) g_agua_n[r][c]=0;
    else if(g_agua_n[r][c]==0) g_agua_n[r][c]=8;
}
static inline bool Solida(int t){
    if(t<0||t>=N_BLOCOS) return false;
    return g_blocos[t].solido!=0;
}
static int Bioma_Em(int c){
    if(c<0) c=0;
    if(c>=WORLD_COLS) c=WORLD_COLS-1;
    return g_bioma_col[c];
}

static void Verificar_Musica_Bioma(void){
    int b=Bioma_Em((int)(g_p.x/TILE));
    if(b!=mus_bioma_actual){
        mus_bioma_actual=b;
        Gerar_Musica(b);
    }
}

/* ============================================================================
   [10] GERACAO DO MUNDO
============================================================================ */

static void Gerar_Biomas(void){
    for(int c=0;c<WORLD_COLS;c++){
        uint32_t h=hash2((uint32_t)(c/64),777u,semente);
        g_bioma_col[c]=(uint8_t)(h%CF_NUM_BIOMAS);
    }
}

static int Altura_Em(int c){
    const Bioma* B=&g_biomas[Bioma_Em(c)];
    float n1=ruido1(c,64,semente);
    float n2=ruido1(c,17,semente^0x9E3779B9u);
    float n=n1*0.72f+n2*0.28f;
    int alt=SURFACE_BASE-(int)((n-0.5f)*2.0f*(float)B->amplitude);
    if(alt<8) alt=8;
    if(alt>WORLD_ROWS-20) alt=WORLD_ROWS-20;
    return alt;
}

static void Gerar_Terreno(void){
    for(int r=0;r<WORLD_ROWS;r++)
        for(int c=0;c<WORLD_COLS;c++){
            g_tipo[r][c]=B_AR; g_agua_n[r][c]=0;
        }

    for(int c=0;c<WORLD_COLS;c++){
        const Bioma* B=&g_biomas[Bioma_Em(c)];
        int sup=Altura_Em(c);
        g_altura[c]=(int16_t)sup;
        for(int r=sup;r<WORLD_ROWS;r++){
            int prof=r-sup,t;
            if(r>=WORLD_ROWS-2) t=B_BEDROCK;
            else if(prof==0)    t=B->superficie;
            else if(prof<4)     t=B->subsolo;
            else                t=B_PEDRA;
            g_tipo[r][c]=(uint8_t)t;
        }
        if(B->agua){
            for(int r=SEA_LEVEL;r<sup;r++)
                if(g_tipo[r][c]==B_AR){
                    g_tipo[r][c]=B_AGUA; g_agua_n[r][c]=8;
                }
        }
    }
}

static void Gerar_Cavernas(void){
    for(int c=2;c<WORLD_COLS-2;c++){
        int sup=g_altura[c];
        for(int r=sup+5;r<WORLD_ROWS-3;r++){
            float n=ruido2(c,r,11,semente^0x51ED2701u);
            float n2=ruido2(c,r,23,semente^0x2545F491u);
            float v=n*0.6f+n2*0.4f;
            int prof=r-sup;
            float limiar=(prof>20&&prof<60)?0.58f:0.62f;
            if(v>limiar) g_tipo[r][c]=B_AR;
        }
    }
}

static void Gerar_Minerios(void){
    for(int c=1;c<WORLD_COLS-1;c++){
        int sup=g_altura[c];
        for(int r=sup+4;r<WORLD_ROWS-2;r++){
            if(g_tipo[r][c]!=B_PEDRA) continue;
            int prof=r-sup;
            uint32_t h=hash2((uint32_t)c,(uint32_t)r,semente^0xABCD1234u);
            int sorte=(int)(h%1000),tipo=-1;
            if(prof>60&&sorte<8)       tipo=B_DIAMANTE;
            else if(prof>40&&sorte<18) tipo=B_OURO;
            else if(prof>18&&sorte<48) tipo=B_FERRO;
            else if(prof>6&&sorte<95)  tipo=B_CARVAO;
            if(tipo>=0){
                g_tipo[r][c]=(uint8_t)tipo;
                int nv=1+(int)((h>>10)%3);
                for(int k=0;k<nv;k++){
                    int dc=(int)((h>>(k*3+4))&3)-1;
                    int dr=(int)((h>>(k*3+7))&3)-1;
                    int nc=c+dc,nr=r+dr;
                    if(nc>0&&nc<WORLD_COLS-1&&nr>sup+3&&nr<WORLD_ROWS-2)
                        if(g_tipo[nr][nc]==B_PEDRA) g_tipo[nr][nc]=(uint8_t)tipo;
                }
            }
        }
    }
}

static void Arvore(int c,int sup,int alta){
    if(c<2||c>=WORLD_COLS-2) return;
    int topo=sup-alta;
    if(topo<4) return;
    for(int r=topo;r<sup;r++) Set(c,r,B_MADEIRA);
    for(int dr=-2;dr<=1;dr++){
        int rr=topo+dr;
        if(rr<1) continue;
        int larg=(dr==-2)?1:2;
        for(int dc=-larg;dc<=larg;dc++){
            if(dc==0&&dr>=0) continue;
            int cc=c+dc;
            if(cc<0||cc>=WORLD_COLS) continue;
            if(Cel(cc,rr)==B_AR) Set(cc,rr,B_FOLHA);
        }
    }
    Set(c,topo-1,B_FOLHA);
}

static void Gerar_Arvores(void){
    for(int c=3;c<WORLD_COLS-3;c++){
        const Bioma* B=&g_biomas[Bioma_Em(c)];
        if(B->arvores<=0) continue;
        int sup=g_altura[c];
        int t=Cel(c,sup);
        if(t!=B_RELVA&&t!=B_AREIA&&t!=B_NEVE) continue;
        if(Cel(c,sup-1)!=B_AR) continue;
        uint32_t h=hash2((uint32_t)c,999u,semente^0x7F4A7C15u);
        if((int)(h%100)>=B->arvores) continue;
        bool perto=false;
        for(int k=1;k<=2;k++)
            if(Cel(c-k,sup-1)==B_MADEIRA||Cel(c-k,sup-2)==B_MADEIRA) perto=true;
        if(perto) continue;
        Arvore(c,sup,4+(int)((h>>8)%4));
    }
}

/* ============================================================================
   [11] CRIATURAS — geracao e comportamento
============================================================================ */

static void Mob_Add(int tipo,float x,float y){
    for(int i=0;i<MAX_MOBS;i++){
        if(g_mob[i].ativo) continue;
        g_mob[i].tipo=tipo;
        g_mob[i].x=x; g_mob[i].y=y;
        g_mob[i].vx=0; g_mob[i].vy=0;
        g_mob[i].ativo=true;
        g_mob[i].dir=(frand()<0.5f)?-1:1;
        g_mob[i].anim=rand_int(60);
        g_mob[i].timer=0;
        g_mob[i].salto_cool=rand_int(60);
        g_mob[i].vida=(tipo==MOB_SLIME)?3:2;
        g_mob[i].fugindo=false;
        return;
    }
}

static void Gerar_Mobs(void){
    for(int i=0;i<MAX_MOBS;i++) g_mob[i].ativo=false;

    /* distribui pelo mundo, dois por regiao de bioma */
    for(int reg=0;reg<WORLD_COLS/64;reg++){
        int c0=reg*64+8;
        int b=Bioma_Em(c0+16);
        int tipo=g_biomas[b].mob_tipo;
        for(int k=0;k<2;k++){
            int c=c0+rand_int(48);
            if(c<2||c>=WORLD_COLS-2) continue;
            int sup=g_altura[c];
            if(!Solida(Cel(c,sup))) continue;
            if(Cel(c,sup-1)!=B_AR) continue;
            int t=tipo;
            /* variedade: 30% de outro tipo pacifico */
            if(frand()<0.30f) t=rand_int(4);
            if(t==MOB_MORCEGO){
                /* morcegos nas cavernas */
                int r=sup+8+rand_int(20);
                if(r<WORLD_ROWS-3 && Cel(c,r)==B_AR)
                    Mob_Add(t,(float)(c*TILE),(float)(r*TILE));
            } else {
                Mob_Add(t,(float)(c*TILE),(float)((sup-1)*TILE));
            }
        }
    }
}

static void Update_Mobs(void){
    float grav=(float)CFG_DEF_GRAV/100.0f;
    float pcx=g_p.x+g_p.w*0.5f, pcy=g_p.y+g_p.h*0.5f;

    for(int i=0;i<MAX_MOBS;i++){
        Mob* m=&g_mob[i];
        if(!m->ativo) continue;

        /* so actualiza perto da camara */
        if(m->x<cam_x-TILE*4 || m->x>cam_x+GW+TILE*4) continue;

        const TipoMob* T=&g_mobs_t[m->tipo];
        m->anim++; m->timer++;
        if(m->salto_cool>0) m->salto_cool--;

        float dx=pcx-(m->x+T->w*0.5f);
        float dy=pcy-(m->y+T->h*0.5f);
        float dist=fabsf_(dx);
        if(fabsf_(dy)>dist) dist=fabsf_(dy);

        /* reage ao jogador */
        if(T->hostil && dist<TILE*7){
            m->dir=(dx>0)?1:-1;
            m->fugindo=false;
        } else if(!T->hostil && dist<TILE*3){
            m->dir=(dx>0)?-1:1;      /* foge */
            m->fugindo=true;
        } else {
            m->fugindo=false;
            if(m->timer>90+rand_int(80)){
                m->timer=0;
                if(frand()<0.4f) m->dir=-m->dir;
            }
        }

        float vel=T->vel*(m->fugindo?1.7f:1.0f);

        if(T->voa){
            /* morcego: voo errante, persegue se perto */
            m->vx=m->dir*vel;
            m->vy=msin((float)m->anim*0.08f)*1.2f;
            if(T->hostil && dist<TILE*6) m->vy += (dy>0)?0.6f:-0.6f;

            float nx=m->x+m->vx, ny=m->y+m->vy;
            int cc,cr;
            if(!Ret_Solido(nx,m->y,T->w,T->h,&cc,&cr)) m->x=nx;
            else m->dir=-m->dir;
            if(!Ret_Solido(m->x,ny,T->w,T->h,&cc,&cr)) m->y=ny;
        } else {
            /* terrestre: gravidade, salta obstaculos */
            m->vx=m->dir*vel;
            m->vy+=grav;
            if(m->vy>QUEDA_MAX_C) m->vy=QUEDA_MAX_C;

            int cc,cr;
            float nx=m->x+m->vx;
            if(Ret_Solido(nx,m->y,T->w,T->h,&cc,&cr)){
                /* tenta saltar o degrau */
                bool chao=!Ret_Solido(m->x,m->y+2,T->w,T->h,&cc,&cr);
                if(chao && m->salto_cool==0){
                    m->vy=-7.5f;
                    m->salto_cool=25;
                } else {
                    m->dir=-m->dir;
                    m->vx=0;
                }
            } else m->x=nx;

            float ny=m->y+m->vy;
            if(Ret_Solido(m->x,ny,T->w,T->h,&cc,&cr)){
                if(m->vy>0){
                    m->y=(float)(cr*TILE-T->h);
                    /* coelho e slime saltam periodicamente */
                    if((m->tipo==MOB_COELHO||m->tipo==MOB_SLIME)
                       && m->salto_cool==0){
                        m->vy=-6.5f;
                        m->salto_cool=30+rand_int(40);
                    } else m->vy=0;
                } else {
                    m->y=(float)((cr+1)*TILE);
                    m->vy=0;
                }
            } else m->y=ny;

            /* nao sai do mundo */
            if(m->x<TILE) { m->x=TILE; m->dir=1; }
            if(m->x>(WORLD_COLS-2)*TILE){ m->x=(float)((WORLD_COLS-2)*TILE); m->dir=-1; }
            if(m->y>WORLD_ROWS*TILE+40){ m->ativo=false; continue; }
        }

        /* contacto com o jogador */
        if(morte_timer==0 && g_p.invenc==0){
            if(fabsf_((m->x+T->w*0.5f)-pcx)<(T->w+g_p.w)*0.45f &&
               fabsf_((m->y+T->h*0.5f)-pcy)<(T->h+g_p.h)*0.45f){
                if(T->hostil){
                    Machucar(T->dano);
                    m->dir=-m->dir;
                } else if(g_p.vy>1.0f && (g_p.y+g_p.h)-m->y<TILE*0.6f){
                    /* pisao: mata a criatura */
                    m->ativo=false;
                    mobs_mortos++;
                    g_p.vy=-7.0f;
                    Spawn_Parts(GX+m->x-(float)cam_ix+T->w*0.5f,
                                GY+m->y-(float)cam_iy+T->h*0.5f,T->cor,10);
                    Tocar(S_MOB,1);
                    if(g_modo==MODO_SOBREVIV){
                        /* carne de porco/ovelha/vaca, pena de galinha */
                        if(m->tipo==MOB_PORCO || m->tipo==MOB_OVELHA)
                            Inv_Add(B_CARNE,2);
                        else if(m->tipo==MOB_COELHO)
                            Inv_Add(B_CARNE,1);
                        else
                            Inv_Add(B_MACA,1);   /* simbolico: fruta */
                    }
                }
            }
        }

        /* som ocasional */
        if(rand_int(600)==0 && dist<TILE*10) Tocar(S_MOB,0);
    }
}

/* ============================================================================
   [12] AGUA CORRENTE — simulacao celular
   
   Regras simples, uma passagem por varios frames:
     1. se abaixo esta vazio -> desce
     2. senao espalha para os lados vazios
     3. nivel diminui ao espalhar; a 0 evapora
   
   So processa a janela visivel mais margem, para ser barato.
============================================================================ */

static void Update_Agua(void){
    if((tick%4)!=0) return;

    int c0=(cam_ix/TILE)-6, c1=c0+VIEW_COLS+13;
    int r0=(cam_iy/TILE)-4, r1=r0+VIEW_ROWS+9;
    if(c0<1)c0=1; if(c1>WORLD_COLS-1)c1=WORLD_COLS-1;
    if(r0<0)r0=0; if(r1>WORLD_ROWS-1)r1=WORLD_ROWS-1;

    /* de baixo para cima, para a agua cair correctamente */
    for(int r=r1;r>=r0;r--){
        for(int c=c0;c<c1;c++){
            if(g_tipo[r][c]!=B_AGUA) continue;
            int nv=g_agua_n[r][c];
            if(nv==0) nv=8;

            /* 1. desce */
            if(r+1<WORLD_ROWS && g_tipo[r+1][c]==B_AR){
                g_tipo[r+1][c]=B_AGUA;
                g_agua_n[r+1][c]=8;
                /* a fonte (nivel 8) permanece; escoamento reduz */
                if(nv<8){
                    g_agua_n[r][c]=0;
                    g_tipo[r][c]=B_AR;
                }
                continue;
            }
            /* agua sobre agua: nao empilha alem do nivel */
            if(r+1<WORLD_ROWS && g_tipo[r+1][c]==B_AGUA
               && g_agua_n[r+1][c]<8){
                int cabe=8-g_agua_n[r+1][c];
                int move=(nv<cabe)?nv:cabe;
                g_agua_n[r+1][c]+=move;
                if(nv<=move && nv<8){
                    g_tipo[r][c]=B_AR; g_agua_n[r][c]=0;
                } else g_agua_n[r][c]=nv-move;
                continue;
            }

            /* 2. espalha lateralmente se tem nivel suficiente */
            if(nv<=1) continue;
            int lados[2]={c-1,c+1};
            for(int k=0;k<2;k++){
                int cc=lados[k];
                if(cc<1||cc>=WORLD_COLS-1) continue;
                if(g_tipo[r][cc]==B_AR){
                    g_tipo[r][cc]=B_AGUA;
                    g_agua_n[r][cc]=(uint8_t)(nv-1);
                    if(nv<8){
                        g_agua_n[r][c]=(uint8_t)(nv-1);
                        if(g_agua_n[r][c]<=1){
                            g_tipo[r][c]=B_AR; g_agua_n[r][c]=0;
                        }
                    }
                    break;
                }
            }
        }
    }
}

/* ============================================================================
   [13] ILUMINACAO
============================================================================ */

static void Recalcular_Luz(void){
    for(int c=0;c<WORLD_COLS;c++){
        int nivel=15;
        for(int r=0;r<WORLD_ROWS;r++){
            int t=g_tipo[r][c];
            if(Solida(t)&&t!=B_VIDRO&&t!=B_FOLHA){
                nivel-=3; if(nivel<0) nivel=0;
            } else if(t==B_FOLHA){
                nivel-=2; if(nivel<0) nivel=0;
            } else if(t==B_AGUA){
                nivel-=1; if(nivel<0) nivel=0;
            }
            if(g_blocos[t].emite_luz>nivel) nivel=g_blocos[t].emite_luz;
            g_luz[r][c]=(uint8_t)nivel;
        }
    }
    for(int p=0;p<5;p++){
        if(p%2==0){
            for(int r=0;r<WORLD_ROWS;r++)
                for(int c=1;c<WORLD_COLS;c++){
                    int v=g_luz[r][c-1]-1;
                    if(v>g_luz[r][c]) g_luz[r][c]=(uint8_t)v;
                }
            for(int r=1;r<WORLD_ROWS;r++)
                for(int c=0;c<WORLD_COLS;c++){
                    int v=g_luz[r-1][c]-1;
                    if(v>g_luz[r][c]) g_luz[r][c]=(uint8_t)v;
                }
        } else {
            for(int r=0;r<WORLD_ROWS;r++)
                for(int c=WORLD_COLS-2;c>=0;c--){
                    int v=g_luz[r][c+1]-1;
                    if(v>g_luz[r][c]) g_luz[r][c]=(uint8_t)v;
                }
            for(int r=WORLD_ROWS-2;r>=0;r--)
                for(int c=0;c<WORLD_COLS;c++){
                    int v=g_luz[r+1][c]-1;
                    if(v>g_luz[r][c]) g_luz[r][c]=(uint8_t)v;
                }
        }
    }
    luz_suja=false;
}

/* ============================================================================
   [14] CLIMA E ATMOSFERA
============================================================================ */

static void Init_Atmosfera(void){
    g_n_nuv=10;
    for(int i=0;i<g_n_nuv;i++){
        g_nuv[i].x=frand()*(float)(GW+240)-120.0f;
        g_nuv[i].y=(float)(10+rand_int(110));
        g_nuv[i].w=(float)(44+rand_int(58));
        g_nuv[i].vel=0.04f+frand()*0.13f;
        g_nuv[i].tipo=rand_int(3);
    }
    g_n_est=CF_MAX_ESTRELAS;
    for(int i=0;i<g_n_est;i++){
        g_est[i].x=frand()*(float)GW;
        g_est[i].y=frand()*(float)(GH*0.55f);
        g_est[i].fase=rand_int(240);
        g_est[i].brilho=40+rand_int(60);
    }

    g_n_chuva=MAX_CHUVA;
    for(int i=0;i<g_n_chuva;i++){
        g_chuva[i].x=frand()*(float)(GW+120)-60.0f;
        g_chuva[i].y=frand()*(float)GH;
        g_chuva[i].vy=7.0f+frand()*5.0f;
        g_chuva[i].vx=-1.6f-frand()*1.2f;
        g_chuva[i].comp=6+rand_int(8);
    }
    g_n_flo=MAX_FLOCOS;
    for(int i=0;i<g_n_flo;i++){
        int cam=i%3;
        g_flo[i].cam=cam;
        g_flo[i].x=frand()*(float)GW;
        g_flo[i].y=frand()*(float)GH;
        g_flo[i].vy=0.5f+(float)cam*0.7f+frand()*0.4f;
        g_flo[i].vx=(frand()-0.5f)*0.5f;
        g_flo[i].tam=1+cam;
    }
    for(int i=0;i<MAX_FUMACA;i++) g_fum[i].vida=0;

    /* passarinhos em bandos */
    g_n_ave=5;
    for(int i=0;i<g_n_ave;i++){
        g_ave[i].x=frand()*(float)GW;
        g_ave[i].y=(float)(24+rand_int(100));
        g_ave[i].vx=(frand()<0.5f?-1.0f:1.0f)*(0.30f+frand()*0.45f);
        g_ave[i].fase=frand()*2.0f*M_PI_F;
        g_ave[i].tam=3+rand_int(3);
        g_ave[i].n=2+rand_int(4);
    }

    g_clima=CL_LIMPO;
    g_clima_timer=600;
    g_relampago=0;
    g_relampago_cool=200+rand_int(200);
}

static void Update_Clima(void){
    if(g_clima_timer>0){ g_clima_timer--; return; }

    int b=Bioma_Em((int)(g_p.x/TILE));
    int base=g_biomas[b].clima;
    /* 60% do tempo o clima do bioma, 40% limpo */
    g_clima = (frand()<0.60f) ? base : CL_LIMPO;
    /* de noite a tempestade e mais provavel */
    if(Luz_Global()<40 && frand()<0.30f) g_clima=CL_TEMPESTADE;
    g_clima_timer=900+rand_int(1200);

    if(g_clima==CL_TEMPESTADE) Msg("TEMPESTADE A CHEGAR");
    else if(g_clima==CL_CHUVA) Msg("COMECOU A CHOVER");
    else if(g_clima==CL_NEVE)   Msg("ESTA A NEVAR");
}

static void Update_Atmosfera(void){
    for(int i=0;i<g_n_nuv;i++){
        float v=g_nuv[i].vel*((g_clima==CL_TEMPESTADE)?2.4f:1.0f);
        g_nuv[i].x-=v;
        float lim=g_nuv[i].w+140.0f;
        if(g_nuv[i].x<-lim) g_nuv[i].x=(float)GW+90.0f+frand()*70.0f;
    }
    for(int i=0;i<g_n_est;i++){
        g_est[i].fase++;
        if(g_est[i].fase>=240) g_est[i].fase=0;
    }

    if(g_clima==CL_CHUVA||g_clima==CL_TEMPESTADE){
        float vento=g_p.vx*0.06f;
        float mult=(g_clima==CL_TEMPESTADE)?1.5f:1.0f;
        for(int i=0;i<g_n_chuva;i++){
            g_chuva[i].y+=g_chuva[i].vy*mult;
            g_chuva[i].x+=g_chuva[i].vx*mult-vento;
            if(g_chuva[i].y>(float)GH){
                g_chuva[i].y=-12.0f;
                g_chuva[i].x=frand()*(float)(GW+120)-20.0f;
            }
            if(g_chuva[i].x<-70.0f) g_chuva[i].x=(float)GW+40.0f;
        }
    }
    if(g_clima==CL_NEVE){
        float vento=g_p.vx*0.10f;
        for(int i=0;i<g_n_flo;i++){
            g_flo[i].y+=g_flo[i].vy;
            g_flo[i].x+=g_flo[i].vx-vento;
            if(g_flo[i].y>(float)GH){
                g_flo[i].y=-4.0f; g_flo[i].x=frand()*(float)GW;
            }
            if(g_flo[i].x<-6.0f) g_flo[i].x=(float)GW+4.0f;
            if(g_flo[i].x>(float)GW+6) g_flo[i].x=-4.0f;
        }
    }

    if(g_clima==CL_TEMPESTADE){
        if(g_relampago>0) g_relampago--;
        if(g_relampago_cool>0) g_relampago_cool--;
        else {
            g_relampago=3+rand_int(4);
            g_relampago_cool=180+rand_int(320);
            Tocar(S_TROVAO,2);
            flash=4;
        }
    }

    /* passarinhos: so de dia e com tempo limpo */
    for(int i=0;i<g_n_ave;i++){
        g_ave[i].x+=g_ave[i].vx;
        g_ave[i].fase+=0.14f;
        if(g_ave[i].fase>2.0f*M_PI_F) g_ave[i].fase-=2.0f*M_PI_F;
        g_ave[i].y+=msin(g_ave[i].fase*0.35f)*0.22f;
        if(g_ave[i].x<-40.0f) g_ave[i].x=(float)GW+30.0f;
        if(g_ave[i].x>(float)GW+40) g_ave[i].x=-30.0f;
        if(g_ave[i].y<16.0f) g_ave[i].y=16.0f;
        if(g_ave[i].y>140.0f) g_ave[i].y=140.0f;
    }
    if(rand_int(900)==0 && Luz_Global()>60 && g_clima==CL_LIMPO)
        Tocar(S_PASSARO,0);

    /* fumo das fogueiras visiveis */
    if((tick%8)==0){
        int c0=(cam_ix/TILE), c1=c0+VIEW_COLS+1;
        int r0=(cam_iy/TILE), r1=r0+VIEW_ROWS+1;
        if(c0<0)c0=0; if(c1>WORLD_COLS)c1=WORLD_COLS;
        if(r0<0)r0=0; if(r1>WORLD_ROWS)r1=WORLD_ROWS;
        for(int r=r0;r<r1;r++)
            for(int c=c0;c<c1;c++)
                if(g_tipo[r][c]==B_FOGUEIRA){
                    for(int k=0;k<MAX_FUMACA;k++){
                        if(g_fum[k].vida>0) continue;
                        g_fum[k].x=GX+(float)(c*TILE+TILE/2)-(float)cam_ix;
                        g_fum[k].y=GY+(float)(r*TILE)-(float)cam_iy;
                        g_fum[k].vy=-0.5f-frand()*0.4f;
                        g_fum[k].vida=40+rand_int(30);
                        g_fum[k].tam=2+rand_int(3);
                        break;
                    }
                }
    }
    for(int i=0;i<MAX_FUMACA;i++){
        if(g_fum[i].vida<=0) continue;
        g_fum[i].y+=g_fum[i].vy;
        g_fum[i].x+=msin((float)g_fum[i].vida*0.10f)*0.3f;
        g_fum[i].vida--;
    }
}

static float Frac_Dia(void){ return (float)dia_timer/(float)CFG_DIA_FRAMES; }

static int Luz_Global(void){
    float f=Frac_Dia(),v;
    if(f<0.20f)      v=0.18f;
    else if(f<0.30f) v=0.18f+(f-0.20f)/0.10f*0.82f;
    else if(f<0.70f) v=1.0f;
    else if(f<0.80f) v=1.0f-(f-0.70f)/0.10f*0.82f;
    else             v=0.18f;
    int r=(int)(v*100.0f);
    if(g_clima==CL_CHUVA) r=r*75/100;
    if(g_clima==CL_TEMPESTADE) r=r*55/100;
    if(g_clima==CL_NEVE) r=r*88/100;
    return r;
}

/* ============================================================================
   [15] COLISAO E PARTICULAS
============================================================================ */

static bool Ret_Solido(float x,float y,int w,int h,int* cc,int* cr){
    int c0=(int)(x/TILE),c1=(int)((x+w-1)/TILE);
    int r0=(int)(y/TILE),r1=(int)((y+h-1)/TILE);
    for(int r=r0;r<=r1;r++)
        for(int c=c0;c<=c1;c++)
            if(Solida(Cel(c,r))){ if(cc)*cc=c; if(cr)*cr=r; return true; }
    return false;
}
static bool Toca_Agua(float x,float y,int w,int h){
    int c0=(int)(x/TILE),c1=(int)((x+w-1)/TILE);
    int r0=(int)(y/TILE),r1=(int)((y+h-1)/TILE);
    for(int r=r0;r<=r1;r++)
        for(int c=c0;c<=c1;c++)
            if(Cel(c,r)==B_AGUA) return true;
    return false;
}
static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    for(int k=0;k<n;k++)
        for(int i=0;i<CF_MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*3.2f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.4f;
            g_parts[i].vida=12+rand_int(16);
            g_parts[i].cor=cor;
            break;
        }
}
static void Update_Parts(void){
    for(int i=0;i<CF_MAX_PARTS;i++){
        PartC* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.22f; p->dx*=0.98f;
        p->vida--;
    }
}

/* ============================================================================
   [16] INVENTARIO E CRAFTING
============================================================================ */

static void Inv_Limpar(void){
    for(int i=0;i<CF_INV_SLOTS;i++){ g_inv[i].tipo=B_AR; g_inv[i].qtd=0; }
}
static void Inv_Criativo(void){
    static const int pal[CF_INV_SLOTS]={
        B_RELVA,B_TERRA,B_PEDRA,B_TABUA,B_MADEIRA,
        B_VIDRO,B_TOCHA,B_FOGUEIRA,B_AGUA
    };
    for(int i=0;i<CF_INV_SLOTS;i++){
        g_inv[i].tipo=pal[i]; g_inv[i].qtd=CF_INV_STACK;
    }
    g_tem_balde=true;
}
static bool Inv_Add(int tipo,int n){
    if(tipo<=B_AR||tipo>=N_BLOCOS) return false;
    if(!g_blocos[tipo].recolhivel) return false;
    for(int i=0;i<CF_INV_SLOTS;i++){
        if(g_inv[i].tipo==tipo && g_inv[i].qtd<CF_INV_STACK){
            int cabe=CF_INV_STACK-g_inv[i].qtd;
            int poe=(n<cabe)?n:cabe;
            g_inv[i].qtd+=poe; n-=poe;
            if(n<=0) return true;
        }
    }
    for(int i=0;i<CF_INV_SLOTS;i++){
        if(g_inv[i].tipo==B_AR||g_inv[i].qtd<=0){
            g_inv[i].tipo=tipo;
            g_inv[i].qtd=(n<CF_INV_STACK)?n:CF_INV_STACK;
            return true;
        }
    }
    return false;
}
static bool Inv_Gastar(int slot){
    if(g_modo==MODO_CRIATIVO) return true;
    if(slot<0||slot>=CF_INV_SLOTS) return false;
    if(g_inv[slot].tipo==B_AR||g_inv[slot].qtd<=0) return false;
    g_inv[slot].qtd--;
    if(g_inv[slot].qtd<=0) g_inv[slot].tipo=B_AR;
    return true;
}
static int Inv_Contar(int tipo){
    int n=0;
    for(int i=0;i<CF_INV_SLOTS;i++)
        if(g_inv[i].tipo==tipo) n+=g_inv[i].qtd;
    return n;
}
static bool Inv_Consumir(int tipo,int qtd){
    if(g_modo==MODO_CRIATIVO) return true;
    if(Inv_Contar(tipo)<qtd) return false;
    for(int i=0;i<CF_INV_SLOTS && qtd>0;i++){
        if(g_inv[i].tipo!=tipo) continue;
        int tira=(g_inv[i].qtd<qtd)?g_inv[i].qtd:qtd;
        g_inv[i].qtd-=tira; qtd-=tira;
        if(g_inv[i].qtd<=0) g_inv[i].tipo=B_AR;
    }
    return true;
}

static bool Receita_Possivel(int i){
    if(i<0||i>=NUM_RECEITAS) return false;
    const Receita* R=&g_rec[i];
    if(g_modo==MODO_CRIATIVO) return true;
    if(R->in_tipo!=B_AR && Inv_Contar(R->in_tipo)<R->in_qtd) return false;
    if(R->in2_tipo!=B_AR && Inv_Contar(R->in2_tipo)<R->in2_qtd) return false;
    return true;
}

static void Craft_Executar(int i){
    if(!Receita_Possivel(i)){ Msg("FALTAM MATERIAIS"); return; }
    const Receita* R=&g_rec[i];

    if(i==6){   /* balde: caso especial, nao e bloco */
        if(!Inv_Consumir(R->in_tipo,R->in_qtd)) return;
        g_tem_balde=true;
        Msg("BALDE DE AGUA PRONTO — TECLA B");
        Tocar(S_CRAFT,1);
        itens_criados++;
        return;
    }

    if(!Inv_Consumir(R->in_tipo,R->in_qtd)) return;
    if(R->in2_tipo!=B_AR && !Inv_Consumir(R->in2_tipo,R->in2_qtd)) return;
    Inv_Add(R->out_tipo,R->out_qtd);
    itens_criados++;
    Msg(R->nome);
    Tocar(S_CRAFT,1);
}

/* ============================================================================
   [17] NASCIMENTO E MORTE
============================================================================ */

static void Escolher_Nascimento(void){
    int c=WORLD_COLS/4;
    for(int tent=0;tent<80;tent++){
        int sup=g_altura[c];
        if(Solida(Cel(c,sup))&&Cel(c,sup-1)==B_AR&&Cel(c,sup-2)==B_AR){
            spawn_x=(float)(c*TILE+2);
            spawn_y=(float)((sup-2)*TILE);
            return;
        }
        c=(c+7)%WORLD_COLS;
        if(c<4) c=4;
    }
    spawn_x=(float)(WORLD_COLS*TILE/4);
    spawn_y=(float)((SURFACE_BASE-3)*TILE);
}

static void Nascer(void){
    g_p.x=spawn_x; g_p.y=spawn_y;
    g_p.vx=0; g_p.vy=0;
    g_p.w=TILE-8; g_p.h=TILE+TILE/2-2;
    g_p.face=1;
    g_p.no_chao=false;
    g_p.na_agua=false;
    g_p.voando=(g_modo==MODO_CRIATIVO);
    g_p.coyote=0; g_p.jump_buf=JUMP_BUF_C;
    g_p.pulando=false;
    g_p.invenc=60; g_p.vida=CFG_VIDA_MAX; g_p.ar=600;
    g_fome=FOME_MAX;              /* <<< acrescentar */
    g_fome_cont=0; g_regen_cont=0; g_fome_dano_cont=0;
    g_p.queda_inicio=g_p.y;
    morte_timer=0;
}

static void Morrer(void){
    if(morte_timer>0) return;
    morte_timer=CFG_MORTE_FRAMES;
    g_p.vy=-8.0f; g_p.vx=0;
    shake=12; flash=8;
    Msg("VOLTA AO NASCIMENTO");
    Tocar(S_MORTE,2);
}

static void Machucar(int dano){
    if(g_modo==MODO_CRIATIVO) return;
    if(g_p.invenc>0||morte_timer>0) return;
    g_p.vida-=dano;
    g_p.invenc=CFG_INVENC_FRAMES;
    flash=6; shake=4;
    Tocar(S_DANO,2);
    if(g_p.vida<=0){ g_p.vida=0; Morrer(); }
}

/* ============================================================================
   [18] MOVIMENTO DO JOGADOR
============================================================================ */

static void Mover_Jogador(void){
    static int passo_cool=0;
    static bool era_chao_ant=false, era_agua_ant=false;

    float alvo=0;
    if(k_esq) alvo-=1;
    if(k_dir) alvo+=1;

    bool voando=g_p.voando && g_modo==MODO_CRIATIVO;

    if(voando){
        float vv=k_corre?8.0f:4.2f;
        g_p.vx=alvo*vv;
        g_p.vy=0;
        if(k_cima)  g_p.vy=-vv;
        if(k_baixo) g_p.vy= vv;
        if(alvo!=0){ g_p.face=(alvo>0)?1:-1; g_p.anim++; }

        float nx=g_p.x+g_p.vx, ny=g_p.y+g_p.vy;
        if(nx<0) nx=0;
        if(nx>WORLD_COLS*TILE-g_p.w) nx=(float)(WORLD_COLS*TILE-g_p.w);
        if(ny<0) ny=0;
        if(ny>WORLD_ROWS*TILE-g_p.h) ny=(float)(WORLD_ROWS*TILE-g_p.h);
        int cc,cr;
        if(!Ret_Solido(nx,g_p.y,g_p.w,g_p.h,&cc,&cr)) g_p.x=nx;
        if(!Ret_Solido(g_p.x,ny,g_p.w,g_p.h,&cc,&cr)) g_p.y=ny;
        g_p.no_chao=false;
        g_p.na_agua=Toca_Agua(g_p.x,g_p.y,g_p.w,g_p.h);
        era_chao_ant=false;
        return;
    }

    g_p.na_agua=Toca_Agua(g_p.x,g_p.y,g_p.w,g_p.h);
    if(g_p.na_agua && !era_agua_ant) Tocar(S_AGUA,1);
    era_agua_ant=g_p.na_agua;

    float vmax=k_corre?((float)CFG_DEF_VEL_CORRER/100.0f)
                      :((float)CFG_DEF_VEL_ANDAR/100.0f);
    if(g_p.na_agua) vmax*=0.62f;

    bool no_ar=!g_p.no_chao;
    float acel=no_ar?ACEL_C*0.90f:ACEL_C;
    float grav=(float)CFG_DEF_GRAV/100.0f;
    float queda_max=QUEDA_MAX_C;
    if(g_p.na_agua){ grav=CFG_AGUA_GRAV; queda_max=CFG_AGUA_QUEDA_MAX; }

    if(alvo!=0){
        g_p.vx+=alvo*acel;
        if(g_p.vx> vmax) g_p.vx= vmax;
        if(g_p.vx<-vmax) g_p.vx=-vmax;
        g_p.face=(alvo>0)?1:-1;
        g_p.anim++;
    } else {
        float at=no_ar?(ATRITO_C*0.35f):(ATRITO_C*2.4f);
        if(g_p.na_agua) at*=1.8f;
        if(g_p.vx>0){ g_p.vx-=at; if(g_p.vx<0) g_p.vx=0; }
        if(g_p.vx<0){ g_p.vx+=at; if(g_p.vx>0) g_p.vx=0; }
    }

    if(g_p.no_chao) g_p.coyote=COYOTE_C;
    else if(g_p.coyote>0) g_p.coyote--;
    if(g_p.jump_buf>0) g_p.jump_buf--;

    if(g_p.jump_buf>0 && g_p.coyote>0){
        float forca=(fabsf_(g_p.vx)>2.8f*0.9f)?PULO_FORTE_C:PULO_FRACO_C;
        g_p.vy=forca;
        g_p.no_chao=false; g_p.pulando=true;
        g_p.coyote=0; g_p.jump_buf=0;
        g_p.queda_inicio=g_p.y;
        Tocar(S_PULO,0);
    }
    if(g_p.na_agua && k_pulo){ g_p.vy=CFG_AGUA_IMPULSO; g_p.pulando=false; }
    if(g_p.pulando && !k_pulo && g_p.vy<0){
        g_p.vy*=PULO_CORTE_C; g_p.pulando=false;
    }
    if(g_p.vy>=0) g_p.pulando=false;

    g_p.vy+=grav;
    if(g_p.vy>queda_max) g_p.vy=queda_max;

    float nx=g_p.x+g_p.vx;
    if(nx<0) nx=0;
    if(nx>WORLD_COLS*TILE-g_p.w) nx=(float)(WORLD_COLS*TILE-g_p.w);
    int cc,cr;
    if(Ret_Solido(nx,g_p.y,g_p.w,g_p.h,&cc,&cr)){
        if(g_p.vx>0) nx=(float)(cc*TILE-g_p.w);
        else if(g_p.vx<0) nx=(float)((cc+1)*TILE);
        g_p.vx=0;
    }
    g_p.x=nx;

    float ny=g_p.y+g_p.vy;
    bool era_chao=g_p.no_chao;
    g_p.no_chao=false;
    if(Ret_Solido(g_p.x,ny,g_p.w,g_p.h,&cc,&cr)){
        if(g_p.vy>0){
            ny=(float)(cr*TILE-g_p.h);
            g_p.no_chao=true;
            if(!era_chao_ant && g_p.vy>3.0f) Tocar(S_ATERRA,0);
            if(!era_chao && g_modo==MODO_SOBREVIV && !g_p.na_agua){
                float caiu=g_p.y-g_p.queda_inicio;
                if(caiu>TILE*5){
                    int blocos=(int)(caiu/TILE)-5;
                    if(blocos>0) Machucar(blocos*2);
                }
            }
            g_p.vy=0; g_p.queda_inicio=ny;
        } else if(g_p.vy<0){
            ny=(float)((cr+1)*TILE); g_p.vy=0;
        }
    } else if(g_p.vy<0) g_p.queda_inicio=ny;
    g_p.y=ny;

    /* fogueira queima */
    if(g_modo==MODO_SOBREVIV){
        int fc=(int)((g_p.x+g_p.w*0.5f)/TILE);
        int fr=(int)((g_p.y+g_p.h-2)/TILE);
        if(Cel(fc,fr)==B_FOGUEIRA) Machucar(2);
    }

    if(g_p.na_agua && g_modo==MODO_SOBREVIV){
        int cc2=(int)((g_p.x+g_p.w*0.5f)/TILE);
        int rr2=(int)(g_p.y/TILE);
        if(Cel(cc2,rr2)==B_AGUA){
            g_p.ar--;
            if(g_p.ar<=0){ g_p.ar=0; Machucar(2); g_p.ar=90; }
        } else if(g_p.ar<600) g_p.ar+=4;
    } else if(g_p.ar<600) g_p.ar+=8;

    if(passo_cool>0) passo_cool--;
    if(g_p.no_chao && fabsf_(g_p.vx)>1.0f && passo_cool==0){
        Tocar(S_PASSO,0);
        passo_cool=k_corre?11:16;
    }
    era_chao_ant=g_p.no_chao;

    if(g_p.y>WORLD_ROWS*TILE+40) Morrer();
}

/* ============================================================================
   [19] MARCA E EDICAO
============================================================================ */

static void Atualizar_Cursor(void){
    cur_c=mark_c; cur_r=mark_r;
    cur_valido=mark_valido &&
               (cur_c>=0&&cur_c<WORLD_COLS&&cur_r>=0&&cur_r<WORLD_ROWS);
    if(!cur_valido){ cur_alcance=false; return; }
    float pcx=g_p.x+g_p.w*0.5f, pcy=g_p.y+g_p.h*0.5f;
    float bcx=(float)(cur_c*TILE+TILE/2), bcy=(float)(cur_r*TILE+TILE/2);
    float dx=fabsf_(bcx-pcx)/(float)TILE;
    float dy=fabsf_(bcy-pcy)/(float)TILE;
    float dist=(dx>dy)?dx:dy;
    cur_alcance=(dist<=(float)CF_ALCANCE);
}

static void Escavar_Reset(void){
    esc_c=-1; esc_r=-1; esc_prog=0; esc_total=0;
}

static void Partir_Bloco(int c,int r){
    int t=Cel(c,r);
    if(t==B_AR||t==B_BEDROCK) return;
    if(!g_blocos[t].recolhivel) return;
    Set(c,r,B_AR);
    luz_suja=true;
    blocos_partidos++;
    int prof=r-g_altura[c];
    if(prof>prof_max) prof_max=prof;
        if(g_modo==MODO_SOBREVIV){
        Inv_Add(t,1);
        /* folhas dao macas 35% das vezes */
        if(t==B_FOLHA && rand_int(100)<35){
            Inv_Add(B_MACA,1);
            Tocar(S_RECOLHER,0);
        }
    }
    Spawn_Parts(GX+(float)(c*TILE+TILE/2)-(float)cam_ix,
                GY+(float)(r*TILE+TILE/2)-(float)cam_iy,
                g_blocos[t].cor,8);
    shake=2;
    Tocar(S_PARTIR,1);
    if(g_modo==MODO_SOBREVIV) Tocar(S_RECOLHER,0);
}

static void Update_Escavacao(void){
    if(!mouse_esq||!cur_valido||!cur_alcance){ Escavar_Reset(); return; }
    int t=Cel(cur_c,cur_r);
    if(t==B_AR||t==B_BEDROCK){ Escavar_Reset(); return; }
    if(cur_c!=esc_c||cur_r!=esc_r){
        esc_c=cur_c; esc_r=cur_r; esc_prog=0;
        esc_total=g_blocos[t].dureza;
        if(esc_total<CF_DUREZA_MIN) esc_total=CF_DUREZA_MIN;
        if(g_modo==MODO_CRIATIVO) esc_total=3;
        else if(g_ferr==F_PICARETA) esc_total=esc_total*55/100;  /* 45% mais rapido */
        if(esc_total<2) esc_total=2;
    }
    esc_prog++;
    if((esc_prog%6)==0) Tocar(S_ESCAVA,0);
    if(esc_prog>=esc_total){
        Partir_Bloco(esc_c,esc_r);
        Escavar_Reset();
        mouse_esq=false;
        botao_ja_agiu=true;
        acao_cool=8;
    }
}

static bool Pode_Colocar(int c,int r){
    if(c<0||c>=WORLD_COLS||r<0||r>=WORLD_ROWS) return false;
    int t=Cel(c,r);
    if(t!=B_AR && t!=B_AGUA) return false;
    float bx=(float)(c*TILE), by=(float)(r*TILE);
    if(bx<g_p.x+g_p.w && bx+TILE>g_p.x &&
       by<g_p.y+g_p.h && by+TILE>g_p.y) return false;
    return true;
}

static void Colocar_Bloco(void){
    if(!cur_valido||!cur_alcance) return;
    if(!Pode_Colocar(cur_c,cur_r)) return;
    int t=g_inv[g_slot].tipo;
    if(t==B_AR) return;
    if(!Inv_Gastar(g_slot)) return;
    Set(cur_c,cur_r,t);
    if(t==B_AGUA) g_agua_n[cur_r][cur_c]=8;
    luz_suja=true;
    blocos_postos++;
    Spawn_Parts(GX+(float)(cur_c*TILE+TILE/2)-(float)cam_ix,
                GY+(float)(cur_r*TILE+TILE/2)-(float)cam_iy,
                g_blocos[t].cor_luz,5);
    Tocar(S_COLOCAR,1);
}

static void Tecla_Partir(void){
    Atualizar_Cursor();
    if(!cur_valido){ Msg("NADA MARCADO"); return; }
    if(!cur_alcance){ Msg("LONGE DEMAIS"); return; }
    int t=Cel(cur_c,cur_r);
    if(t==B_AR||t==B_BEDROCK){ Msg("AI NAO HA BLOCO"); return; }
    Partir_Bloco(cur_c,cur_r);
    acao_cool=6;
}

static void Tecla_Colocar(void){
    Atualizar_Cursor();
    if(!cur_valido){ Msg("NADA MARCADO"); return; }
    if(!cur_alcance){ Msg("LONGE DEMAIS"); return; }
    if(!Pode_Colocar(cur_c,cur_r)){ Msg("NAO CABE AQUI"); return; }
    Colocar_Bloco();
    acao_cool=6;
}

static void Usar_Balde(void){
    if(!g_tem_balde){ Msg("PRECISAS DE UM BALDE (CRAFTING)"); return; }
    Atualizar_Cursor();
    if(!cur_valido||!cur_alcance){ Msg("MARCA UMA CELULA PERTO"); return; }
    if(Cel(cur_c,cur_r)!=B_AR){ Msg("A CELULA TEM DE ESTAR VAZIA"); return; }
    Set(cur_c,cur_r,B_AGUA);
    g_agua_n[cur_r][cur_c]=8;
    luz_suja=true;
    Tocar(S_AGUA,1);
    Msg("AGUA DESPEJADA — VAI CORRER");
}

/* ---------------------------------------------------------------------------
   EXECUTAR FERRAMENTA
   
   Chamada na segunda pressao sobre a mesma celula, ou pelas teclas
   de accao. Decide conforme a ferramenta activa.
--------------------------------------------------------------------------- */
static void Executar_Ferramenta(void){
    Atualizar_Cursor();
    if(!cur_valido){ Msg("NADA MARCADO"); return; }
    if(!cur_alcance){ Msg("LONGE DEMAIS"); return; }

    int t=Cel(cur_c,cur_r);

    switch(g_ferr){

    case F_BALDE:
        if(!g_tem_balde){ Msg("PRECISAS DE UM BALDE (T)"); return; }
        if(t!=B_AR){ Msg("A CELULA TEM DE ESTAR VAZIA"); return; }
        Set(cur_c,cur_r,B_AGUA);
        g_agua_n[cur_r][cur_c]=8;
        luz_suja=true;
        Tocar(S_AGUA,1);
        Msg("AGUA DESPEJADA");
        acao_cool=10;
        mouse_esq=false;
        break;

    case F_TOCHA:
        if(t!=B_AR && t!=B_AGUA){ Msg("ESPACO OCUPADO"); return; }
        if(g_modo==MODO_SOBREVIV && Inv_Contar(B_TOCHA)<1){
            Msg("SEM TOCHAS — CRAFTING (T)"); return;
        }
        if(g_modo==MODO_SOBREVIV) Inv_Consumir(B_TOCHA,1);
        Set(cur_c,cur_r,B_TOCHA);
        luz_suja=true;
        blocos_postos++;
        Tocar(S_COLOCAR,1);
        Msg("TOCHA COLOCADA");
        acao_cool=8;
        mouse_esq=false;
        break;

    case F_PICARETA:
        if(t==B_AR||t==B_BEDROCK){ Msg("AI NAO HA BLOCO"); return; }
        /* escavacao acelerada: comeca o progresso e deixa continuar */
        mouse_esq=true;
        break;

    default:  /* F_MAO */
        if(t==B_AR||t==B_AGUA){
            Colocar_Bloco();
            acao_cool=8;
            mouse_esq=false;
        } else {
            mouse_esq=true;   /* escava enquanto segurar */
        }
        break;
    }
}

static void Ciclar_Ferramenta(void){
    g_ferr++;
    if(g_ferr>=N_FERR) g_ferr=0;
    /* salta o balde se nao o temos */
    if(g_ferr==F_BALDE && !g_tem_balde){
        g_ferr=F_TOCHA;
    }
    Msg(g_ferr_nome[g_ferr]);
    Tocar(S_MODO,0);
}

/* ============================================================================
   [20] CAMARA, MODOS, UPDATE
============================================================================ */

static void Atualizar_Camara(void){
    float alvo_x=g_p.x+g_p.w*0.5f-(float)GW*0.5f;
    float alvo_y=g_p.y+g_p.h*0.5f-(float)GH*0.5f;
    float mx=(float)(WORLD_COLS*TILE-GW);
    float my=(float)(WORLD_ROWS*TILE-GH);
    if(alvo_x<0)alvo_x=0; if(alvo_x>mx)alvo_x=mx;
    if(alvo_y<0)alvo_y=0; if(alvo_y>my)alvo_y=my;
    float k=g_p.voando?0.28f:0.20f;
    cam_x+=(alvo_x-cam_x)*k;
    cam_y+=(alvo_y-cam_y)*k;
    if(cam_x<0)cam_x=0; if(cam_x>mx)cam_x=mx;
    if(cam_y<0)cam_y=0; if(cam_y>my)cam_y=my;
    cam_ix=(int)(cam_x+0.5f);
    cam_iy=(int)(cam_y+0.5f);
}

static void Alternar_Modo(void){
    if(g_modo==MODO_CRIATIVO){
        g_modo=MODO_SOBREVIV;
        g_p.voando=false;
        g_p.vida=CFG_VIDA_MAX;
        Inv_Limpar();
        Inv_Add(B_TABUA,16);
        Inv_Add(B_TOCHA,8);
        g_tem_balde=false;
        Msg("SOBREVIVENCIA — T PARA CRAFTING");
    } else {
        g_modo=MODO_CRIATIVO;
        g_p.vida=CFG_VIDA_MAX;
        g_fome=FOME_MAX;          /* <<< acrescentar */
        Inv_Criativo();
        Msg("CRIATIVO — F PARA VOAR");
    }
    Tocar(S_MODO,1);
}

static void Gerar_Mundo(uint32_t s){
    semente=s;
    rng_state=s^0xC0FFEE11u;
    Gerar_Biomas();
    Gerar_Terreno();
    Gerar_Cavernas();
    Gerar_Minerios();
    Gerar_Arvores();
    Gerar_Mobs();
    blocos_partidos=0; blocos_postos=0; prof_max=0;
    mobs_mortos=0; itens_criados=0;
    mark_valido=false;
    luz_suja=true;
}

/* ---------------------------------------------------------------------------
   COMER
   
   Tecla E come o que estiver no slot activo, se for comestivel.
   Se o slot nao tiver comida, procura a primeira comida do inventario.
   
   Maca  -> +4 fome, +1 vida
   Carne -> +6 fome, +2 vida
   Pao   -> +8 fome, +3 vida
--------------------------------------------------------------------------- */
static int Comida_Fome(int t){
    if(t==B_MACA)  return 4;
    if(t==B_CARNE) return 6;
    if(t==B_PAO)   return 8;
    return 0;
}
static int Comida_Vida(int t){
    if(t==B_MACA)  return 1;
    if(t==B_CARNE) return 2;
    if(t==B_PAO)   return 3;
    return 0;
}

static void Comer(void){
    if(g_modo==MODO_CRIATIVO){ Msg("NO CRIATIVO NAO HA FOME"); return; }
    if(g_fome>=FOME_MAX && g_p.vida>=CFG_VIDA_MAX){
        Msg("JA ESTAS SATISFEITO"); return;
    }

    /* primeiro tenta o slot activo */
    int alvo=-1;
    if(Comida_Fome(g_inv[g_slot].tipo)>0) alvo=g_slot;
    else {
        for(int i=0;i<CF_INV_SLOTS;i++)
            if(Comida_Fome(g_inv[i].tipo)>0){ alvo=i; break; }
    }
    if(alvo<0){ Msg("SEM COMIDA — MACAS DAS FOLHAS, CARNE DAS CRIATURAS"); return; }

    int t=g_inv[alvo].tipo;
    g_inv[alvo].qtd--;
    if(g_inv[alvo].qtd<=0) g_inv[alvo].tipo=B_AR;

    g_fome += Comida_Fome(t);
    if(g_fome>FOME_MAX) g_fome=FOME_MAX;
    g_p.vida += Comida_Vida(t);
    if(g_p.vida>CFG_VIDA_MAX) g_p.vida=CFG_VIDA_MAX;

    g_comidas++;
    Tocar(S_COMER,1);
    Msg(g_blocos[t].nome);
}

/* ---------------------------------------------------------------------------
   FOME, REGENERACAO E FOGUEIRA
   
   Chamada todos os frames. So actua em sobrevivencia.
   A fogueira perto acelera a cura — da-lhe um proposito real.
--------------------------------------------------------------------------- */
static void Update_Fome(void){
    if(g_modo==MODO_CRIATIVO){
        g_fome=FOME_MAX;
        g_perto_fogo=false;
        return;
    }
    if(morte_timer>0) return;

    /* ha fogueira a menos de 4 blocos? */
    g_perto_fogo=false;
    {
        int pc=(int)((g_p.x+g_p.w*0.5f)/TILE);
        int pr=(int)((g_p.y+g_p.h*0.5f)/TILE);
        for(int dr=-4;dr<=4 && !g_perto_fogo;dr++)
            for(int dc=-4;dc<=4;dc++){
                if(Cel(pc+dc,pr+dr)==B_FOGUEIRA){
                    g_perto_fogo=true; break;
                }
            }
    }

    /* fome desce devagar; andar depressa gasta um pouco mais */
    g_fome_cont++;
    int custo=FOME_TICK;
    if(fabsf_(g_p.vx)>3.0f) custo=custo*80/100;
    if(g_fome_cont>=custo){
        g_fome_cont=0;
        if(g_fome>0) g_fome--;
        if(g_fome==4) Msg("A FICAR COM FOME");
        if(g_fome==0) Msg("COM FOME! COME ALGO (R)");
    }

    /* regeneracao: precisa de fome alta */
    if(g_fome>=14 && g_p.vida<CFG_VIDA_MAX){
        g_regen_cont += g_perto_fogo ? REGEN_FOGO_MUL : 1;
        if(g_regen_cont>=REGEN_TICK){
            g_regen_cont=0;
            g_p.vida++;
            if(g_p.vida>CFG_VIDA_MAX) g_p.vida=CFG_VIDA_MAX;
            Tocar(S_CURA,0);
            /* a cura consome um pouco de fome */
            if(g_fome>0) g_fome--;
        }
    } else g_regen_cont=0;

    /* fome zero: dano lento, nunca subito */
    if(g_fome==0){
        g_fome_dano_cont++;
        if(g_fome_dano_cont>=FOME_DANO_TICK){
            g_fome_dano_cont=0;
            if(g_p.vida>1) Machucar(1);   /* nunca mata pela fome */
        }
    } else g_fome_dano_cont=0;
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    Verificar_Musica_Bioma();
    if(acao_cool>0) acao_cool--;
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    dia_timer++;
    if(dia_timer>=CFG_DIA_FRAMES) dia_timer=0;

    Update_Clima();
    Update_Atmosfera();
    Update_Parts();
    Update_Fome();
    
    if(pausado||g_craft_aberto) return;

    if(morte_timer>0){
        morte_timer--;
        g_p.vy+=0.4f;
        g_p.y+=g_p.vy;
        if(morte_timer==0){ Nascer(); Msg("CONTINUA A CONSTRUIR"); }
        Atualizar_Camara();
        return;
    }

    if(g_p.invenc>0) g_p.invenc--;

    Mover_Jogador();
    Update_Mobs();
    Update_Agua();
    Atualizar_Camara();
    Atualizar_Cursor();
    Update_Escavacao();
}

/* ============================================================================
   [21] SPRITES
============================================================================ */

static void Draw_Jogador(int px,int py){
    if(g_p.invenc>0 && (tick/3)%2==0) return;

    uint32_t pele=0xE8B088, cabelo=0x3C2818;
    uint32_t camisa=(g_modo==MODO_CRIATIVO)?0x40A8D8:0x4CAF50;
    uint32_t calca=0x38507C, sapato=0x4C3420;

    bool andando=(fabsf_(g_p.vx)>0.4f && g_p.no_chao);
    bool no_ar=!g_p.no_chao && !g_p.voando;
    int passo=(g_p.anim/5)%2;
    int fx=g_p.face;
    int bx=px,by=py;

    if(g_p.no_chao) ArenaRect(bx+1,by+g_p.h,g_p.w-2,2,0x101418);

    ArenaRect(bx+2,by,12,10,pele);
    ArenaRect(bx+2,by,12,3,cabelo);
    ArenaRect(bx+1,by+1,2,5,cabelo);
    ArenaRect(bx+13,by+1,2,5,cabelo);
    if(fx>0){
        ArenaRect(bx+7,by+5,2,2,0xFFFFFF);
        ArenaRect(bx+11,by+5,2,2,0xFFFFFF);
        ArenaRect(bx+8,by+5,1,2,0x203040);
        ArenaRect(bx+12,by+5,1,2,0x203040);
    } else {
        ArenaRect(bx+3,by+5,2,2,0xFFFFFF);
        ArenaRect(bx+7,by+5,2,2,0xFFFFFF);
        ArenaRect(bx+3,by+5,1,2,0x203040);
        ArenaRect(bx+7,by+5,1,2,0x203040);
    }
    ArenaRect(bx+5,by+8,6,1,Shade(pele,-40));

    ArenaRect(bx+2,by+10,12,12,camisa);
    ArenaRect(bx+2,by+10,12,2,Shade(camisa,30));
    ArenaRect(bx+2,by+20,12,2,Shade(camisa,-30));

    if(no_ar||g_p.voando){
        ArenaRect(bx-1,by+9,3,9,pele);
        ArenaRect(bx+14,by+9,3,9,pele);
    } else if(andando&&passo){
        ArenaRect(bx-1,by+11,3,9,pele);
        ArenaRect(bx+14,by+13,3,9,pele);
    } else {
        ArenaRect(bx-1,by+12,3,9,pele);
        ArenaRect(bx+14,by+12,3,9,pele);
    }

    if(no_ar){
        ArenaRect(bx+2,by+22,5,9,calca);
        ArenaRect(bx+9,by+21,5,9,calca);
        ArenaRect(bx+1,by+30,6,3,sapato);
        ArenaRect(bx+9,by+29,6,3,sapato);
    } else if(andando&&passo){
        ArenaRect(bx+1,by+22,5,9,calca);
        ArenaRect(bx+10,by+22,5,8,calca);
        ArenaRect(bx,by+30,6,3,sapato);
        ArenaRect(bx+10,by+29,6,3,sapato);
    } else {
        ArenaRect(bx+2,by+22,5,9,calca);
        ArenaRect(bx+9,by+22,5,9,calca);
        ArenaRect(bx+1,by+30,6,3,sapato);
        ArenaRect(bx+9,by+30,6,3,sapato);
    }

    /* ferramenta */
    {
        int mx=(fx>0)?bx+15:bx-4;
        int my=by+14;
        int giro=(esc_prog>0)?((tick/3)%3)-1:0;
        my+=giro*2;
        ArenaRect(mx,my,2,9,0x7C5830);
        ArenaRect(mx,my,1,9,0x9C7040);
        uint32_t fc=(g_inv[g_slot].tipo!=B_AR)
                   ?g_blocos[g_inv[g_slot].tipo].cor:0x9CA4AC;
        ArenaRect(mx-2,my-3,6,4,fc);
        ArenaRect(mx-2,my-3,6,1,Shade(fc,40));
        ArenaRect(mx-2,my,6,1,Shade(fc,-40));
    }

    if(g_p.voando && (tick/8)%2==0)
        Borda(bx-3,by-2,g_p.w+6,g_p.h+4,0x40A8D8);
}

static void Draw_Mob(Mob* m,int px,int py){
    const TipoMob* T=&g_mobs_t[m->tipo];
    int bal=(m->anim/8)%2;
    uint32_t c=T->cor, c2=T->cor2;
    int w=T->w,h=T->h;

    /* sombra */
    if(!T->voa) ArenaRect(px+2,py+h,w-4,2,0x101418);

    switch(m->tipo){
    case MOB_COELHO:
        ArenaRect(px+2,py+4,w-4,h-4,c);
        ArenaRect(px+3,py+2,w-6,4,c);
        /* orelhas */
        ArenaRect(px+3,py-4,2,6,c);
        ArenaRect(px+8,py-4,2,6,c);
        ArenaRect(px+3,py-4,1,6,c2);
        /* olho */
        ArenaRect(px+(m->dir>0?9:3),py+5,2,2,0x201010);
        /* patas */
        ArenaRect(px+2,py+h-2+(bal?1:0),4,2,c2);
        ArenaRect(px+w-6,py+h-2+(bal?0:1),4,2,c2);
        /* cauda */
        ArenaRect(px+(m->dir>0?0:w-2),py+6,2,2,c2);
        break;

    case MOB_PORCO:
        ArenaRect(px+1,py+3,w-2,h-5,c);
        ArenaRect(px+2,py+2,w-4,3,Shade(c,20));
        /* cabeca */
        ArenaRect(px+(m->dir>0?w-8:0),py+2,8,8,c);
        ArenaRect(px+(m->dir>0?w-4:0),py+5,4,3,c2);
        ArenaRect(px+(m->dir>0?w-6:2),py+4,2,2,0x201010);
        /* patas */
        ArenaRect(px+2,py+h-3,3,3,c2);
        ArenaRect(px+w-5,py+h-3,3,3,c2);
        if(bal){
            ArenaRect(px+5,py+h-3,3,3,c2);
            ArenaRect(px+w-8,py+h-3,3,3,c2);
        }
        break;

    case MOB_OVELHA:
        /* la volumosa */
        ArenaRect(px+1,py+2,w-2,h-6,c);
        ArenaRect(px,py+4,w,h-9,c);
        for(int k=0;k<3;k++)
            ArenaRect(px+2+k*6,py+1,4,3,Shade(c,10));
        /* cabeca escura */
        ArenaRect(px+(m->dir>0?w-7:0),py+4,7,7,0x4C4038);
        ArenaRect(px+(m->dir>0?w-4:2),py+6,2,2,0xFFFFFF);
        /* patas */
        ArenaRect(px+3,py+h-4,3,4,0x4C4038);
        ArenaRect(px+w-6,py+h-4,3,4,0x4C4038);
        break;

    case MOB_GALINHA:
        ArenaRect(px+2,py+3,w-4,h-5,c);
        ArenaRect(px+(m->dir>0?w-6:0),py,6,6,c);
        /* bico e crista */
        ArenaRect(px+(m->dir>0?w-1:-2),py+2,3,2,c2);
        ArenaRect(px+(m->dir>0?w-5:1),py-2,3,2,0xE04040);
        ArenaRect(px+(m->dir>0?w-4:2),py+2,1,1,0x201010);
        /* asa */
        ArenaRect(px+3,py+5+(bal?1:0),6,4,Shade(c,-15));
        /* patas */
        ArenaRect(px+3,py+h-2,2,2,c2);
        ArenaRect(px+w-5,py+h-2,2,2,c2);
        break;

    case MOB_MORCEGO: {
        int flap=(int)(msin((float)m->anim*0.30f)*3.0f);
        ArenaRect(px+4,py+2,w-8,h-2,c);
        /* asas */
        ArenaRect(px-2,py+2+flap,6,3,c2);
        ArenaRect(px+w-4,py+2-flap,6,3,c2);
        ArenaRect(px-4,py+3+flap,3,2,c);
        ArenaRect(px+w+1,py+3-flap,3,2,c);
        /* olhos vermelhos */
        ArenaRect(px+5,py+3,2,2,0xFF4040);
        ArenaRect(px+w-7,py+3,2,2,0xFF4040);
        /* orelhas */
        ArenaRect(px+4,py,2,2,c);
        ArenaRect(px+w-6,py,2,2,c);
        break; }

    case MOB_SLIME: {
        int squish=(m->vy<-1.0f)?2:((m->vy>1.0f)?-1:0);
        ArenaRect(px+1,py+2-squish,w-2,h-2+squish,Mistura(c,0x000000,20));
        ArenaRect(px+2,py+3-squish,w-4,h-4+squish,c);
        ArenaRect(px+3,py+4-squish,w-6,3,c2);
        /* olhos */
        ArenaRect(px+4,py+6,3,3,0x102010);
        ArenaRect(px+w-7,py+6,3,3,0x102010);
        ArenaRect(px+5,py+7,1,1,0xFFFFFF);
        ArenaRect(px+w-6,py+7,1,1,0xFFFFFF);
        /* boca */
        ArenaRect(px+6,py+h-4,w-12,2,0x102010);
        break; }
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

static void Draw_Marca(void){
    if(!cur_valido) return;
    int px=GX+(cur_c*TILE-cam_ix);
    int py=GY+(cur_r*TILE-cam_iy);
    if(px<GX-TILE||px>GX+GW||py<GY-TILE||py>GY+GH) return;

    if(cur_alcance){
        Borda(px,py,TILE,TILE,0xFFFFFF);
        Borda(px+1,py+1,TILE-2,TILE-2,0xA0B0C0);
        ArenaRect(px,py,5,2,0xFFD040);
        ArenaRect(px,py,2,5,0xFFD040);
        ArenaRect(px+TILE-5,py,5,2,0xFFD040);
        ArenaRect(px+TILE-2,py,2,5,0xFFD040);
        ArenaRect(px,py+TILE-2,5,2,0xFFD040);
        ArenaRect(px,py+TILE-5,2,5,0xFFD040);
        ArenaRect(px+TILE-5,py+TILE-2,5,2,0xFFD040);
        ArenaRect(px+TILE-2,py+TILE-5,2,5,0xFFD040);
    } else {
        for(int k=0;k<TILE;k+=4){
            ArenaRect(px+k,py,2,1,0x707880);
            ArenaRect(px+k,py+TILE-1,2,1,0x707880);
            ArenaRect(px,py+k,1,2,0x707880);
            ArenaRect(px+TILE-1,py+k,1,2,0x707880);
        }
    }

    if(esc_c==cur_c && esc_r==cur_r && esc_total>0){
        int pct=esc_prog*100/esc_total;
        int n=pct/20;
        for(int k=0;k<n;k++){
            int ox=3+k*4;
            ArenaRect(px+ox,py+3,1,TILE-6,0x202020);
            ArenaRect(px+ox+1,py+6+k*2,1,6,0x303030);
        }
        ArenaRect(px,py+TILE-2,(TILE*pct)/100,2,0xFFD040);
    }

    int t=Cel(cur_c,cur_r);
    if((t==B_AR||t==B_AGUA)&&cur_alcance&&g_inv[g_slot].tipo!=B_AR){
        uint32_t pc=g_blocos[g_inv[g_slot].tipo].cor;
        ArenaRect(px+3,py+3,TILE-6,TILE-6,Mistura(pc,0x000000,50));
    }
}

/* ============================================================================
   [22] RENDER — CEU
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
    const Bioma* B=&g_biomas[Bioma_Em((cam_ix/TILE)+VIEW_COLS/2)];
    int lg=Luz_Global();

    uint32_t topo=Mistura(0x060810,B->ceu_topo,lg);
    uint32_t base=Mistura(0x101828,B->ceu_base,lg);
    if(g_clima==CL_TEMPESTADE){
        topo=Mistura(topo,0x181828,55);
        base=Mistura(base,0x282838,45);
    } else if(g_clima==CL_CHUVA){
        topo=Mistura(topo,0x303848,35);
        base=Mistura(base,0x485060,25);
    }

    for(int i=0;i<10;i++){
        int fh=GH/10, fy=GY+i*fh;
        if(i==9) fh=GH-9*(GH/10);
        graphics_fill_rect(GX,fy,GW,fh,Mistura(topo,base,i*100/9));
    }

    /* estrelas */
    if(lg<55 && g_clima==CL_LIMPO){
        int op=(55-lg)*100/55;
        for(int i=0;i<g_n_est;i++){
            int b=g_est[i].brilho+(int)(msin((float)g_est[i].fase*2.0f*M_PI_F/240.0f)*30.0f);
            b=b*op/100;
            if(b<12) continue;
            uint32_t ec=Mistura(base,0xFFFFFF,b);
            int px=GX+(int)g_est[i].x, py=GY+(int)g_est[i].y;
            if(px<GX||px>=GX+GW||py<GY||py>=GY+GH) continue;
            graphics_fill_rect(px,py,(b>70)?2:1,(b>70)?2:1,ec);
        }
    }

    /* sol / lua */
    if(g_clima!=CL_TEMPESTADE){
        float f=Frac_Dia();
        float ang=(f-0.25f)*2.0f*M_PI_F;
        int cx=GX+GW/2+(int)(mcos(ang)*(float)(GW*0.42f));
        int cy=GY+GH*0.42f-(int)(msin(ang)*(float)(GH*0.34f));
        bool dia=(f>0.25f&&f<0.75f);
        uint32_t nucleo=dia?0xFFF4C0:0xE8E8DC;
        int raio=dia?22:16;
        if(g_clima==CL_CHUVA) nucleo=Mistura(nucleo,base,45);
        if(cx>GX-30&&cx<GX+GW+30&&cy>GY-30&&cy<GY+GH){
            for(int yy=-raio;yy<=raio;yy++){
                int dy=yy<0?-yy:yy;
                int hw=raio-(dy*dy*raio)/(raio*raio);
                if(hw<1) continue;
                ArenaRect(cx-hw,cy+yy,hw*2,1,nucleo);
            }
            if(!dia){
                ArenaRect(cx-4,cy-3,5,4,0xC8C8BC);
                ArenaRect(cx+3,cy+2,4,3,0xD0D0C4);
            }
        }
    }

    /* relampago */
    if(g_relampago>0){
        uint32_t fc=(g_relampago%2)?0x6058A0:0x9890D8;
        graphics_fill_rect(GX,GY,GW,GH*45/100,Mistura(topo,fc,50));
        int rx=GX+GW*30/100+(tick*7)%200, ry=GY+10;
        for(int k=0;k<8;k++){
            int sy=ry+k*13;
            if(sy>=GY+GH*0.6f) break;
            int sx=rx+((k%2)?8:-8);
            ArenaRect(sx,sy,3,13,0xF0F0FF);
            rx=sx;
        }
    }

    /* nuvens */
    for(int i=0;i<g_n_nuv;i++){
        uint32_t nc=Mistura(Mistura(0x303848,B->nuvem,lg),base,25);
        if(g_clima==CL_TEMPESTADE) nc=Mistura(nc,0x282830,55);
        else if(g_clima==CL_CHUVA) nc=Mistura(nc,0x505868,35);
        int w=(int)g_nuv[i].w;
        if(g_clima==CL_TEMPESTADE) w=w*13/10;
        Draw_Nuvem(GX+(int)g_nuv[i].x,GY+(int)g_nuv[i].y,
                   w,nc,Mistura(nc,base,45),g_nuv[i].tipo);
    }

    /* passarinhos: so de dia, tempo limpo */
    if(lg>60 && (g_clima==CL_LIMPO||g_clima==CL_NEVE)){
        uint32_t ac=(g_clima==CL_NEVE)?0x405060:0x28303C;
        for(int i=0;i<g_n_ave;i++){
            int bx=GX+(int)g_ave[i].x, by=GY+(int)g_ave[i].y;
            /* bando em V */
            for(int k=0;k<g_ave[i].n;k++){
                int ox=(k%2==0)?(k/2+1)*9:-(k/2+1)*9;
                int oy=(k/2+1)*5;
                Draw_Ave(bx+ox,by+oy,g_ave[i].tam,ac,
                         g_ave[i].fase+(float)k*0.4f);
            }
            Draw_Ave(bx,by,g_ave[i].tam+1,ac,g_ave[i].fase);
        }
    }

    /* montanhas ao fundo */
    {
        int off=(int)(cam_ix*0.35f);
        uint32_t mc=Mistura(Shade(B->montanha,-20),base,40);
        for(int k=0;k<8;k++){
            int bx=GX+((k*280-off)%(GW+300));
            if(bx<GX-150) bx+=GW+300;
            int degraus=8;
            for(int s=0;s<degraus;s++){
                int w=26+((140-26)*s)/(degraus-1);
                int dx=(140-w)/2;
                int yy=GY+GH*0.62f-(degraus-s)*11;
                if(yy<GY) continue;
                ArenaRect(bx+dx,yy,w,11,(s==0)?Shade(mc,16):Shade(mc,-s*3));
            }
        }
    }
}

static void Render_Precipitacao(void){
    if(g_clima==CL_NEVE){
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
    else if(g_clima==CL_CHUVA||g_clima==CL_TEMPESTADE){
        uint32_t pc=(g_clima==CL_TEMPESTADE)?0xB8C8E8:0xA8B8D8;
        for(int i=0;i<g_n_chuva;i++){
            int px=GX+(int)g_chuva[i].x, py=GY+(int)g_chuva[i].y;
            for(int k=0;k<g_chuva[i].comp;k++){
                int sx=px-k/3, sy=py+k;
                if(sx<GX||sx>=GX+GW||sy<GY||sy>=GY+GH) continue;
                ArenaRect(sx,sy,1,1,pc);
            }
        }
        /* salpicos no chao */
        for(int k=0;k<12;k++){
            int sx=GX+((tick*13+k*67)%GW);
            int sy=GY+GH-8-(k%4)*3;
            if((tick+k)%7<3) ArenaRect(sx,sy,2,1,0xC0CCE0);
        }
    }
}

/* ============================================================================
   [23] RENDER — BLOCOS
============================================================================ */

static uint32_t Cor_Com_Luz(uint32_t c,int luz){
    int pct=22+(luz*78)/15;
    return Mistura(0x080A10,c,pct);
}

static void Draw_Bloco(int t,int px,int py,int c,int r,int luz){
    const TipoBloco* TB=&g_blocos[t];
    uint32_t base=Cor_Com_Luz(TB->cor,luz);
    uint32_t cl=Cor_Com_Luz(TB->cor_luz,luz);
    uint32_t sm=Cor_Com_Luz(TB->cor_sombra,luz);
    unsigned h=hash2((uint32_t)c,(uint32_t)r,0x1234u);

    switch(TB->textura){
    case 1:
        graphics_fill_rect(px,py,TILE,TILE,Cor_Com_Luz(g_blocos[B_TERRA].cor,luz));
        graphics_fill_rect(px,py,TILE,6,base);
        graphics_fill_rect(px,py,TILE,2,cl);
        graphics_fill_rect(px,py+5,TILE,1,sm);
        for(int k=0;k<3;k++){
            int ox=(int)((h>>(k*4))&7);
            int tx=px+3+k*7+(ox%3);
            if(tx+2<=px+TILE) graphics_fill_rect(tx,py-2,2,2,cl);
        }
        break;
    case 2:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,2,cl);
        graphics_fill_rect(px,py+TILE-2,TILE,2,sm);
        for(int k=0;k<4;k++){
            int ox=(int)((h>>(k*4))&0xF), oy=(int)((h>>(k*3+2))&0xF);
            graphics_fill_rect(px+3+ox,py+4+oy,3,2,Shade(base,-14));
        }
        break;
    case 3:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,2,cl);
        graphics_fill_rect(px,py+TILE-2,TILE,2,sm);
        graphics_fill_rect(px+3,py+4,8,6,Shade(base,-16));
        graphics_fill_rect(px+14,py+13,7,6,Shade(base,-12));
        graphics_fill_rect(px+5,py+16,5,4,Shade(base,10));
        break;
    case 4:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,2,cl);
        graphics_fill_rect(px,py+TILE-2,TILE,2,sm);
        for(int k=0;k<6;k++){
            int ox=(int)((h>>(k*3))&0xF), oy=(int)((h>>(k*2+1))&0xF);
            graphics_fill_rect(px+2+ox,py+3+oy,1,1,Shade(base,-20));
        }
        break;
    case 5:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px+2,py,3,TILE,cl);
        graphics_fill_rect(px+TILE-5,py,3,TILE,sm);
        graphics_fill_rect(px+9,py,2,TILE,Shade(base,-18));
        graphics_fill_rect(px+15,py,1,TILE,Shade(base,-10));
        break;
    case 6:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        for(int k=0;k<5;k++){
            int ox=(int)((h>>(k*3))&0xF), oy=(int)((h>>(k*2+3))&0xF);
            graphics_fill_rect(px+2+ox,py+2+oy,4,3,Shade(base,(k%2)?18:-16));
        }
        break;
    case 7: {
        /* agua: nivel afecta a altura, onda anima */
        int nv=g_agua_n[r][c];
        if(nv==0) nv=8;
        int alt=(TILE*nv)/8;
        if(alt<4) alt=4;
        int topo=py+TILE-alt;
        int onda=(int)(msin((float)tick*0.06f+(float)c*0.5f)*1.6f);
        bool superficie=(r==0||Cel(c,r-1)!=B_AGUA);
        graphics_fill_rect(px,topo,TILE,alt,base);
        if(superficie){
            graphics_fill_rect(px,topo+onda,TILE,2,cl);
            if((h&7)==0)
                graphics_fill_rect(px+5,topo+3+onda,7,1,Shade(cl,35));
        }
        graphics_fill_rect(px,py+TILE-2,TILE,2,sm);
        break; }
    case 8:
        Draw_Bloco(B_PEDRA,px,py,c,r,luz);
        graphics_fill_rect(px+4,py+5,7,6,Cor_Com_Luz(0x181C20,luz));
        graphics_fill_rect(px+14,py+14,6,5,Cor_Com_Luz(0x202428,luz));
        graphics_fill_rect(px+6,py+16,4,3,Cor_Com_Luz(0x181C20,luz));
        break;
    case 9:
        Draw_Bloco(B_PEDRA,px,py,c,r,luz);
        graphics_fill_rect(px+4,py+5,7,6,Cor_Com_Luz(0xC09878,luz));
        graphics_fill_rect(px+5,py+6,4,3,Cor_Com_Luz(0xE0B898,luz));
        graphics_fill_rect(px+14,py+14,6,5,Cor_Com_Luz(0xB08868,luz));
        break;
    case 10:
        Draw_Bloco(B_PEDRA,px,py,c,r,luz);
        graphics_fill_rect(px+4,py+5,7,6,Cor_Com_Luz(0xF0C848,luz));
        graphics_fill_rect(px+5,py+6,4,3,Cor_Com_Luz(0xFFF080,luz));
        graphics_fill_rect(px+14,py+14,6,5,Cor_Com_Luz(0xD8B030,luz));
        break;
    case 11: {
        Draw_Bloco(B_PEDRA,px,py,c,r,luz);
        int pulso=(tick/14)%3;
        uint32_t dc=(pulso==0)?0x60E8E0:(pulso==1)?0x90FFF8:0x40C8C0;
        graphics_fill_rect(px+5,py+5,6,6,Cor_Com_Luz(dc,luz));
        graphics_fill_rect(px+6,py+6,3,3,Cor_Com_Luz(0xD0FFFF,luz));
        graphics_fill_rect(px+14,py+14,6,6,Cor_Com_Luz(dc,luz));
        break; }
    case 12:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,2,cl);
        graphics_fill_rect(px,py+11,TILE,1,sm);
        graphics_fill_rect(px,py+TILE-2,TILE,2,sm);
        graphics_fill_rect(px+11,py+2,1,9,sm);
        graphics_fill_rect(px+5,py+12,1,10,sm);
        graphics_fill_rect(px+17,py+12,1,10,sm);
        break;
    case 13: {
        graphics_fill_rect(px+TILE/2-2,py+8,4,TILE-8,Cor_Com_Luz(0x7C5830,luz));
        int f=(tick/5)%3;
        uint32_t fc=(f==0)?0xFFE080:(f==1)?0xFFC040:0xFF9020;
        graphics_fill_rect(px+TILE/2-3,py+3,6,6,fc);
        graphics_fill_rect(px+TILE/2-2,py+4,4,3,0xFFFFC0);
        break; }
    case 14:
        graphics_fill_rect(px,py,TILE,TILE,base);
        for(int k=0;k<5;k++){
            int ox=(int)((h>>(k*3))&0xF), oy=(int)((h>>(k*2+2))&0xF);
            graphics_fill_rect(px+2+ox,py+2+oy,5,4,Shade(base,(k%2)?12:-10));
        }
        break;
    case 15:
        graphics_fill_rect(px,py,TILE,TILE,Mistura(base,0x000000,60));
        Borda(px,py,TILE,TILE,cl);
        graphics_fill_rect(px+3,py+3,6,1,cl);
        graphics_fill_rect(px+3,py+3,1,6,cl);
        break;
    case 16:   /* tabua: ripas horizontais */
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,2,cl);
        for(int k=0;k<3;k++){
            int yy=py+6+k*6;
            graphics_fill_rect(px+1,yy,TILE-2,1,sm);
        }
        graphics_fill_rect(px+TILE/2,py+2,1,TILE-4,Shade(base,-12));
        break;
    case 17:   /* bancada: grelha de ferramentas */
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,4,cl);
        graphics_fill_rect(px+2,py+6,TILE-4,TILE-8,Shade(base,-20));
        for(int k=0;k<3;k++)
            graphics_fill_rect(px+4+k*6,py+8,4,4,Shade(base,25));
        graphics_fill_rect(px+4,py+15,14,2,Shade(base,15));
        break;
    case 18: { /* fogueira: pedras e chamas animadas */
        graphics_fill_rect(px+1,py+TILE-6,TILE-2,6,Cor_Com_Luz(0x606068,luz));
        graphics_fill_rect(px+3,py+TILE-8,5,3,Cor_Com_Luz(0x707078,luz));
        graphics_fill_rect(px+TILE-8,py+TILE-8,5,3,Cor_Com_Luz(0x707078,luz));
        /* lenha */
        graphics_fill_rect(px+4,py+TILE-10,TILE-8,3,Cor_Com_Luz(0x6C4828,luz));
        int f=(tick/4)%3;
        uint32_t f1=(f==0)?0xFFE080:(f==1)?0xFFA030:0xFF7020;
        int alt=8+(f*2);
        graphics_fill_rect(px+TILE/2-4,py+TILE-10-alt,8,alt,f1);
        graphics_fill_rect(px+TILE/2-2,py+TILE-8-alt,4,alt-2,0xFFFFC0);
        break; }
    case 19:   /* neve */
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,3,cl);
        graphics_fill_rect(px,py+TILE-2,TILE,2,sm);
        for(int k=0;k<4;k++){
            int ox=(int)((h>>(k*4))&0xF);
            graphics_fill_rect(px+2+ox,py+5+(k%3)*5,2,1,Shade(base,-8));
        }
        break;
    default:
        graphics_fill_rect(px,py,TILE,TILE,base);
        break;
    }
}

/* ============================================================================
   [24] RENDER — CENARIO
============================================================================ */

static void Render_Cenario(void){
    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    Draw_Ceu();
    if(luz_suja) Recalcular_Luz();

    int c0=(cam_ix/TILE)-1, c1=c0+VIEW_COLS+3;
    int r0=(cam_iy/TILE)-1, r1=r0+VIEW_ROWS+3;
    if(c0<0)c0=0; if(c1>WORLD_COLS)c1=WORLD_COLS;
    if(r0<0)r0=0; if(r1>WORLD_ROWS)r1=WORLD_ROWS;

    for(int r=r0;r<r1;r++)
        for(int c=c0;c<c1;c++){
            int t=g_tipo[r][c];
            if(t==B_AR) continue;
            int px=GX+(c*TILE-cam_ix)+sx;
            int py=GY+(r*TILE-cam_iy)+sy;
            if(px<GX-TILE||px>GX+GW) continue;
            if(py<GY-TILE||py>GY+GH) continue;
            Draw_Bloco(t,px,py,c,r,g_luz[r][c]);
        }

    /* escuridao subterranea */
    for(int r=r0;r<r1;r++)
        for(int c=c0;c<c1;c++){
            if(g_tipo[r][c]!=B_AR) continue;
            if(r<=g_altura[c]) continue;
            int l=g_luz[r][c];
            if(l>=12) continue;
            int px=GX+(c*TILE-cam_ix)+sx;
            int py=GY+(r*TILE-cam_iy)+sy;
            if(px<GX-TILE||px>GX+GW) continue;
            if(py<GY-TILE||py>GY+GH) continue;
            int pct=100-(l*100/15);
            ArenaRect(px,py,TILE,TILE,Mistura(0x000000,0x0A0C14,pct/3));
        }

    /* criaturas */
    for(int i=0;i<MAX_MOBS;i++){
        Mob* m=&g_mob[i];
        if(!m->ativo) continue;
        int px=GX+((int)m->x-cam_ix)+sx;
        int py=GY+((int)m->y-cam_iy)+sy;
        if(px<GX-30||px>GX+GW+10) continue;
        if(py<GY-30||py>GY+GH+10) continue;
        Draw_Mob(m,px,py);
    }

    Draw_Marca();

    if(morte_timer==0||(tick/4)%2==0)
        Draw_Jogador(GX+((int)g_p.x-cam_ix)+sx, GY+((int)g_p.y-cam_iy)+sy);

    /* fumo */
    for(int i=0;i<MAX_FUMACA;i++){
        if(g_fum[i].vida<=0) continue;
        int op=g_fum[i].vida*100/70;
        uint32_t fc=Mistura(0x404850,0x909AA8,op);
        ArenaRect((int)g_fum[i].x+sx,(int)g_fum[i].y+sy,
                  g_fum[i].tam,g_fum[i].tam,fc);
    }

    for(int i=0;i<CF_MAX_PARTS;i++){
        PartC* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        ArenaRect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    Render_Precipitacao();

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);
}

/* ============================================================================
   [25] INVENTARIO E CRAFTING — RENDER
============================================================================ */

static void Render_Inventario(void){
    /* a barra agora tem mais um quadrado a esquerda: a ferramenta */
    int lw=CF_INV_SLOTS*28+8+34;
    int lx=GX+(GW-lw)/2, ly=GY+GH-38;

    graphics_fill_rect(lx,ly,lw,34,0x101820);
    Borda(lx,ly,lw,34,0x405060);

    /* ---- QUADRADO DA FERRAMENTA ---- */
    int fx=lx+4;
    bool f_sel=true;
    graphics_fill_rect(fx,ly+4,26,24,0x283040);
    Borda(fx,ly+4,26,24,g_ferr_cor[g_ferr]);
    Borda(fx+1,ly+5,24,22,Shade(g_ferr_cor[g_ferr],-50));

    /* icon desenhado por rects */
    switch(g_ferr){
    case F_MAO:
        /* mao aberta */
        ArenaRect(fx+9,ly+13,9,9,0xE8B088);
        ArenaRect(fx+9,ly+9,2,5,0xE8B088);
        ArenaRect(fx+12,ly+8,2,6,0xE8B088);
        ArenaRect(fx+15,ly+9,2,5,0xE8B088);
        ArenaRect(fx+7,ly+14,2,5,0xD09870);
        break;
    case F_PICARETA:
        /* cabo diagonal + cabeca */
        ArenaRect(fx+11,ly+14,2,10,0x7C5830);
        ArenaRect(fx+12,ly+14,1,10,0x9C7040);
        ArenaRect(fx+6,ly+9,14,3,0x9CA4AC);
        ArenaRect(fx+6,ly+9,14,1,0xC8D0D8);
        ArenaRect(fx+5,ly+11,3,2,0x808890);
        ArenaRect(fx+18,ly+11,3,2,0x808890);
        break;
    case F_BALDE:
        /* balde com agua */
        ArenaRect(fx+8,ly+11,12,12,0xA0A8B0);
        ArenaRect(fx+9,ly+12,10,10,0x707880);
        ArenaRect(fx+10,ly+15,8,6,0x2868C0);
        ArenaRect(fx+10,ly+15,8,1,0x4888E0);
        ArenaRect(fx+8,ly+9,12,2,0xB8C0C8);
        /* asa */
        ArenaRect(fx+7,ly+8,2,3,0x909AA0);
        ArenaRect(fx+19,ly+8,2,3,0x909AA0);
        break;
    case F_TOCHA:
        ArenaRect(fx+12,ly+14,3,10,0x7C5830);
        ArenaRect(fx+12,ly+14,1,10,0x9C7040);
        {
            int f=(tick/5)%3;
            uint32_t fc=(f==0)?0xFFE080:(f==1)?0xFFC040:0xFF9020;
            ArenaRect(fx+10,ly+8,7,6,fc);
            ArenaRect(fx+12,ly+9,3,3,0xFFFFC0);
        }
        break;
    }

    /* separador */
    Borda(lx+33,ly+6,1,22,0x405060);

    /* ---- SLOTS DE BLOCOS ---- */
    for(int i=0;i<CF_INV_SLOTS;i++){
        int sx=lx+38+i*28;
        bool sel=(i==g_slot);
        graphics_fill_rect(sx,ly+4,24,24,sel?0x283848:0x182028);
        Borda(sx,ly+4,24,24,sel?0xFFFFFF:0x384048);
        int t=g_inv[i].tipo;
        if(t!=B_AR){
            graphics_fill_rect(sx+4,ly+8,16,16,g_blocos[t].cor);
            Borda(sx+4,ly+8,16,16,Shade(g_blocos[t].cor,-40));
            if(g_modo==MODO_SOBREVIV){
                char nb[8]; nb[0]='\0';
                num_cat(nb,sizeof(nb),g_inv[i].qtd);
                sys_draw_string(sx+20-(int)strlen(nb)*8,ly+22,nb,0xFFFFFF,1);
            }
        }
        char ns[2]; ns[0]=(char)('1'+i); ns[1]='\0';
        sys_draw_string(sx+1,ly+5,ns,sel?0xFFD040:0x506070,1);
    }

    /* ---- ETIQUETA: ferramenta + bloco ---- */
    {
        char lab[64]; lab[0]='\0';
        s_copy(lab,sizeof(lab),g_ferr_nome[g_ferr]);
        if(g_ferr==F_MAO && g_inv[g_slot].tipo!=B_AR){
            s_cat(lab,sizeof(lab)," + ");
            s_cat(lab,sizeof(lab),g_blocos[g_inv[g_slot].tipo].nome);
        }
        int tw=(int)strlen(lab)*8;
        int tx=GX+(GW-tw)/2;
        graphics_fill_rect(tx-6,ly-18,tw+12,15,0x0A1018);
        Borda(tx-6,ly-18,tw+12,15,Shade(g_ferr_cor[g_ferr],-60));
        sys_draw_string(tx,ly-15,lab,g_ferr_cor[g_ferr],1);
    }
}

static void Render_Crafting(void){
    int bw=380, bh=250;
    int bx=GX+(GW-bw)/2, by=GY+(GH-bh)/2-10;

    graphics_fill_rect(bx,by,bw,bh,0x181C28);
    Borda(bx,by,bw,bh,0xC08850);
    Borda(bx+2,by+2,bw-4,bh-4,0x704828);

    sys_draw_string(bx+14,by+10,"CRAFTING",0xFFC040,2);
    sys_draw_string(bx+bw-108,by+14,"T fechar",0x708090,1);
    Borda(bx+12,by+34,bw-24,1,0x404858);

    int y0=by+44, lh=24;
    for(int i=0;i<NUM_RECEITAS;i++){
        int y=y0+i*lh;
        bool sel=(i==g_craft_sel);
        bool pode=Receita_Possivel(i);

        if(sel){
            graphics_fill_rect(bx+10,y-3,bw-20,21,0x283040);
            Borda(bx+10,y-3,bw-20,21,0xFFC040);
        }

        /* icon do resultado */
        int ot=g_rec[i].out_tipo;
        if(i==6){
            graphics_fill_rect(bx+16,y+2,14,12,0xA0A8B0);
            graphics_fill_rect(bx+18,y+4,10,8,0x2868C0);
        } else if(ot!=B_AR){
            graphics_fill_rect(bx+16,y+2,14,12,g_blocos[ot].cor);
            Borda(bx+16,y+2,14,12,Shade(g_blocos[ot].cor,-40));
        }

        sys_draw_string(bx+36,y+3,g_rec[i].nome,
                        pode?(sel?0xFFFFFF:0xC0D0E0):0x606870,1);

        /* ingredientes */
        char ing[64]; ing[0]='\0';
        if(g_rec[i].in_tipo!=B_AR){
            num_cat(ing,sizeof(ing),g_rec[i].in_qtd);
            s_cat(ing,sizeof(ing)," ");
            s_cat(ing,sizeof(ing),g_blocos[g_rec[i].in_tipo].nome);
        }
        if(g_rec[i].in2_tipo!=B_AR){
            s_cat(ing,sizeof(ing)," + ");
            num_cat(ing,sizeof(ing),g_rec[i].in2_qtd);
            s_cat(ing,sizeof(ing)," ");
            s_cat(ing,sizeof(ing),g_blocos[g_rec[i].in2_tipo].nome);
        }
        int tw=(int)strlen(ing)*8;
        sys_draw_string(bx+bw-tw-16,y+3,ing,pode?0x80A0B0:0x505860,1);
    }

    Borda(bx+12,by+bh-32,bw-24,1,0x404858);
    sys_draw_string(bx+14,by+bh-24,"Z/X escolher   ENTER criar",0x90A0B0,1);
    if(g_modo==MODO_CRIATIVO)
        sys_draw_string(bx+14,by+bh-13,"CRIATIVO: materiais infinitos",0x40A8D8,1);
}

/* ============================================================================
   [26] PAINEL
============================================================================ */

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"LBF CRAFT",0x4CAF50,1); y+=13;
    sys_draw_string(PX+12,y,"versao 2.0",0x607090,1); y+=16;

    sys_draw_string(PX+12,y,g_modo==MODO_CRIATIVO?"CRIATIVO":"SOBREVIVENCIA",
                    g_modo==MODO_CRIATIVO?0x40A8D8:0x4CAF50,1);
    sys_draw_string(PX+PW-52,y,mudo?"MUDO":"SOM",mudo?0x804040:0x40A060,1);
    y+=13;

    if(g_modo==MODO_CRIATIVO){
        sys_draw_string(PX+12,y,g_p.voando?"VOANDO":"ANDANDO",0x90A0B0,1);
        y+=13;
    } else {
        int nc=(g_p.vida+1)/2;
        for(int i=0;i<10;i++){
            int hx=PX+12+i*13;
            uint32_t hc=(i<nc)?0xE04050:0x303840;
            graphics_fill_rect(hx,y+1,4,3,hc);
            graphics_fill_rect(hx+5,y+1,4,3,hc);
            graphics_fill_rect(hx,y+3,9,3,hc);
            graphics_fill_rect(hx+2,y+6,5,2,hc);
        }
        y+=12;
        
        /* barra de fome: 10 icones de perna de peru */
        {
            int nf=(g_fome+1)/2;
            for(int i=0;i<10;i++){
                int hx=PX+12+i*13;
                uint32_t fc=(i<nf)?0xC08040:0x303840;
                graphics_fill_rect(hx+2,y,5,5,fc);
                graphics_fill_rect(hx,y+4,9,3,fc);
                if(i<nf) graphics_fill_rect(hx+3,y+1,2,2,Shade(fc,40));
            }
            y+=10;
            if(g_perto_fogo){
                sys_draw_string(PX+12,y,"A CURAR (FOGUEIRA)",0xFF9040,1);
                y+=11;
            }
        }
        
        if(g_p.na_agua){
            int nb=g_p.ar*10/600;
            for(int i=0;i<10;i++)
                graphics_fill_rect(PX+12+i*13,y,8,5,(i<nb)?0x40A0E0:0x203040);
            y+=9;
        }
    }
    y+=3;

    int bc=(int)(g_p.x/TILE);
    sys_draw_string(PX+12,y,g_biomas[Bioma_Em(bc)].nome,0x60C0E0,1); y+=13;

    /* clima e hora */
    {
        const char* cn[]={"LIMPO","CHUVA","NEVE","TEMPESTADE"};
        uint32_t cc[]={0x80E0A0,0x60A0E0,0xD0E8FF,0xA080E0};
        sys_draw_string(PX+12,y,cn[g_clima],cc[g_clima],1);
        int lg=Luz_Global();
        const char* hn=(lg>85)?"DIA":(lg>45)?"CREPUSC":"NOITE";
        sys_draw_string(PX+100,y,hn,(lg>85)?0xFFD040:(lg>45)?0xFF9040:0x6080C0,1);
        y+=11;
        graphics_fill_rect(PX+12,y,PW-24,3,0x203040);
        int w=(int)(((uint64_t)(PW-24)*dia_timer)/CFG_DIA_FRAMES);
        graphics_fill_rect(PX+12,y,w,3,0xFFD040);
        y+=10;
    }

    b[0]='\0';
    s_copy(b,sizeof(b),"X "); num_cat(b,sizeof(b),(int)(g_p.x/TILE));
    s_cat(b,sizeof(b)," Y "); num_cat(b,sizeof(b),(int)(g_p.y/TILE));
    {
        int c=bc; if(c<0)c=0; if(c>=WORLD_COLS)c=WORLD_COLS-1;
        int prof=(int)(g_p.y/TILE)-g_altura[c];
        s_cat(b,sizeof(b),prof>0?"  p":"  a");
        num_cat(b,sizeof(b),prof>0?prof:-prof);
    }
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=14;

    /* ferramenta activa */
    sys_draw_string(PX+12,y,"FERRAMENTA",0x8090A0,1); y+=11;
    sys_draw_string(PX+12,y,g_ferr_nome[g_ferr],g_ferr_cor[g_ferr],1);
    sys_draw_string(PX+100,y,"V troca",0x607080,1); y+=13;

    /* alvo */
    sys_draw_string(PX+12,y,"ALVO",0x8090A0,1); y+=11;
    if(!cur_valido){
        sys_draw_string(PX+12,y,"(clica p/ marcar)",0x607080,1); y+=11;
    } else {
        b[0]='\0';
        num_cat(b,sizeof(b),mark_c); s_cat(b,sizeof(b),",");
        num_cat(b,sizeof(b),mark_r);
        s_cat(b,sizeof(b),cur_alcance?" PRONTO":" LONGE");
        sys_draw_string(PX+12,y,b,cur_alcance?0x50D060:0xC08030,1); y+=11;
        /* o que o 2o clique vai fazer, conforme a ferramenta */
        const char* acc;
        int t=Cel(mark_c,mark_r);
        if(g_ferr==F_BALDE)       acc="despejar agua";
        else if(g_ferr==F_TOCHA)  acc="por tocha";
        else if(g_ferr==F_PICARETA) acc="partir rapido";
        else acc=(t==B_AR||t==B_AGUA)?"colocar bloco":"partir bloco";
        b[0]='\0';
        s_copy(b,sizeof(b),"2o clique: "); s_cat(b,sizeof(b),acc);
        sys_draw_string(PX+12,y,b,0x708090,1); y+=11;
    }
    y+=3;

    /* criaturas proximas */
    {
        int perto=0, hostis=0;
        for(int i=0;i<MAX_MOBS;i++){
            if(!g_mob[i].ativo) continue;
            float d=fabsf_(g_mob[i].x-g_p.x);
            if(d<TILE*14){
                perto++;
                if(g_mobs_t[g_mob[i].tipo].hostil) hostis++;
            }
        }
        b[0]='\0';
        s_copy(b,sizeof(b),"criaturas "); num_cat(b,sizeof(b),perto);
        sys_draw_string(PX+12,y,b,0x90A0B0,1);
        if(hostis>0){
            b[0]='\0'; num_cat(b,sizeof(b),hostis); s_cat(b,sizeof(b),"!");
            sys_draw_string(PX+110,y,b,0xFF6040,1);
        }
        y+=13;
    }

    /* estatisticas */
    b[0]='\0'; s_copy(b,sizeof(b),"part "); num_cat(b,sizeof(b),blocos_partidos);
    s_cat(b,sizeof(b)," post "); num_cat(b,sizeof(b),blocos_postos);
    sys_draw_string(PX+12,y,b,0xC08050,1); y+=11;
    b[0]='\0'; s_copy(b,sizeof(b),"craft "); num_cat(b,sizeof(b),itens_criados);
    s_cat(b,sizeof(b)," cacas "); num_cat(b,sizeof(b),mobs_mortos);
    sys_draw_string(PX+12,y,b,0x50A060,1); y+=11;
    b[0]='\0'; s_copy(b,sizeof(b),"prof max "); num_cat(b,sizeof(b),prof_max);
    if(g_tem_balde) s_cat(b,sizeof(b),"  BALDE");
    sys_draw_string(PX+12,y,b,0x8090C0,1); y+=15;

    sys_draw_string(PX+12,y,"CONTROLOS",0x8090A0,1); y+=11;
    sys_draw_string(PX+12,y,"A/D andar  ESP pular",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"SHIFT correr  F voar",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"clique 1 marca 2 age",0xE0C060,1); y+=10;
    sys_draw_string(PX+12,y,"X parte  C coloca",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"Q/E 1-9 escolher",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"T crafting  B balde",0xE0C060,1); y+=10;
    sys_draw_string(PX+12,y,"G modo  N mundo",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"P pausa  M som",0x607080,1); y+=10;
    sys_draw_string(PX+12,y,"R comer  V ferramenta",0xE0C060,1); y+=10;
    sys_draw_string(PX+12,y,"V ferramenta  ESC sai",0xE0C060,1);
}

/* ============================================================================
   [27] RENDER DO JOGO
============================================================================ */

static void Render_Game(void){
    Render_Cenario();
    Render_Inventario();
    if(g_craft_aberto) Render_Crafting();

    if(msg_timer>0 && !g_craft_aberto){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    if(pausado){
        int cx=GX+GW/2, cy=GY+GH/2;
        graphics_fill_rect(cx-110,cy-30,220,60,0x102040);
        Borda(cx-110,cy-30,220,60,0x4080D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"P para continuar",0xFFD700,1);
    }

    if(morte_timer>0){
        int cx=GX+GW/2, cy=GY+GH/2;
        graphics_fill_rect(cx-120,cy-24,240,48,0x301018);
        Borda(cx-120,cy-24,240,48,0xA03040);
        sys_draw_string(cx-88,cy-8,"A VOLTAR AO INICIO...",0xFFFFFF,1);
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
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0) memset(b0,0,WIN_W*WIN_H*4);
    if(b1) memset(b1,0,WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

/* ============================================================================
   [28] MAIN
============================================================================ */

int main(int argc,char** argv){
    (void)argc; (void)argv;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();

    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1) return -1;

    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,0x0A0E18);

    Gerar_SFX();
    hda_abrir();

    Gerar_Mundo(semente);
    Init_Atmosfera();
    Recalcular_Luz();
    Escolher_Nascimento();
    Inv_Criativo();
    Nascer();
    mus_bioma_actual=-1;
    Verificar_Musica_Bioma();

    cam_x=g_p.x+g_p.w*0.5f-(float)GW*0.5f;
    cam_y=g_p.y+g_p.h*0.5f-(float)GH*0.5f;
    {
        float mx=(float)(WORLD_COLS*TILE-GW);
        float my=(float)(WORLD_ROWS*TILE-GH);
        if(cam_x<0)cam_x=0; if(cam_x>mx)cam_x=mx;
        if(cam_y<0)cam_y=0; if(cam_y>my)cam_y=my;
        cam_ix=(int)(cam_x+0.5f);
        cam_iy=(int)(cam_y+0.5f);
    }

    dia_timer=CFG_DIA_FRAMES/2;
    Msg("CLICA PARA MARCAR, OUTRA VEZ PARA AGIR. T = CRAFTING");

    Flush();

    bool ultimo_foco=false;
    uint64_t kb_ant=0;
    static int mouse_down=0, click_quiet=3;
    static int ultimo_x=0, ultimo_y=0;

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){ Tratar_Fechamento(); break; }

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow) ((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            if(!focado){
                k_esq=k_dir=k_cima=k_baixo=k_corre=k_pulo=false;
                mouse_esq=false;
                kb_ant=0;
            }
        }

        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        if(focado){
            /* movimento so quando o crafting esta fechado */
            if(!g_craft_aberto){
                k_esq   =(kb&KB_LEFT)!=0;
                k_dir   =(kb&KB_RIGHT)!=0;
                k_cima  =(kb&KB_UP)!=0;
                k_baixo =(kb&KB_DOWN)!=0;
                k_corre =(kb&KB_SHIFT)!=0;

                uint64_t mask_pulo=KB_SPACE|KB_UP;
                bool pulo_agora=(kb&mask_pulo)!=0;
                if(pulo_agora && !(kb_ant&mask_pulo) && !pausado)
                    g_p.jump_buf=JUMP_BUF_C;
                k_pulo=pulo_agora;
            } else {
                k_esq=k_dir=k_cima=k_baixo=k_corre=k_pulo=false;
            }

#ifdef KB_F
            if((kb&KB_F)&&!(kb_ant&KB_F) && !g_craft_aberto){
                if(g_modo==MODO_CRIATIVO){
                    g_p.voando=!g_p.voando;
                    Msg(g_p.voando?"VOO LIGADO":"VOO DESLIGADO");
                } else Msg("VOO SO NO CRIATIVO (G)");
            }
#endif
#ifdef KB_G
            if((kb&KB_G)&&!(kb_ant&KB_G) && !g_craft_aberto) Alternar_Modo();
#endif
#ifdef KB_Q
            if((kb&KB_Q)&&!(kb_ant&KB_Q)){
                if(g_craft_aberto){
                    g_craft_sel--; if(g_craft_sel<0) g_craft_sel=NUM_RECEITAS-1;
                } else {
                    g_slot--; if(g_slot<0) g_slot=CF_INV_SLOTS-1;
                    if(g_inv[g_slot].tipo!=B_AR) Msg(g_blocos[g_inv[g_slot].tipo].nome);
                }
            }
#endif
#ifdef KB_E
            if((kb&KB_E)&&!(kb_ant&KB_E)){
                if(g_craft_aberto){
                    g_craft_sel++; if(g_craft_sel>=NUM_RECEITAS) g_craft_sel=0;
                } else {
                    g_slot++; if(g_slot>=CF_INV_SLOTS) g_slot=0;
                    if(g_inv[g_slot].tipo!=B_AR) Msg(g_blocos[g_inv[g_slot].tipo].nome);
                }
            }
#endif
#ifdef KB_Z
            if((kb&KB_Z)&&!(kb_ant&KB_Z) && g_craft_aberto){
                g_craft_sel--; if(g_craft_sel<0) g_craft_sel=NUM_RECEITAS-1;
            }
#endif
#ifdef KB_X
            if((kb&KB_X)&&!(kb_ant&KB_X)){
                if(g_craft_aberto){
                    g_craft_sel++; if(g_craft_sel>=NUM_RECEITAS) g_craft_sel=0;
                } else if(!pausado && acao_cool==0) Tecla_Partir();
            }
#endif
#ifdef KB_C
            if((kb&KB_C)&&!(kb_ant&KB_C) && !g_craft_aberto
               && !pausado && acao_cool==0) Tecla_Colocar();
#endif
#ifdef KB_T
            if((kb&KB_T)&&!(kb_ant&KB_T)){
                g_craft_aberto=!g_craft_aberto;
                if(g_craft_aberto){ g_craft_sel=0; mouse_esq=false; }
                Msg(g_craft_aberto?"CRAFTING — Z/X ESCOLHE, ENTER CRIA"
                                  :"CRAFTING FECHADO");
            }
#endif
#ifdef KB_B
            if((kb&KB_B)&&!(kb_ant&KB_B) && !g_craft_aberto && !pausado)
                Usar_Balde();
#endif
#ifdef KB_ENTER
            if((kb&KB_ENTER)&&!(kb_ant&KB_ENTER) && g_craft_aberto)
                Craft_Executar(g_craft_sel);
#endif
#ifdef KB_P
            if((kb&KB_P)&&!(kb_ant&KB_P) && !g_craft_aberto){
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
#ifdef KB_V
            if((kb&KB_V)&&!(kb_ant&KB_V) && !g_craft_aberto)
                Ciclar_Ferramenta();
#endif
#ifdef KB_R
            if((kb&KB_R)&&!(kb_ant&KB_R) && !g_craft_aberto && !pausado)
                Comer();
#endif
            if((kb&KB_N)&&!(kb_ant&KB_N) && !g_craft_aberto){
                semente=semente*1664525u+1013904223u;
                Gerar_Mundo(semente);
                Init_Atmosfera();
                Recalcular_Luz();
                Escolher_Nascimento();
                Nascer();
                if(g_modo==MODO_CRIATIVO) Inv_Criativo(); else Inv_Limpar();
                cam_x=g_p.x-(float)GW*0.5f;
                cam_y=g_p.y-(float)GH*0.5f;
                if(cam_x<0)cam_x=0;
                if(cam_y<0)cam_y=0;
                cam_ix=(int)(cam_x+0.5f);
                cam_iy=(int)(cam_y+0.5f);
                mus_pronta=false; mus_bioma=-1; mus_bioma_actual=-1;
                Verificar_Musica_Bioma();
                Tocar(S_NOVO,1);
                Msg("NOVO MUNDO");
            }
            if((kb&KB_ESC)&&!(kb_ant&KB_ESC)){
                if(g_craft_aberto){ g_craft_aberto=false; Msg("CRAFTING FECHADO"); }
                else { Tratar_Fechamento(); break; }
            }

            kb_ant=kb;

            /* canal de caracteres: numeros e letras alternativas */
            char key=get_key();
            bool ja_agiu=(acao_cool>0);
            if(key>='1'&&key<='9' && !g_craft_aberto){
                int s=key-'1';
                if(s<CF_INV_SLOTS){
                    g_slot=s;
                    if(g_inv[g_slot].tipo!=B_AR)
                        Msg(g_blocos[g_inv[g_slot].tipo].nome);
                }
            }
            else if(key=='t'||key=='T'){
                g_craft_aberto=!g_craft_aberto;
                if(g_craft_aberto){ g_craft_sel=0; mouse_esq=false; }
            }
            else if(g_craft_aberto){
                if(key=='z'||key=='Z'){
                    g_craft_sel--; if(g_craft_sel<0) g_craft_sel=NUM_RECEITAS-1;
                }
                else if(key=='x'||key=='X'){
                    g_craft_sel++; if(g_craft_sel>=NUM_RECEITAS) g_craft_sel=0;
                }
                else if(key=='\n'||key=='\r') Craft_Executar(g_craft_sel);
            }
            else if((key=='v'||key=='V')&&!g_craft_aberto) Ciclar_Ferramenta();
            else if((key=='x'||key=='X')&&!pausado&&!ja_agiu){
                g_ferr=F_PICARETA; Executar_Ferramenta();
            }
            else if((key=='c'||key=='C')&&!pausado&&!ja_agiu){
                g_ferr=F_MAO; Executar_Ferramenta();
            }
            else if((key=='b'||key=='B')&&!pausado){
                g_ferr=F_BALDE; Executar_Ferramenta();
            }
            else if((key=='r'||key=='R')&&!pausado) Comer();
        }

           /* ---------------- RATO ----------------
           [FIX] O Explorer reenvia has_click_event enquanto o botao
           esta down. Sem latch, o frame seguinte via a mesma celula
           e executava — parecia que um clique fazia tudo.
           
             pressao NOVA -> marca ou executa
             continuacao  -> nada (a escavacao corre no Update)
           
           Largou o botao -> latch liberto, pronto para novo clique. */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;
            int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
            int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
            ultimo_x=rx; ultimo_y=ry;
            mouse_down=1;

            if(focado && !pausado && !g_craft_aberto && morte_timer==0 &&
               rx>=GX && rx<GX+GW && ry>=GY && ry<GY+GH){

                int wc=(cam_ix+(rx-GX))/TILE;
                int wr=(cam_iy+(ry-GY))/TILE;
                bool dentro=(wc>=0&&wc<WORLD_COLS&&wr>=0&&wr<WORLD_ROWS);

                if(!dentro){
                    mark_valido=false; mouse_esq=false;
                }
                else if(!botao_ja_agiu){
                    /* ---- PRESSAO NOVA ---- */
                    bool mesma=(mark_valido && wc==mark_c && wr==mark_r);

                    if(!mesma){
                        /* so marca, nao altera nada */
                        mark_c=wc; mark_r=wr; mark_valido=true;
                        mouse_esq=false;
                        Escavar_Reset();
                        Atualizar_Cursor();
                        botao_ja_agiu=true;
                        if(!cur_alcance) Msg("MARCADO — APROXIMA-TE");
                        else Msg("MARCADO — CLICA OUTRA VEZ PARA AGIR");
                    }
                    else {
                        /* segunda pressao na mesma celula: executar */
                        Atualizar_Cursor();
                        botao_ja_agiu=true;
                        if(!cur_alcance){ Msg("LONGE DEMAIS"); mouse_esq=false; }
                        else if(acao_cool>0) mouse_esq=false;
                        else Executar_Ferramenta();
                    }
                }
                /* continuacao: nada aqui. Update_Escavacao trata do hold. */
            }
            events_process_mouse(rx,ry,1,0);
            GUI_ProcessMouseClick(&MyApp,rx,ry);
        } else {
            if(click_quiet<3) click_quiet++;
        }

        if(click_quiet>=3 && mouse_down){
            events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            mouse_down=0;
            mouse_esq=false;
            botao_ja_agiu=false;      /* liberta o latch */
            Escavar_Reset();
        }

        Update_Game();
        Flush();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
