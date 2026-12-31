/* ============================================================================
   BOMBERMAN LBF v4.1 — NOVA BASE DOS JOGOS LBF-OS
   Corrida de labirintos com bombas + INTEL HDA
   
   ARQUITECTURA EM TRES CAMADAS (igual ao Top Gear, Space Invaders, Arkanoid)
   ---------------------------------------------------------------------------
   BM_CONFIG.H   limites e valores base       (compilacao)
   BM_RUNTIME.H  configuracao viva + paleta   (execucao, sem desenho)
   BM_MENU.H     menu sobre o jogo            (execucao, com desenho)
   bomberman.c   motor do jogo + musica
   
   ORDEM DE INCLUDE
   ---------------------------------------------------------------------------
   1. headers do sistema
   2. BM_CONFIG.H + BM_RUNTIME.H      <- no topo
   3. ... codigo do jogo ...
   4. BM_MENU.H na seccao [24]        <- depois do Render_Cenario
   
   A MUSICA esta DENTRO deste ficheiro, na seccao [6b], como nos outros
   jogos da base. Nao ha header de musica separado.
   
   ---------------------------------------------------------------------------
   AUDIO — HDA nao-blocante, orcamento por tempo real
   ---------------------------------------------------------------------------
   Blocos de 40 ms produzidos a cada 45 ms reais = 89% do consumo.
   O ring esvazia devagar, latencia ~20 ms, eventos nitidos sem eco.
   Envio nunca dorme: se o ring recusa, descarta e retorna.
   
   ---------------------------------------------------------------------------
   MUSICA — tema tradicional do Bomberman
   ---------------------------------------------------------------------------
   Marchinha alegre: melodia saltitante em staccato, baixo "oom-pah"
   alternado (fundamental/quinta), acordes no contratempo e bateria.
   32 compassos (16 tema A + 16 ponte B), ~29 s em loop a 132 BPM.
   Oito transposicoes, uma por labirinto.
   
   ---------------------------------------------------------------------------
   JOGABILIDADE — intacta da v3.3
   ---------------------------------------------------------------------------
   [1] Porta abre independente da ordem: revelada && inimigos<=0,
       verificado TODOS os frames. Farol dourado quando aberta.
   [2] Power-up R — bomba relogio, detona com J ou ENTER.
   [3] Power-up P — passa-paredes, atravessa blocos destrutiveis.
   
   IA com mapa de perigo, BFS de fuga e caca, quatro personalidades,
   memoria de 6 celulas, coordenacao entre inimigos.
   8 temas visuais com paredes e blocos proprios.
   
   CONTROLES
     WASD / setas    mover
     ESPACO          plantar bomba
     J ou ENTER      detonar bomba relogio
     ESC             pausa      M mute      R reiniciar
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

/* --- camada de configuracao: limites primeiro, estado vivo depois --- */
#include "BM_CONFIG.H"
#include "BM_RUNTIME.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

/* ============================================================================
   [1] CONSTANTES DERIVADAS
============================================================================ */

#define APP_TITLE   CFG_NOME_JOGO " " CFG_VERSAO

#define MAX_BOMBAS  BM_MAX_BOMBAS
#define MAX_INIM    BM_MAX_INIM
#define MAX_POWER   BM_MAX_POWER
#define MAX_PARTS   BM_MAX_PARTS
#define MAX_AMB     BM_MAX_AMB
#define N_FASES     BM_N_FASES

#define MEM_CELULAS BM_MEM_CELULAS
#define BFS_MAX     BM_BFS_MAX

#define HS_FILE     CFG_HS_FILE
#define M_PI_F      3.14159265358979f

#define VEL_JOGADOR_MAX   ((float)CFG_VEL_JOG_MAX/10.0f)

#define PAVIO_FRAMES    CFG_PAVIO_FRAMES
#define FOGO_FRAMES     CFG_FOGO_FRAMES
#define INVENC_FRAMES   CFG_INVENC_FRAMES
#define COMBO_JANELA    CFG_COMBO_JANELA

#define MAX_FOGO_ART    170
#define MAX_CONFETE     90

enum {
    AMB_NADA=0, AMB_FOLHAS, AMB_AREIA, AMB_CHUVA, AMB_NEVE,
    AMB_POEIRA, AMB_BRUMA, AMB_GAIVOTA, AMB_BRASA
};

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
   
   Os primeiros sao exigidos pelo BM_MENU.H.
============================================================================ */

static void Novo_Jogo(void);
static void Tratar_Fechamento_Software(void);
static void Render_Cenario(void);
static void Render_Game(void);
static void Render_Painel(void);

static uint32_t Shade(uint32_t c,int d);
static uint32_t Mistura(uint32_t a,uint32_t b,int pct);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Nova_Fase(int f);
static void Salvar_Hiscore(void);
static void Audio_Stop(void);
static void Plantar_Bomba(void);
static void Detonar_Remoto(void);

/* ============================================================================
   [3] TIPOS DE CELULA, POWER-UP E INIMIGO
============================================================================ */

#define C_VAZIO     0
#define C_MURO      1
#define C_BLOCO     2

static int g_mapa[ROWS][COLS];

#define PU_BOMBA    0
#define PU_FOGO     1
#define PU_VELOC    2
#define PU_ESCUDO   3
#define PU_REMOTO   4
#define PU_PASSA    5
#define N_PU        6

static const char* pu_nome[N_PU] = {
    "BOMBA +1","FOGO +1","VELOCIDADE","ESCUDO",
    "BOMBA RELOGIO","PASSA-PAREDES"
};
static const char* pu_letra[N_PU] = { "B","F","V","E","R","P" };
static const uint32_t pu_cor[N_PU] = {
    0xE05050,0xFF9030,0x40C0E0,0x40A0E0,0xB060E0,0x50D080
};

#define IN_LENTO    0
#define IN_PATRULHA 1
#define IN_CACADOR  2
#define IN_FANTASMA 3
#define N_INIM      4

static const uint32_t cor_inim[N_INIM] = {
    0xF06888,0xF0A848,0x50D0E8,0xB888F0
};
static const int pts_inim[N_INIM] = { 100,150,250,400 };
static const char* nome_inim[N_INIM] = { "BALLOOM","ONIL","KONDORIA","PASS" };

static float Cel_X_Centro(int c){ return (float)(c*TILE); }
static float Cel_Y_Centro(int r){ return (float)(r*TILE); }

typedef struct {
    const char* nome;
    uint32_t fundo_topo, fundo_base;
    uint32_t chao_a, chao_b, chao_detalhe;
    uint32_t muro_base, muro_luz, muro_sombra, muro_detalhe;
    int      muro_estilo;
    uint32_t bloco_base, bloco_luz, bloco_sombra, bloco_junta;
    int      bloco_estilo;
    uint32_t porta_fechada, porta_aberta;
    int      amb_tipo;
    uint32_t amb_cor;
    uint32_t borda_maze;
} Tema;

static const Tema g_tema[N_FASES] = {
    { "CAMPO ABERTO",
      0x060C10,0x0E1A14,
      0x14301C,0x183820,0x1E4428,
      0x606878,0x8C94A4,0x383C48,0x4C7040,0,
      0xA06838,0xC08850,0x704820,0x805028,0,
      0x806040,0xFFD700,
      AMB_FOLHAS,0x4C9040,0x405878 },

    { "DESERTO",
      0x140C08,0x2A1C10,
      0xC0A060,0xC8A868,0xD0B070,
      0xB09060,0xD8BC88,0x786040,0x9C8050,1,
      0xC08850,0xE0A870,0x8C6030,0xA07040,1,
      0x906840,0xFFE080,
      AMB_AREIA,0xE0C890,0x8C7050 },

    { "CIDADE NOTURNA",
      0x04060C,0x0C1020,
      0x282C38,0x2C3040,0x343848,
      0x3C4050,0x5C6478,0x1C2028,0x484C60,2,
      0x8C6438,0xB08850,0x5C4020,0x6C4C28,2,
      0x605040,0xFFE060,
      AMB_CHUVA,0x8098C0,0x38405C },

    { "PLANICIE DE GELO",
      0x0C1420,0x1C2C40,
      0xD8E4F0,0xE0ECF8,0xF0F8FF,
      0x8CB4D8,0xC8E4FF,0x50708C,0xA8D0F0,3,
      0xC0D8E8,0xF0FCFF,0x8CA8C0,0xA8C4D8,3,
      0x7090A8,0xFFFFFF,
      AMB_NEVE,0xFFFFFF,0x6C90B0 },

    { "PASSEIO ALPINO",
      0x0A1018,0x18242C,
      0x5C5448,0x645C50,0x6C6458,
      0x787C84,0xA4A8B0,0x40444C,0x8C9098,4,
      0x8C7C68,0xAC9C84,0x5C5040,0x6C6050,4,
      0x706050,0xFFE8A0,
      AMB_POEIRA,0xA89880,0x60687C },

    { "CANYON VERMELHO",
      0x180C08,0x301810,
      0x9C6848,0xA47050,0xAC7858,
      0xA05838,0xC87850,0x683420,0xB06840,5,
      0xB07040,0xD09060,0x7C4C28,0x946030,5,
      0x885030,0xFFD070,
      AMB_POEIRA,0xD09060,0x8C5838 },

    { "PRAIA DE CORAL",
      0x081820,0x103040,
      0xD8C890,0xE0D098,0xE8DCA8,
      0xC0A898,0xF0DCD0,0x887068,0xE0B8B0,6,
      0x9C7848,0xC09860,0x6C5028,0x806030,6,
      0x806848,0xFFF0A0,
      AMB_GAIVOTA,0xF8F8FF,0x5088A0 },

    { "NUCLEO VULCANICO",
      0x100410,0x280C28,
      0x38283C,0x402C44,0x48344C,
      0x3C2848,0x6C4880,0x1C1024,0xC050A0,7,
      0x8040A0,0xC070E0,0x502868,0xE080FF,7,
      0x603870,0xFF80FF,
      AMB_BRASA,0xFF8040,0x7040A0 }
};

/* ============================================================================
   [4] ESTADO
============================================================================ */

/* Estado de ecra lido pelo Render_Game.
   1 = menu/config activo, 0 = jogo normal. */
static int bm_no_menu = 1;

typedef struct {
    float x,y;
    int   gx,gy;
    int   range;
    int   timer;
    bool  ativa;
    bool  remota;
} Bomba;

typedef struct {
    int  timer;
    bool ativo;
    int  tipo;
    int  dir;
} Fogo;

typedef struct {
    float x,y;
    int   dir_x,dir_y;
    int   tipo;
    bool  vivo;
    float vel, vel_base;
    int   estado;
    int   mem_c[MEM_CELULAS];
    int   mem_r[MEM_CELULAS];
    int   mem_n, mem_idx;
    int   alvo_c, alvo_r;
    int   bfs_idade;
    int   anim;
    int   ultima_cel;
} Inimigo;

typedef struct {
    int  gx,gy;
    int  tipo;
    bool ativo;
    int  vida;
} PowerUp;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
typedef struct { float x,y,vx,vy; int tam,fase; uint32_t cor; } Ambiental;
typedef struct { float x,y,dx,dy; int vida,maxvida; uint32_t cor; } FogoArt;
typedef struct { float x,y,vy,vx; int fase,tam; uint32_t cor; } Confete;

static Bomba   g_bombas[MAX_BOMBAS];
static Fogo    g_fogo[ROWS][COLS];
static Inimigo g_inim[MAX_INIM];
static PowerUp g_power[MAX_POWER];
static Particula g_parts[MAX_PARTS];
static Ambiental g_amb[MAX_AMB];
static int g_n_amb=0;

static FogoArt g_fart[MAX_FOGO_ART];
static Confete g_conf[MAX_CONFETE];
static bool celebrando=false;
static int  celeb_timer=0, prox_fogo=0;

static int g_perigo[ROWS][COLS];
static int g_perigo_sujo=1;

static float p_x,p_y;
static int   p_dir_x,p_dir_y;
static float p_vel;
static int   p_max_bombas,p_range;
static bool  p_escudo,p_remoto,p_passa;
static int   p_invenc,p_anim;
static bool  p_andando,p_dentro_bloco;

static int vidas,score,fase,hiscore;
static int combo,combo_max;
static int inim_vivos,blocos_rest;
static int combo_janela;

static int  porta_gx,porta_gy;
static bool porta_revelada,porta_aberta;

static int tick,msg_timer,shake,flash;
static char msg[64];

static bool pausado=false,mudo=false;
static bool game_over=false,fase_limpa=false,esperando=true;

static bool k_esq=false,k_dir=false,k_cima=false,k_baixo=false;
static int  ultimo_eixo=0;

static uint32_t rng_state=0xB0BEB011u;

static int bfs_fila[BFS_MAX];
static int bfs_pai[BFS_MAX];
static int bfs_dist[BFS_MAX];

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
static int rand_int(int n){
    if(n<=0) return 0;
    return (int)(frand()*(float)n)%n;
}
static float msin(float x){
    while(x> M_PI_F) x-=2.0f*M_PI_F;
    while(x<-M_PI_F) x+=2.0f*M_PI_F;
    float x2=x*x,x3=x*x2,x5=x3*x2,x7=x5*x2;
    return x-x3/6.0f+x5/120.0f-x7/5040.0f;
}
static float mcos(float x){ return msin(x+M_PI_F*0.5f); }
static float fabsf_(float a){ return a<0?-a:a; }
static int iabs(int a){ return a<0?-a:a; }

static uint32_t Shade(uint32_t c,int d){
    int r=(int)((c>>16)&0xFF)+d;
    int g=(int)((c>>8)&0xFF)+d;
    int b=(int)(c&0xFF)+d;
    if(r<0)r=0; if(r>255)r=255;
    if(g<0)g=0; if(g>255)g=255;
    if(b<0)b=0; if(b>255)b=255;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}

static uint32_t Mistura(uint32_t a,uint32_t b,int pct){
    int ar=(a>>16)&0xFF, ag=(a>>8)&0xFF, ab=a&0xFF;
    int br=(b>>16)&0xFF, bg=(b>>8)&0xFF, bb=b&0xFF;
    int r=ar+(br-ar)*pct/100;
    int g=ag+(bg-ag)*pct/100;
    int bl=ab+(bb-ab)*pct/100;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)bl;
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

static const Tema* Tema_Actual(void){
    int f=fase;
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;
    return &g_tema[f-1];
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    if(!Cfg.particulas) return;
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*4.0f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.0f;
            g_parts[i].vida=12+rand_int(16);
            g_parts[i].cor=cor;
            break;
        }
}

/* ============================================================================
   [6] AUDIO — HDA NAO-BLOCANTE
============================================================================ */

#define MIX_FRAMES      CFG_MIX_FRAMES
#define MIX_PERIODO_MS  CFG_MIX_PERIODO_MS
#define MIX_MAX_BLOCOS  CFG_MIX_MAX_BLOCOS
#define SFX_MAX         CFG_SFX_MAX
#define EV_SLOTS        CFG_EV_SLOTS
#define MUS_FRAMES      CFG_MUS_FRAMES
#define HDA_CHUNK       CFG_HDA_CHUNK

static uint64_t aud_t0=0, aud_ms_feitos=0;
static int aud_iniciado=0;

enum {
    S_PLANTA=0,S_EXPLODE,S_BLOCO,S_INIM_MORRE,S_POWER,S_MORTE,
    S_FASE,S_GAMEOVER,S_PORTA,S_ESCUDO,S_REMOTO,S_COMBO,S_INICIO,
    S_PASSA,S_FOGO_ART,S_CAMPEAO,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));
static int16_t g_musica[MUS_FRAMES*2] __attribute__((aligned(4096)));

static uint32_t mus_pos=0;
static bool mus_pronta=false;

typedef struct { int id; uint32_t pos; int prio; float vol; } EvSlot;
static EvSlot ev[EV_SLOTS];
static int ev_cool=0;

static int  hda_sid=-1;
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
    else    { hda_sid=-1; hda_activo=false; }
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
            case S_PLANTA: case S_BLOCO: case S_ESCUDO: case S_REMOTO:
                n=6500; break;
            case S_INIM_MORRE: case S_POWER: case S_PORTA: case S_COMBO:
            case S_PASSA: case S_FOGO_ART:
                n=9000; break;
            default: n=14000; break;
        }
        if(n>SFX_MAX) n=SFX_MAX;
        sfx_frames[s]=(uint32_t)n;

        float acc=0.0f;
        for(int i=0;i<n;i++){
            float t=(float)i/(float)n;
            float env=1.0f-t;
            float freq,val;
            switch(s){
                case S_PLANTA:
                    freq=320.0f-160.0f*t;
                    val=(msin(acc)*0.8f+(frand()-0.5f)*0.2f)*14000.0f*env*env;
                    break;
                case S_EXPLODE:
                    freq=140.0f-110.0f*t;
                    if(freq<25.0f) freq=25.0f;
                    val=(msin(acc)*0.35f+(frand()-0.5f)*0.65f)*20000.0f*env;
                    break;
                case S_BLOCO:
                    freq=420.0f-280.0f*t;
                    val=(msin(acc)*0.5f+(frand()-0.5f)*0.5f)*12000.0f*env*env;
                    break;
                case S_INIM_MORRE:
                    freq=820.0f-620.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*14000.0f*env;
                    break;
                case S_POWER:
                    freq=560.0f+880.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*14000.0f*(1.0f-t*0.5f);
                    break;
                case S_MORTE:
                    freq=460.0f-420.0f*t;
                    if(freq<32.0f) freq=32.0f;
                    val=(msin(acc)*0.7f+(frand()-0.5f)*0.3f)*17000.0f*env;
                    break;
                case S_FASE:{
                    int d=(int)(t*6.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=420.0f*m[d>5?5:d];
                    float loc=(t*6.0f)-(float)d;
                    val=msin(acc)*15000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_GAMEOVER:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,0.8f,0.63f,0.5f};
                    freq=380.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*16000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_PORTA:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.5f,2.0f};
                    freq=520.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)*14000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_ESCUDO:
                    freq=760.0f+260.0f*msin(t*28.0f);
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*11000.0f*env;
                    break;
                case S_REMOTO:
                    freq=1100.0f-500.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*3.0f)*0.4f)*11000.0f*env;
                    break;
                case S_COMBO:
                    freq=800.0f+420.0f*msin(t*24.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*12000.0f*env;
                    break;
                case S_PASSA:
                    freq=420.0f+620.0f*t+90.0f*msin(t*40.0f);
                    val=(msin(acc)*0.5f+msin(acc*2.02f)*0.3f+msin(acc*3.01f)*0.2f)
                        *13000.0f*(1.0f-t*0.45f);
                    break;
                case S_FOGO_ART:
                    if(t<0.10f){
                        freq=900.0f;
                        val=(frand()-0.5f)*16000.0f*(1.0f-t/0.10f);
                    } else {
                        freq=1500.0f-1100.0f*t;
                        val=(msin(acc)*0.4f+(frand()-0.5f)*0.6f)*11000.0f*env*env;
                    }
                    break;
                case S_CAMPEAO:{
                    int d=(int)(t*7.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f,4.0f};
                    freq=440.0f*m[d>6?6:d];
                    float loc=(t*7.0f)-(float)d;
                    val=(msin(acc)*0.55f+msin(acc*2.0f)*0.30f+msin(acc*3.0f)*0.15f)
                        *15000.0f*(1.0f-loc*0.35f)*(1.0f-t*0.25f);
                    break;}
                default:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.5f,2.0f};
                    freq=440.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=msin(acc)*14000.0f*(1.0f-loc*0.5f);
                    break;}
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
   [6b] MUSICA — TEMA TRADICIONAL DO BOMBERMAN
   
   Vive AQUI, dentro do ficheiro do jogo, como no Top Gear, Space Invaders
   e Arkanoid. Nao ha header de musica separado.
   
   Estrutura: marchinha alegre em 32 compassos de 4 tempos, subdivididos
   em 16 semicolcheias cada = 512 posicoes. A 132 BPM dao ~29 segundos,
   em loop continuo.
   
     Compassos  0..15  SECCAO A — tema principal, saltitante
     Compassos 16..31  SECCAO B — ponte lirica, resolve de volta ao A
   
   Quatro camadas:
     MELODIA   staccato com 3 harmonicos, uma oitava acima
     BAIXO     "oom-pah" alternado fundamental/quinta, uma oitava abaixo
     HARMONIA  acordes curtos no contratempo (o "chuck" da marchinha)
     BATERIA   bumbo nos tempos 1 e 3, caixa no 2 e 4, chimbal nas colcheias
   
   Oito transposicoes, uma por labirinto: o tema e sempre reconhecivel
   mas cada fase tem a sua cor tonal.
   
   Pre-gerada uma vez por fase — custo zero em runtime.
============================================================================ */

#define MUS_BPM         132
#define MUS_PASSOS_COMP 16
#define MUS_COMPASSOS   32
#define MUS_TOTAL       (MUS_PASSOS_COMP * MUS_COMPASSOS)   /* 512 */

/* Escala cromatica a partir da fundamental:
   0=tonica 2=2a 4=3a 5=4a 7=5a 9=6a 11=7a 12=oitava
   14=9a 16=10a 17=11a 19=12a      -1 = silencio (staccato) */

static const int8_t mus_mel[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    /* --- SECCAO A --- */
    { 12,12,-1,12, 16,16,-1,12, 14,14,-1, 9, 12,12,-1,-1 },
    {  7, 7,-1, 9, 11,11,-1, 7,  9, 9,-1, 4,  7, 7,-1,-1 },
    { 12,12,-1,14, 16,16,-1,17, 19,19,-1,16, 14,14,-1,-1 },
    { 12,12,-1, 9,  7, 7,-1, 4,  5, 5,-1, 7,  9, 9,-1,-1 },
    { 12,12,-1,12, 16,16,-1,12, 14,14,-1, 9, 12,12,-1,-1 },
    { 14,14,-1,12, 11,11,-1, 9,  7, 7,-1, 9, 11,11,-1,-1 },
    { 12,12,-1,16, 19,19,-1,16, 14,14,-1,12, 14,14,-1,-1 },
    { 16,16,-1,14, 12,12,-1, 9,  7, 7,-1,-1,  7, 7,-1,-1 },
    {  4, 4,-1, 7,  9, 9,-1,12, 14,14,-1,12,  9, 9,-1,-1 },
    { 11,11,-1, 9,  7, 7,-1, 5,  4, 4,-1, 5,  7, 7,-1,-1 },
    {  9, 9,-1,12, 14,14,-1,16, 17,17,-1,16, 14,14,-1,-1 },
    { 12,12,-1,11,  9, 9,-1, 7,  5, 5,-1, 4,  2, 2,-1,-1 },
    {  0, 0,-1, 4,  7, 7,-1, 9, 12,12,-1, 9,  7, 7,-1,-1 },
    {  5, 5,-1, 7,  9, 9,-1,11, 12,12,-1,11,  9, 9,-1,-1 },
    {  7, 7,-1, 9, 11,11,-1,12, 14,14,-1,16, 17,17,-1,-1 },
    { 19,19,-1,17, 16,16,-1,14, 12,12,-1,-1, 12,12,-1,-1 },
    /* --- SECCAO B --- */
    { 16,16,16,-1, 14,14,14,-1, 12,12,12,-1,  9, 9, 9,-1 },
    { 11,11,11,-1,  9, 9, 9,-1,  7, 7, 7,-1,  4, 4, 4,-1 },
    {  5, 5, 5,-1,  7, 7, 7,-1,  9, 9, 9,-1, 11,11,11,-1 },
    { 12,12,12,12, 12,-1,-1,-1,  9, 9,-1, 7,  9, 9,-1,-1 },
    { 16,16,16,-1, 17,17,17,-1, 19,19,19,-1, 16,16,16,-1 },
    { 14,14,14,-1, 12,12,12,-1, 11,11,11,-1,  9, 9, 9,-1 },
    {  7, 7,-1, 9, 11,11,-1,12, 14,14,-1,16, 19,19,-1,-1 },
    { 17,17,-1,16, 14,14,-1,12, 11,11,-1, 9,  7, 7,-1,-1 },
    { 12,12,-1,12, 16,16,-1,12, 14,14,-1, 9, 12,12,-1,-1 },
    {  7, 7,-1, 9, 11,11,-1, 7,  9, 9,-1, 4,  7, 7,-1,-1 },
    { 12,12,-1,14, 16,16,-1,17, 19,19,-1,16, 14,14,-1,-1 },
    { 12,12,-1, 9,  7, 7,-1, 4,  5, 5,-1, 7,  9, 9,-1,-1 },
    {  4, 4,-1, 7,  9, 9,-1,12, 14,14,-1,16, 17,17,-1,-1 },
    { 19,19,-1,16, 14,14,-1,12, 11,11,-1, 9,  7, 7,-1,-1 },
    {  5, 5,-1, 7,  9, 9,-1,11, 12,12,-1,14, 16,16,-1,-1 },
    { 12,12,12,12, 12,-1,-1,-1,  7, 7,-1,-1, 12,12,-1,-1 }
};

/* Baixo "oom-pah": fundamental nos tempos 1 e 3, quinta no 2 e 4 */
static const int8_t mus_baixo[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1,-1,-1 },
    {  5,-1,-1,-1, 12,-1,-1,-1,  5,-1,-1,-1, 12,-1,-1,-1 },
    {  7,-1,-1,-1, 14,-1,-1,-1,  7,-1,-1,-1, 14,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1,-1,-1 },
    {  9,-1,-1,-1, 16,-1,-1,-1,  9,-1,-1,-1, 16,-1,-1,-1 },
    {  5,-1,-1,-1, 12,-1,-1,-1,  5,-1,-1,-1, 12,-1,-1,-1 },
    {  7,-1,-1,-1, 14,-1,-1,-1,  7,-1,-1,-1,  7,-1, 7,-1 },
    {  4,-1,-1,-1, 11,-1,-1,-1,  4,-1,-1,-1, 11,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1,-1,-1 },
    {  9,-1,-1,-1, 16,-1,-1,-1,  9,-1,-1,-1, 16,-1,-1,-1 },
    {  5,-1,-1,-1, 12,-1,-1,-1,  7,-1,-1,-1, 14,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1,-1,-1 },
    {  5,-1,-1,-1, 12,-1,-1,-1,  5,-1,-1,-1, 12,-1,-1,-1 },
    {  7,-1,-1,-1, 14,-1,-1,-1,  7,-1,-1,-1, 14,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1, 7,-1 },
    {  5,-1,-1,-1,  5,-1,-1,-1,  5,-1,-1,-1,  5,-1,-1,-1 },
    {  4,-1,-1,-1,  4,-1,-1,-1,  4,-1,-1,-1,  4,-1,-1,-1 },
    {  2,-1,-1,-1,  2,-1,-1,-1,  2,-1,-1,-1,  2,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1,-1,-1 },
    {  5,-1,-1,-1,  5,-1,-1,-1,  5,-1,-1,-1,  5,-1,-1,-1 },
    {  9,-1,-1,-1,  9,-1,-1,-1,  9,-1,-1,-1,  9,-1,-1,-1 },
    {  7,-1,-1,-1, 14,-1,-1,-1,  7,-1,-1,-1, 14,-1,-1,-1 },
    {  5,-1,-1,-1, 12,-1,-1,-1,  7,-1,-1,-1, 14,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  7,-1,-1,-1 },
    {  5,-1,-1,-1, 12,-1,-1,-1,  5,-1,-1,-1, 12,-1,-1,-1 },
    {  7,-1,-1,-1, 14,-1,-1,-1,  7,-1,-1,-1, 14,-1,-1,-1 },
    {  4,-1,-1,-1, 11,-1,-1,-1,  4,-1,-1,-1, 11,-1,-1,-1 },
    {  9,-1,-1,-1, 16,-1,-1,-1,  7,-1,-1,-1, 14,-1,-1,-1 },
    {  5,-1,-1,-1, 12,-1,-1,-1,  7,-1,-1,-1, 14,-1,-1,-1 },
    {  0,-1,-1,-1,  7,-1,-1,-1,  0,-1,-1,-1,  0,-1, 7,-1 }
};

/* Harmonia: um acorde por compasso, tocado no contratempo */
static const int8_t mus_harm[MUS_COMPASSOS] = {
     4, 4, 9,11,  4,13, 9,11,  8, 4,13, 9,  4, 9,11, 4,
     9, 8, 6, 4,  9,13,11, 9,  4, 4, 9,11,  8,13, 9, 4
};

/* Bateria: 1=bumbo 2=caixa 3=chimbal 0=nada */
static const int8_t mus_bat[MUS_PASSOS_COMP] = {
    1, 0, 3, 0,  2, 0, 3, 0,  1, 0, 3, 1,  2, 0, 3, 0
};

/* Transposicao por labirinto, em semitons */
static const int mus_transp[N_FASES] = {
     0,   /* CAMPO ABERTO      do — o classico    */
    -3,   /* DESERTO           la — quente        */
    -5,   /* CIDADE NOTURNA    sol — escuro       */
    +5,   /* PLANICIE DE GELO  fa — cristalino    */
    +2,   /* PASSEIO ALPINO    re — aberto        */
    -7,   /* CANYON VERMELHO   fa grave — terroso */
    +7,   /* PRAIA DE CORAL    sol agudo — claro  */
    -1    /* NUCLEO VULCANICO  si — tenso         */
};

/* indice cromatico -> frequencia, por potenciacao inteira
   (evita depender de math.h em freestanding) */
static float mus_freq(float base,int semitons){
    float f=base;
    int n=semitons;
    int subir=1;
    if(n<0){ n=-n; subir=0; }
    for(int k=0;k<n;k++){
        if(subir) f*=1.059463094f;
        else      f*=0.943874313f;
    }
    return f;
}

static void Gerar_Musica(int f){
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;

    const float sr=48000.0f;
    const float passo_frames=(sr*60.0f)/((float)MUS_BPM*4.0f);

    int tr=mus_transp[f-1];
    float f_base=mus_freq(261.63f,tr);

    float am=0, ab=0, ah=0, ar=0;
    float fm=0, fb=0, fh=0;

    int mel_ant=-2, bx_ant=-2;
    float env_m=0, env_b=0, env_h=0;
    float noise_lp=0;

    for(int i=0;i<MUS_FRAMES;i++){
        float pos_f=(float)i/passo_frames;
        int pos=(int)pos_f;
        while(pos>=MUS_TOTAL) pos-=MUS_TOTAL;
        float frac=pos_f-(float)(int)pos_f;
        while(frac>=1.0f) frac-=1.0f;

        int comp=pos/MUS_PASSOS_COMP;
        int sub =pos%MUS_PASSOS_COMP;

        /* ---- MELODIA ---- */
        int nm=mus_mel[comp][sub];
        if(nm!=mel_ant){
            if(nm>=0){
                fm=mus_freq(f_base,nm+12);
                env_m=1.0f;
            } else {
                env_m=0.0f;              /* staccato: corta */
            }
            mel_ant=nm;
        }
        if(env_m>0.0f){
            env_m-=1.0f/(passo_frames*0.72f);
            if(env_m<0.0f) env_m=0.0f;
        }

        /* ---- BAIXO ---- */
        int nb=mus_baixo[comp][sub];
        if(nb!=bx_ant){
            if(nb>=0){
                fb=mus_freq(f_base,nb-12);
                env_b=1.0f;
            } else {
                env_b*=0.55f;
            }
            bx_ant=nb;
        }
        if(env_b>0.0f){
            env_b-=1.0f/(passo_frames*1.60f);
            if(env_b<0.0f) env_b=0.0f;
        }

        /* ---- HARMONIA no contratempo ---- */
        if(sub==2||sub==6||sub==10||sub==14){
            fh=mus_freq(f_base,(int)mus_harm[comp]);
            env_h=0.85f;
        }
        if(env_h>0.0f){
            env_h-=1.0f/(passo_frames*0.45f);
            if(env_h<0.0f) env_h=0.0f;
        }

        /* ---- BATERIA ---- */
        int bat=mus_bat[sub];
        float vbat=0.0f;
        if(bat>0 && frac<0.30f){
            float tb=frac/0.30f;
            float eb=(1.0f-tb)*(1.0f-tb);
            noise_lp=noise_lp*0.72f+(frand()-0.5f)*0.28f;
            if(bat==1){
                float fbk=110.0f-70.0f*tb;
                ar+=(2.0f*M_PI_F*fbk)/sr;
                if(ar>2.0f*M_PI_F) ar-=2.0f*M_PI_F;
                vbat=msin(ar)*0.55f*eb;
            } else if(bat==2){
                vbat=noise_lp*0.70f*eb;
            } else {
                vbat=(frand()-0.5f)*0.26f*eb*eb;
            }
        }

        /* ---- OSCILADORES ---- */
        am+=(2.0f*M_PI_F*fm)/sr; if(am>2.0f*M_PI_F) am-=2.0f*M_PI_F;
        ab+=(2.0f*M_PI_F*fb)/sr; if(ab>2.0f*M_PI_F) ab-=2.0f*M_PI_F;
        ah+=(2.0f*M_PI_F*fh)/sr; if(ah>2.0f*M_PI_F) ah-=2.0f*M_PI_F;

        float s=msin(am);
        float mel=s*0.72f + msin(am*2.0f)*0.16f + msin(am*3.0f)*0.08f;
        float baixo=msin(ab)*0.80f + msin(ab*2.0f)*0.14f;
        float harm=msin(ah)*0.55f + msin(ah*1.498f)*0.30f;

        /* ---- MISTURA ---- */
        float v = mel   * env_m * 0.40f
                + baixo * env_b * 0.34f
                + harm  * env_h * 0.16f
                + vbat  * 0.30f;

        /* envelope nas pontas do loop, para nao estalar */
        float tg=(float)i/(float)MUS_FRAMES;
        if(tg<0.003f)      v*=tg/0.003f;
        else if(tg>0.997f) v*=(1.0f-tg)/0.003f;

        int16_t sv=(int16_t)(v*8200.0f);
        g_musica[i*2]  =sv;
        g_musica[i*2+1]=(int16_t)((int32_t)sv*94/100);
    }

    mus_pos=0;
    mus_pronta=true;
}

/* ============================================================================
   [6c] MISTURA E ENVIO
============================================================================ */

static float Vol_Do_Evento(int id){
    switch(id){
        case S_PLANTA:                  return Cfg.vol_planta   /100.0f;
        case S_EXPLODE:                 return Cfg.vol_explosao /100.0f;
        case S_BLOCO:                   return Cfg.vol_bloco    /100.0f;
        case S_INIM_MORRE: case S_COMBO:return Cfg.vol_inimigo  /100.0f;
        case S_POWER: case S_ESCUDO:
        case S_REMOTO: case S_PASSA:    return Cfg.vol_powerup  /100.0f;
        case S_MORTE: case S_GAMEOVER:  return Cfg.vol_morte    /100.0f;
        case S_PORTA:                   return Cfg.vol_porta    /100.0f;
        case S_FASE: case S_CAMPEAO:
        case S_INICIO:                  return Cfg.vol_fase     /100.0f;
        case S_FOGO_ART:                return Cfg.vol_explosao /100.0f;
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
    for(int i=0;i<EV_SLOTS;i++){
        ev[i].id=-1; ev[i].pos=0; ev[i].prio=0;
    }
    if(hda_em_uso()){
        memset(g_mix,0,sizeof(g_mix));
        hda_enviar_nb(g_mix,(uint32_t)(MIX_FRAMES*4));
    } else {
        sys_audio_stop();
    }
    aud_iniciado=0;
}

static void Mixar_E_Tocar(void){
    float mus_vol=Cfg.vol_musica/100.0f;
    if(pausado)     mus_vol*=0.35f;
    if(game_over)   mus_vol*=0.30f;
    if(fase_limpa)  mus_vol*=0.50f;
    if(celebrando)  mus_vol*=0.30f;
    if(bm_no_menu)  mus_vol*=0.60f;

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
        g_mix[i*2]=sv;
        g_mix[i*2+1]=sv;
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
        aud_t0=agora; aud_ms_feitos=0; aud_iniciado=1;
        return;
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
   [7] HIGH SCORE
============================================================================ */

static void Carregar_Hiscore(void){
    hiscore=0;
    file_info_t fi;
    if(sys_fat_stat(HS_FILE,&fi)!=0) return;
    if(fi.size<1||fi.size>64) return;
    char buf[64];
    int n=sys_fat_read(HS_FILE,buf,fi.size);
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
    sys_fat_write(HS_FILE,buf,(uint32_t)strlen(buf));
}

/* ============================================================================
   [8] AMBIENTE
============================================================================ */

static void Init_Ambiente(void){
    const Tema* T=Tema_Actual();
    g_n_amb=0;
    if(!Cfg.ambiente||T->amb_tipo==AMB_NADA) return;

    int n;
    switch(T->amb_tipo){
        case AMB_FOLHAS:  n=26; break;
        case AMB_AREIA:   n=44; break;
        case AMB_CHUVA:   n=MAX_AMB; break;
        case AMB_NEVE:    n=54; break;
        case AMB_POEIRA:  n=34; break;
        case AMB_GAIVOTA: n=6;  break;
        case AMB_BRASA:   n=40; break;
        default:          n=20; break;
    }
    if(n>MAX_AMB) n=MAX_AMB;
    g_n_amb=n;

    for(int i=0;i<n;i++){
        g_amb[i].x=GX+frand()*GW;
        g_amb[i].y=GY+frand()*GH;
        g_amb[i].fase=rand_int(240);
        g_amb[i].cor=T->amb_cor;

        switch(T->amb_tipo){
            case AMB_FOLHAS:
                g_amb[i].vx=(frand()-0.5f)*0.8f;
                g_amb[i].vy=0.35f+frand()*0.55f;
                g_amb[i].tam=2+rand_int(2);
                g_amb[i].cor=Shade(T->amb_cor,(int)(frand()*50.0f)-25);
                break;
            case AMB_AREIA:
                g_amb[i].vx=-0.9f-frand()*1.6f;
                g_amb[i].vy=0.15f+frand()*0.35f;
                g_amb[i].tam=1+rand_int(2);
                break;
            case AMB_CHUVA:
                g_amb[i].vx=-1.1f-frand()*0.9f;
                g_amb[i].vy=6.0f+frand()*4.0f;
                g_amb[i].tam=5+rand_int(7);
                break;
            case AMB_NEVE:
                g_amb[i].vx=(frand()-0.5f)*0.5f;
                g_amb[i].vy=0.4f+frand()*0.9f;
                g_amb[i].tam=1+rand_int(3);
                break;
            case AMB_POEIRA:
                g_amb[i].vx=-0.4f-frand()*0.9f;
                g_amb[i].vy=(frand()-0.5f)*0.25f;
                g_amb[i].tam=1+rand_int(2);
                break;
            case AMB_GAIVOTA:
                g_amb[i].vx=(frand()<0.5f?-1.0f:1.0f)*(0.35f+frand()*0.5f);
                g_amb[i].vy=0;
                g_amb[i].tam=4+rand_int(4);
                g_amb[i].y=GY+10+frand()*70.0f;
                break;
            case AMB_BRASA:
                g_amb[i].vx=(frand()-0.5f)*0.7f;
                g_amb[i].vy=-0.5f-frand()*1.1f;
                g_amb[i].tam=1+rand_int(2);
                g_amb[i].y=GY+GH*0.5f+frand()*GH*0.5f;
                break;
            default:
                g_amb[i].vx=0; g_amb[i].vy=0.3f; g_amb[i].tam=1;
                break;
        }
    }
}

static void Update_Ambiente(void){
    const Tema* T=Tema_Actual();
    if(!Cfg.ambiente||T->amb_tipo==AMB_NADA) return;

    for(int i=0;i<g_n_amb;i++){
        Ambiental* a=&g_amb[i];
        a->fase++;
        if(a->fase>=240) a->fase=0;

        switch(T->amb_tipo){
            case AMB_FOLHAS:
                a->x+=a->vx+msin((float)a->fase*0.05f)*0.5f;
                a->y+=a->vy;
                if(a->y>GY+GH){ a->y=GY-4.0f; a->x=GX+frand()*GW; }
                break;
            case AMB_AREIA:
            case AMB_POEIRA:
                a->x+=a->vx; a->y+=a->vy;
                if(a->x<GX-6.0f){ a->x=GX+GW+4.0f; a->y=GY+frand()*GH; }
                if(a->y<GY) a->y=GY+GH;
                if(a->y>GY+GH) a->y=GY;
                break;
            case AMB_CHUVA:
                a->x+=a->vx; a->y+=a->vy;
                if(a->y>GY+GH){ a->y=GY-10.0f; a->x=GX+frand()*(GW+80)-20.0f; }
                if(a->x<GX-30.0f) a->x=GX+GW+20.0f;
                break;
            case AMB_NEVE:
                a->x+=a->vx+msin((float)a->fase*0.03f)*0.35f;
                a->y+=a->vy;
                if(a->y>GY+GH){ a->y=GY-3.0f; a->x=GX+frand()*GW; }
                break;
            case AMB_GAIVOTA:
                a->x+=a->vx;
                a->y+=msin((float)a->fase*0.02f)*0.20f;
                if(a->x<GX-30.0f) a->x=GX+GW+20.0f;
                if(a->x>GX+GW+30.0f) a->x=GX-20.0f;
                if(a->y<GY+6.0f) a->y=GY+6.0f;
                if(a->y>GY+90.0f) a->y=GY+90.0f;
                break;
            case AMB_BRASA:
                a->x+=a->vx+msin((float)a->fase*0.06f)*0.3f;
                a->y+=a->vy;
                if(a->y<GY-4.0f){ a->y=GY+GH+4.0f; a->x=GX+frand()*GW; }
                break;
            default:
                a->y+=a->vy;
                if(a->y>GY+GH) a->y=GY;
                break;
        }
    }
}

static void Render_Ambiente(void){
    const Tema* T=Tema_Actual();
    if(!Cfg.ambiente||T->amb_tipo==AMB_NADA) return;

    for(int i=0;i<g_n_amb;i++){
        Ambiental* a=&g_amb[i];
        int px=(int)a->x, py=(int)a->y;

        switch(T->amb_tipo){
            case AMB_FOLHAS:
                ArenaRect(px,py,a->tam,a->tam,a->cor);
                ArenaRect(px+1,py+1,1,1,Shade(a->cor,-40));
                break;
            case AMB_AREIA:
            case AMB_POEIRA:
                ArenaRect(px,py,a->tam,1,a->cor);
                break;
            case AMB_CHUVA:
                for(int k=0;k<a->tam;k++)
                    ArenaRect(px-k/3,py+k,1,1,a->cor);
                break;
            case AMB_NEVE:{
                uint32_t fc=(a->tam==1)?0xC8DCEC:(a->tam==2)?0xE8F4FF:0xFFFFFF;
                ArenaRect(px,py,a->tam,a->tam,fc);
                if(a->tam>=3){
                    ArenaRect(px-1,py+1,1,1,fc);
                    ArenaRect(px+a->tam,py+1,1,1,fc);
                }
                break;}
            case AMB_GAIVOTA:{
                int flap=(int)(msin((float)a->fase*0.10f)*3.0f);
                int den=(a->tam>0)?a->tam:1;
                for(int k=0;k<a->tam;k++){
                    int ly=py-(k*flap)/den;
                    ArenaRect(px-k,ly,2,1,a->cor);
                    ArenaRect(px+k,ly,2,1,a->cor);
                }
                break;}
            case AMB_BRASA:{
                int pulso=(a->fase/6)%3;
                uint32_t bc=(pulso==0)?0xFFE090:(pulso==1)?0xFF9040:0xE05020;
                ArenaRect(px,py,a->tam,a->tam,bc);
                break;}
            default: break;
        }
    }
}

/* ============================================================================
   [9] COMEMORACAO FINAL — estilo Top Gear, so na fase 8
============================================================================ */

static void Explodir_FogoArt(float cx,float cy){
    static const uint32_t cores[8]={
        0xFF4060,0xFFD040,0x40E080,0x40A0FF,
        0xE060FF,0xFF8030,0x60FFE0,0xFFFF80
    };
    uint32_t cor=cores[rand_int(8)];
    int n=18+rand_int(12);

    for(int k=0;k<n;k++){
        for(int i=0;i<MAX_FOGO_ART;i++){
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
    }
    Tocar(S_FOGO_ART,1);
}

static void Iniciar_Celebracao(void){
    celebrando=true;
    celeb_timer=0; prox_fogo=0;
    for(int i=0;i<MAX_FOGO_ART;i++) g_fart[i].vida=0;

    static const uint32_t cc[10]={
        0xFF4060,0xFFD040,0x40E080,0x40A0FF,0xE060FF,
        0xFF8030,0x60FFE0,0xFFFF80,0xFF80C0,0x80FF80
    };
    for(int i=0;i<MAX_CONFETE;i++){
        g_conf[i].x=GX+frand()*GW;
        g_conf[i].y=GY-frand()*GH;
        g_conf[i].vy=1.0f+frand()*2.0f;
        g_conf[i].vx=(frand()-0.5f)*0.8f;
        g_conf[i].fase=rand_int(240);
        g_conf[i].tam=2+rand_int(3);
        g_conf[i].cor=cc[rand_int(10)];
    }

    Explodir_FogoArt(GX+GW*0.5f, GY+GH*0.32f);
    Explodir_FogoArt(GX+GW*0.25f,GY+GH*0.42f);
    Explodir_FogoArt(GX+GW*0.75f,GY+GH*0.42f);
    Tocar(S_CAMPEAO,2);
}

static void Parar_Celebracao(void){
    celebrando=false;
    for(int i=0;i<MAX_FOGO_ART;i++) g_fart[i].vida=0;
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

    for(int i=0;i<MAX_FOGO_ART;i++){
        FogoArt* f=&g_fart[i];
        if(f->vida<=0) continue;
        f->x+=f->dx; f->y+=f->dy;
        f->dy+=0.09f;
        f->dx*=0.975f; f->dy*=0.975f;
        f->vida--;
    }

    for(int i=0;i<MAX_CONFETE;i++){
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

static void Render_Celebracao(void){
    if(!celebrando) return;

    for(int i=0;i<MAX_CONFETE;i++){
        Confete* c=&g_conf[i];
        int giro=(c->fase/10)%4;
        int w=(giro%2==0)?c->tam:c->tam+2;
        int h=(giro%2==0)?c->tam+2:c->tam;
        ArenaRect((int)c->x,(int)c->y,w,h,c->cor);
    }

    for(int i=0;i<MAX_FOGO_ART;i++){
        FogoArt* f=&g_fart[i];
        if(f->vida<=0) continue;
        int px=(int)f->x, py=(int)f->y;
        float frac=(float)f->vida/(float)(f->maxvida>0?f->maxvida:1);
        int sz=(frac>0.6f)?3:((frac>0.3f)?2:1);
        uint32_t cor=f->cor;
        if(frac<0.35f) cor=Shade(cor,-70);
        ArenaRect(px,py,sz,sz,cor);
        if(frac>0.5f)
            ArenaRect(px-(int)(f->dx*1.5f),py-(int)(f->dy*1.5f),
                      1,1,Shade(cor,-50));
    }
}

/* ============================================================================
   [10] MAPA PROCEDURAL
============================================================================ */

static bool Zona_Inicial(int c,int r){
    return (r<=2 && c<=2);
}

static void Gerar_Mapa(int f){
    blocos_rest=0;
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            g_fogo[r][c].ativo=false;
            g_fogo[r][c].timer=0;
            g_perigo[r][c]=0;

            if(r==0||r==ROWS-1||c==0||c==COLS-1||(r%2==0&&c%2==0)){
                g_mapa[r][c]=C_MURO;
                continue;
            }
            if(Zona_Inicial(c,r)){ g_mapa[r][c]=C_VAZIO; continue; }

            int chance=52+f*3;
            if(chance>78) chance=78;
            chance=(int)((float)chance*Cfg_DifDensidade());
            if(chance>88) chance=88;

            if(rand_int(100)<chance){
                g_mapa[r][c]=C_BLOCO;
                blocos_rest++;
            } else g_mapa[r][c]=C_VAZIO;
        }

    porta_revelada=false;
    porta_aberta=false;
    int tent=400;
    do{
        porta_gx=1+rand_int(COLS-2);
        porta_gy=1+rand_int(ROWS-2);
        tent--;
    } while(tent>0 && g_mapa[porta_gy][porta_gx]!=C_BLOCO);
    if(g_mapa[porta_gy][porta_gx]!=C_BLOCO){
        for(int r=1;r<ROWS-1;r++)
            for(int c=1;c<COLS-1;c++)
                if(g_mapa[r][c]==C_BLOCO){ porta_gx=c; porta_gy=r; break; }
    }
    g_perigo_sujo=1;
}

static void Spawn_Power(int gx,int gy,int forcado){
    for(int i=0;i<MAX_POWER;i++){
        if(g_power[i].ativo) continue;
        g_power[i].gx=gx;
        g_power[i].gy=gy;
        if(forcado>=0) g_power[i].tipo=forcado;
        else{
            float r=frand();
            if(r<0.26f)      g_power[i].tipo=PU_BOMBA;
            else if(r<0.52f) g_power[i].tipo=PU_FOGO;
            else if(r<0.68f) g_power[i].tipo=PU_VELOC;
            else if(r<0.80f) g_power[i].tipo=PU_ESCUDO;
            else if(r<0.91f) g_power[i].tipo=PU_REMOTO;
            else             g_power[i].tipo=PU_PASSA;
        }
        g_power[i].ativo=true;
        g_power[i].vida=1200;
        return;
    }
}

static void Garantir_Power(int tipo){
    int tent=300;
    while(tent-->0){
        int c=1+rand_int(COLS-2);
        int r=1+rand_int(ROWS-2);
        if(g_mapa[r][c]!=C_BLOCO) continue;
        if(c==porta_gx && r==porta_gy) continue;
        if(c<4 && r<4) continue;
        bool ja=false;
        for(int i=0;i<MAX_POWER;i++)
            if(g_power[i].ativo && g_power[i].gx==c && g_power[i].gy==r) ja=true;
        if(ja) continue;
        Spawn_Power(c,r,tipo);
        return;
    }
}

static void Init_Inimigos(int f){
    int qtd=3+f/2;
    qtd=(int)((float)qtd*Cfg_DifQtdInim());
    if(qtd<1) qtd=1;
    if(qtd>MAX_INIM) qtd=MAX_INIM;

    inim_vivos=0;
    for(int i=0;i<MAX_INIM;i++) g_inim[i].vivo=false;

    for(int i=0;i<qtd;i++){
        int gx=0,gy=0,tent=300;
        do{
            gx=1+rand_int(COLS-2);
            gy=1+rand_int(ROWS-2);
            tent--;
        } while(tent>0 && (g_mapa[gy][gx]!=C_VAZIO || (gx<5 && gy<5)));
        if(g_mapa[gy][gx]!=C_VAZIO) continue;

        Inimigo* e=&g_inim[i];
        e->x=(float)(gx*TILE);
        e->y=(float)(gy*TILE);
        e->vivo=true;
        e->estado=0;
        e->mem_n=0; e->mem_idx=0;
        e->alvo_c=gx; e->alvo_r=gy;
        e->bfs_idade=99;
        e->anim=rand_int(40);
        e->ultima_cel=-1;
        for(int k=0;k<MEM_CELULAS;k++){ e->mem_c[k]=-1; e->mem_r[k]=-1; }

        int tipo;
        if(f<=2)      tipo=(i%2==0)?IN_LENTO:IN_PATRULHA;
        else if(f<=4) tipo=(i%3==0)?IN_CACADOR:((i%3==1)?IN_PATRULHA:IN_LENTO);
        else          tipo=(i%4==0)?IN_FANTASMA:((i%4==1)?IN_CACADOR:
                          ((i%4==2)?IN_PATRULHA:IN_LENTO));
        e->tipo=tipo;

        float base;
        switch(tipo){
            case IN_LENTO:    base=1.60f; break;
            case IN_PATRULHA: base=2.05f; break;
            case IN_CACADOR:  base=2.25f; break;
            default:          base=1.85f; break;
        }
        e->vel_base=(base+(float)f*0.045f)*Cfg_DifInimVel();
        if(e->vel_base>3.40f) e->vel_base=3.40f;
        e->vel=e->vel_base;

        int d=rand_int(4);
        e->dir_x=(d==0)?1:(d==1)?-1:0;
        e->dir_y=(d==2)?1:(d==3)?-1:0;
        inim_vivos++;
    }
}

static void Limpar_Entidades(void){
    for(int i=0;i<MAX_BOMBAS;i++) g_bombas[i].ativa=false;
    for(int i=0;i<MAX_POWER;i++) g_power[i].ativo=false;
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            g_fogo[r][c].ativo=false; g_fogo[r][c].timer=0;
            g_perigo[r][c]=0;
        }
    g_perigo_sujo=1;
}

static void Posicionar_Jogador(void){
    p_x=(float)(1*TILE);
    p_y=(float)(1*TILE);
    p_dir_x=1; p_dir_y=0;
    p_invenc=INVENC_FRAMES;
    p_anim=0;
    p_andando=false;
    p_dentro_bloco=false;
}

static void Nova_Fase(int f){
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;
    fase=f;
    Limpar_Entidades();
    Gerar_Mapa(f);
    Init_Inimigos(f);
    Posicionar_Jogador();
    Init_Ambiente();
    Gerar_Musica(f);
    aud_iniciado=0;

    Parar_Celebracao();

    Garantir_Power(PU_REMOTO);
    Garantir_Power(PU_PASSA);

    combo=0; combo_janela=0;
    fase_limpa=false;
    esperando=false;

    char m[64];
    s_copy(m,sizeof(m),"FASE ");
    num_cat(m,sizeof(m),f);
    s_cat(m,sizeof(m)," ");
    s_cat(m,sizeof(m),Tema_Actual()->nome);
    Msg(m);
}

static void Novo_Jogo(void){
    vidas=Cfg.vidas_ini;
    score=0; combo=0; combo_max=0;
    p_max_bombas=Cfg.bombas_ini;
    p_range=Cfg.fogo_ini;
    p_vel=Cfg_VelJogador();
    p_escudo=false; p_remoto=false; p_passa=false;
    game_over=false; pausado=false;
    shake=0; flash=0; msg_timer=0;
    k_esq=k_dir=k_cima=k_baixo=false;
    ultimo_eixo=0;
    Nova_Fase(Cfg.fase_ini);
}

/* ============================================================================
   [11] COLISAO
============================================================================ */

static bool Sobrepoe_Celula(float nx,float ny,int c,int r){
    const int M=6;
    int x0=(int)(nx+M)/TILE;
    int x1=(int)(nx+TILE-1-M)/TILE;
    int y0=(int)(ny+M)/TILE;
    int y1=(int)(ny+TILE-1-M)/TILE;
    return (c>=x0 && c<=x1 && r>=y0 && r<=y1);
}

static bool Bloqueia_Jogador(int c,int r,float nx,float ny){
    if(c<0||c>=COLS||r<0||r>=ROWS) return true;
    if(g_mapa[r][c]==C_MURO) return true;
    if(g_mapa[r][c]==C_BLOCO && !p_passa) return true;

    for(int i=0;i<MAX_BOMBAS;i++){
        if(!g_bombas[i].ativa) continue;
        if(g_bombas[i].gx!=c||g_bombas[i].gy!=r) continue;
        if(Sobrepoe_Celula(nx,ny,c,r)) continue;
        return true;
    }
    return false;
}

static bool Bloqueia_Inimigo(int c,int r,int tipo){
    if(c<0||c>=COLS||r<0||r>=ROWS) return true;
    if(g_mapa[r][c]==C_MURO) return true;
    if(g_mapa[r][c]==C_BLOCO && tipo!=IN_FANTASMA) return true;
    for(int i=0;i<MAX_BOMBAS;i++){
        if(!g_bombas[i].ativa) continue;
        if(g_bombas[i].gx==c&&g_bombas[i].gy==r) return true;
    }
    return false;
}

static bool Pode_Estar(float nx,float ny,bool jogador,int tipo){
    const int M=6;
    int x0=(int)(nx+M)/TILE;
    int x1=(int)(nx+TILE-1-M)/TILE;
    int y0=(int)(ny+M)/TILE;
    int y1=(int)(ny+TILE-1-M)/TILE;
    for(int r=y0;r<=y1;r++)
        for(int c=x0;c<=x1;c++){
            if(jogador){ if(Bloqueia_Jogador(c,r,nx,ny)) return false; }
            else       { if(Bloqueia_Inimigo(c,r,tipo)) return false; }
        }
    return true;
}

/* ============================================================================
   [12] MAPA DE PERIGO
============================================================================ */

static void Recalcular_Perigo(void){
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            g_perigo[r][c]=0;

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            if(g_fogo[r][c].ativo) g_perigo[r][c]=100;

    int dx[]={0,0,1,-1};
    int dy[]={1,-1,0,0};

    for(int b=0;b<MAX_BOMBAS;b++){
        if(!g_bombas[b].ativa) continue;
        int gx=g_bombas[b].gx, gy=g_bombas[b].gy;
        int range=g_bombas[b].range;

        int peso;
        if(g_bombas[b].remota) peso=55;
        else {
            int t=g_bombas[b].timer;
            peso=90-(t*60)/PAVIO_FRAMES;
            if(peso<20) peso=20;
            if(peso>90) peso=90;
        }

        if(g_perigo[gy][gx]<peso) g_perigo[gy][gx]=peso;

        for(int d=0;d<4;d++){
            for(int k=1;k<=range;k++){
                int nx=gx+dx[d]*k, ny=gy+dy[d]*k;
                if(nx<0||nx>=COLS||ny<0||ny>=ROWS) break;
                if(g_mapa[ny][nx]==C_MURO) break;
                if(g_perigo[ny][nx]<peso) g_perigo[ny][nx]=peso;
                if(g_mapa[ny][nx]==C_BLOCO) break;
            }
        }
    }
    g_perigo_sujo=0;
}

/* ============================================================================
   [13] BFS
============================================================================ */

static inline int IDX(int c,int r){ return r*COLS+c; }

static bool BFS_Primeiro_Passo(int c0,int r0,int tipo,int modo,
                               int dc,int dr,int* out_c,int* out_r){
    int n=ROWS*COLS;
    for(int i=0;i<n;i++){ bfs_pai[i]=-1; bfs_dist[i]=-1; }

    int ini=IDX(c0,r0);
    int head=0, tail=0;
    bfs_fila[tail++]=ini;
    bfs_dist[ini]=0;

    int achou=-1;
    int dx[]={1,-1,0,0};
    int dy[]={0,0,1,-1};

    while(head<tail && tail<BFS_MAX){
        int cur=bfs_fila[head++];
        int cc=cur%COLS, rr=cur/COLS;

        if(modo==0){
            if(g_perigo[rr][cc]==0 && cur!=ini){ achou=cur; break; }
        } else {
            if(cc==dc && rr==dr){ achou=cur; break; }
        }

        if(modo==0 && bfs_dist[cur]>=10) continue;

        for(int d=0;d<4;d++){
            int nc=cc+dx[d], nr=rr+dy[d];
            if(nc<0||nc>=COLS||nr<0||nr>=ROWS) continue;
            int ni=IDX(nc,nr);
            if(bfs_dist[ni]>=0) continue;
            if(Bloqueia_Inimigo(nc,nr,tipo)) continue;
            if(modo==0 && g_perigo[nr][nc]>g_perigo[rr][cc]) continue;
            bfs_dist[ni]=bfs_dist[cur]+1;
            bfs_pai[ni]=cur;
            if(tail<BFS_MAX) bfs_fila[tail++]=ni;
        }
    }

    if(achou<0) return false;

    int cur=achou;
    while(bfs_pai[cur]!=ini && bfs_pai[cur]>=0) cur=bfs_pai[cur];
    if(bfs_pai[cur]!=ini) return false;

    *out_c=cur%COLS;
    *out_r=cur/COLS;
    return true;
}

/* ============================================================================
   [14] BOMBAS E EXPLOSOES
============================================================================ */

static void Marcar_Fogo(int c,int r,int tipo,int dir){
    if(c<0||c>=COLS||r<0||r>=ROWS) return;
    g_fogo[r][c].ativo=true;
    g_fogo[r][c].timer=FOGO_FRAMES;
    g_fogo[r][c].tipo=tipo;
    g_fogo[r][c].dir=dir;
}

static void Explodir(int idx);

static void Destruir_Bloco(int c,int r){
    const Tema* T=Tema_Actual();
    g_mapa[r][c]=C_VAZIO;
    blocos_rest--;
    score+=20;
    Spawn_Parts(MX+c*TILE+TILE*0.5f,MY+r*TILE+TILE*0.5f,T->bloco_base,6);
    Tocar(S_BLOCO,0);

    if(c==porta_gx && r==porta_gy){
        porta_revelada=true;
        Tocar(S_PORTA,1);
        Msg("PORTA REVELADA!");
    } else if(frand() < 0.26f*Cfg_DifDrop()){
        Spawn_Power(c,r,-1);
    }
}

static void Explodir(int idx){
    if(!g_bombas[idx].ativa) return;
    int gx=g_bombas[idx].gx;
    int gy=g_bombas[idx].gy;
    int range=g_bombas[idx].range;
    g_bombas[idx].ativa=false;

    Tocar(S_EXPLODE,1);
    shake=6;

    Marcar_Fogo(gx,gy,0,0);
    Spawn_Parts(MX+gx*TILE+TILE*0.5f,MY+gy*TILE+TILE*0.5f,0xFFC040,10);

    int dx[]={0,0,1,-1};
    int dy[]={1,-1,0,0};

    for(int d=0;d<4;d++){
        for(int r=1;r<=range;r++){
            int nx=gx+dx[d]*r;
            int ny=gy+dy[d]*r;
            if(nx<0||nx>=COLS||ny<0||ny>=ROWS) break;
            if(g_mapa[ny][nx]==C_MURO) break;

            if(g_mapa[ny][nx]==C_BLOCO){
                Marcar_Fogo(nx,ny,2,d);
                Destruir_Bloco(nx,ny);
                break;
            }

            Marcar_Fogo(nx,ny,(r==range)?2:1,d);

            for(int b=0;b<MAX_BOMBAS;b++){
                if(!g_bombas[b].ativa) continue;
                if(g_bombas[b].gx==nx&&g_bombas[b].gy==ny)
                    g_bombas[b].timer=1;
            }
            for(int p=0;p<MAX_POWER;p++)
                if(g_power[p].ativo && g_power[p].gx==nx && g_power[p].gy==ny)
                    g_power[p].ativo=false;
        }
    }
    g_perigo_sujo=1;
}

static void Plantar_Bomba(void){
    if(game_over||fase_limpa||esperando||pausado) return;
    if(bm_no_menu) return;

    int gx=(int)((p_x+TILE*0.5f)/TILE);
    int gy=(int)((p_y+TILE*0.5f)/TILE);

    for(int i=0;i<MAX_BOMBAS;i++)
        if(g_bombas[i].ativa && g_bombas[i].gx==gx && g_bombas[i].gy==gy)
            return;

    int ativas=0;
    for(int i=0;i<MAX_BOMBAS;i++) if(g_bombas[i].ativa) ativas++;
    if(ativas>=p_max_bombas) return;

    for(int i=0;i<MAX_BOMBAS;i++){
        if(g_bombas[i].ativa) continue;
        g_bombas[i].x=(float)(gx*TILE);
        g_bombas[i].y=(float)(gy*TILE);
        g_bombas[i].gx=gx;
        g_bombas[i].gy=gy;
        g_bombas[i].remota=p_remoto;
        {
            int rg=p_range+(p_remoto?1:0);
            if(rg>9) rg=9;
            g_bombas[i].range=rg;
        }
        g_bombas[i].timer = p_remoto ? 100000 : PAVIO_FRAMES;
        g_bombas[i].ativa=true;
        Tocar(S_PLANTA,0);
        g_perigo_sujo=1;
        return;
    }
}

static void Detonar_Remoto(void){
    if(!p_remoto) return;
    if(bm_no_menu) return;
    bool alguma=false;
    for(int i=0;i<MAX_BOMBAS;i++)
        if(g_bombas[i].ativa && g_bombas[i].remota){
            g_bombas[i].timer=1;
            alguma=true;
        }
    if(alguma){ Tocar(S_REMOTO,1); g_perigo_sujo=1; }
}

/* ============================================================================
   [15] DANO E MORTE
============================================================================ */

static void Perder_Vida(void){
    if(p_invenc>0) return;

    if(p_escudo){
        p_escudo=false;
        p_invenc=70;
        Tocar(S_ESCUDO,1);
        Msg("ESCUDO ABSORVEU!");
        Spawn_Parts(MX+p_x+TILE*0.5f,MY+p_y+TILE*0.5f,0x40A0E0,12);
        return;
    }

    vidas--;
    shake=14; flash=8;
    Spawn_Parts(MX+p_x+TILE*0.5f,MY+p_y+TILE*0.5f,0x40C0E0,22);

    if(vidas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
    } else {
        Tocar(S_MORTE,2);
        Posicionar_Jogador();
        Msg("VIDA PERDIDA");
    }
}

static void Matar_Inimigo(int i){
    if(!g_inim[i].vivo) return;
    g_inim[i].vivo=false;
    inim_vivos--;

    if(combo_janela>0) combo++;
    else combo=1;
    combo_janela=COMBO_JANELA;
    if(combo>combo_max) combo_max=combo;

    int mult=combo>1?combo:1;
    if(mult>5) mult=5;
    score+=pts_inim[g_inim[i].tipo]*mult;

    Spawn_Parts(MX+g_inim[i].x+TILE*0.5f,MY+g_inim[i].y+TILE*0.5f,
                cor_inim[g_inim[i].tipo],14);
    Tocar(S_INIM_MORRE,1);
    if(combo>1) Tocar(S_COMBO,1);

    if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    if(inim_vivos<=0) Msg("TODOS OS INIMIGOS MORTOS!");
}

/* ============================================================================
   [16] MOVIMENTO DO JOGADOR
============================================================================ */

static void Mover_Jogador(void){
    int dx=0,dy=0;
    if(k_esq)  dx-=1;
    if(k_dir)  dx+=1;
    if(k_cima) dy-=1;
    if(k_baixo)dy+=1;

    if(dx==0&&dy==0){ p_andando=false; return; }

    if(dx!=0&&dy!=0){
        if(ultimo_eixo==0) dy=0;
        else               dx=0;
    }
    if(dx!=0) ultimo_eixo=0;
    if(dy!=0) ultimo_eixo=1;

    p_dir_x=dx; p_dir_y=dy;
    p_anim++;
    p_andando=true;

    float passo=p_vel;
    if(p_passa && p_dentro_bloco) passo*=0.62f;

    float nx=p_x+dx*passo;
    float ny=p_y+dy*passo;

    if(Pode_Estar(nx,ny,true,0)){
        p_x=nx; p_y=ny;
    } else {
        const float ASSIST=Cfg_Assist();
        if(dx!=0){
            float cy=(float)(((int)(p_y+TILE*0.5f)/TILE)*TILE);
            float dif=cy-p_y;
            if(fabsf_(dif)>1.0f){
                float ay=p_y+((dif>0)?ASSIST:-ASSIST);
                if(fabsf_(ay-cy)<ASSIST) ay=cy;
                if(Pode_Estar(p_x,ay,true,0)) p_y=ay;
            }
        } else {
            float cx=(float)(((int)(p_x+TILE*0.5f)/TILE)*TILE);
            float dif=cx-p_x;
            if(fabsf_(dif)>1.0f){
                float ax=p_x+((dif>0)?ASSIST:-ASSIST);
                if(fabsf_(ax-cx)<ASSIST) ax=cx;
                if(Pode_Estar(ax,p_y,true,0)) p_x=ax;
            }
        }
    }

    if(p_x<TILE) p_x=TILE;
    if(p_y<TILE) p_y=TILE;
    if(p_x>(COLS-2)*TILE) p_x=(float)((COLS-2)*TILE);
    if(p_y>(ROWS-2)*TILE) p_y=(float)((ROWS-2)*TILE);

    {
        int cc=(int)((p_x+TILE*0.5f)/TILE);
        int rr=(int)((p_y+TILE*0.5f)/TILE);
        p_dentro_bloco=(cc>=0&&cc<COLS&&rr>=0&&rr<ROWS &&
                        g_mapa[rr][cc]==C_BLOCO);
    }
}

/* ============================================================================
   [17] IA DOS INIMIGOS
============================================================================ */

static void Lembrar_Celula(Inimigo* e,int c,int r){
    e->mem_c[e->mem_idx]=c;
    e->mem_r[e->mem_idx]=r;
    e->mem_idx=(e->mem_idx+1)%MEM_CELULAS;
    if(e->mem_n<MEM_CELULAS) e->mem_n++;
}

static bool Na_Memoria(Inimigo* e,int c,int r){
    for(int k=0;k<e->mem_n;k++)
        if(e->mem_c[k]==c && e->mem_r[k]==r) return true;
    return false;
}

static bool Ocupada_Por_Outro(int i,int c,int r){
    for(int k=0;k<MAX_INIM;k++){
        if(k==i||!g_inim[k].vivo) continue;
        int oc=(int)((g_inim[k].x+TILE*0.5f)/TILE);
        int or_=(int)((g_inim[k].y+TILE*0.5f)/TILE);
        if(oc==c&&or_==r) return true;
    }
    return false;
}

static void Escolher_Direccao(Inimigo* e,int i,int ec,int er,
                              int pref_dx,int pref_dy,int pc,int pr){
    int dx[]={1,-1,0,0};
    int dy[]={0,0,1,-1};
    int melhor=-99999, mdx=0, mdy=0;

    for(int d=0;d<4;d++){
        int nc=ec+dx[d], nr=er+dy[d];
        if(Bloqueia_Inimigo(nc,nr,e->tipo)) continue;

        int pts=0;
        pts-=g_perigo[nr][nc]*3;

        if(dx[d]==-e->dir_x && dy[d]==-e->dir_y &&
           (e->dir_x||e->dir_y)) pts-=25;

        if(Na_Memoria(e,nc,nr)) pts-=30;
        if(Ocupada_Por_Outro(i,nc,nr)) pts-=20;
        if(dx[d]==pref_dx && dy[d]==pref_dy) pts+=40;

        if(e->tipo==IN_CACADOR || e->tipo==IN_FANTASMA){
            int antes=iabs(pc-ec)+iabs(pr-er);
            int depois=iabs(pc-nc)+iabs(pr-nr);
            pts+=(antes-depois)*12;
        }

        pts+=rand_int(12);

        if(pts>melhor){ melhor=pts; mdx=dx[d]; mdy=dy[d]; }
    }
    e->dir_x=mdx; e->dir_y=mdy;
}

static void Decidir_No_Centro(Inimigo* e,int i,int ec,int er,int pc,int pr){
    Lembrar_Celula(e,ec,er);

    if(g_perigo[er][ec]>0){
        int sc,sr;
        if(e->bfs_idade>=4 &&
           BFS_Primeiro_Passo(ec,er,e->tipo,0,0,0,&sc,&sr)){
            e->dir_x=sc-ec; e->dir_y=sr-er;
            e->estado=1;
            e->bfs_idade=0;
            return;
        }
        e->estado=1;
        Escolher_Direccao(e,i,ec,er,0,0,pc,pr);
        return;
    }

    e->estado=0;

    if(e->tipo==IN_LENTO){
        int pdx=e->dir_x, pdy=e->dir_y;
        if(rand_int(100)<20 || Bloqueia_Inimigo(ec+pdx,er+pdy,e->tipo)){
            int d=rand_int(4);
            pdx=(d==0)?1:(d==1)?-1:0;
            pdy=(d==2)?1:(d==3)?-1:0;
        }
        Escolher_Direccao(e,i,ec,er,pdx,pdy,pc,pr);
    }
    else if(e->tipo==IN_PATRULHA){
        int pdx=e->dir_x, pdy=e->dir_y;
        bool frente_livre=!Bloqueia_Inimigo(ec+pdx,er+pdy,e->tipo);
        int laterais=0;
        if(pdx!=0){
            if(!Bloqueia_Inimigo(ec,er-1,e->tipo)) laterais++;
            if(!Bloqueia_Inimigo(ec,er+1,e->tipo)) laterais++;
        } else {
            if(!Bloqueia_Inimigo(ec-1,er,e->tipo)) laterais++;
            if(!Bloqueia_Inimigo(ec+1,er,e->tipo)) laterais++;
        }
        if(!frente_livre || (laterais>0 && rand_int(100)<25)){
            int d=rand_int(4);
            pdx=(d==0)?1:(d==1)?-1:0;
            pdy=(d==2)?1:(d==3)?-1:0;
        }
        Escolher_Direccao(e,i,ec,er,pdx,pdy,pc,pr);
    }
    else if(e->tipo==IN_CACADOR){
        int sc,sr;
        e->estado=2;
        if(e->bfs_idade>=6 &&
           BFS_Primeiro_Passo(ec,er,e->tipo,1,pc,pr,&sc,&sr)){
            e->alvo_c=sc; e->alvo_r=sr;
            e->bfs_idade=0;
        }
        int pdx=e->alvo_c-ec, pdy=e->alvo_r-er;
        if(pdx>1)pdx=1; if(pdx<-1)pdx=-1;
        if(pdy>1)pdy=1; if(pdy<-1)pdy=-1;
        Escolher_Direccao(e,i,ec,er,pdx,pdy,pc,pr);
    }
    else {
        int ddx=pc-ec, ddy=pr-er;
        int pdx=0,pdy=0;
        if(iabs(ddx)>iabs(ddy)) pdx=(ddx>0)?1:-1;
        else                    pdy=(ddy>0)?1:-1;
        Escolher_Direccao(e,i,ec,er,pdx,pdy,pc,pr);
    }
}

static void Mover_Inimigos(void){
    int pc=(int)((p_x+TILE*0.5f)/TILE);
    int pr=(int)((p_y+TILE*0.5f)/TILE);

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].vivo) continue;
        Inimigo* e=&g_inim[i];

        e->anim++;
        e->bfs_idade++;

        int ec=(int)((e->x+TILE*0.5f)/TILE);
        int er=(int)((e->y+TILE*0.5f)/TILE);

        e->vel=e->vel_base;
        if(e->estado==1) e->vel=e->vel_base*1.30f;
        if(e->tipo==IN_FANTASMA && g_mapa[er][ec]==C_BLOCO)
            e->vel=e->vel_base*0.60f;
        if(e->tipo==IN_CACADOR){
            int dist=iabs(pc-ec)+iabs(pr-er);
            if(dist<=4) e->vel=e->vel_base*1.15f;
        }

        float cx=Cel_X_Centro(ec), cy=Cel_Y_Centro(er);
        float tol=e->vel*0.60f;
        bool no_centro=(fabsf_(e->x-cx)<=tol)&&(fabsf_(e->y-cy)<=tol);

        int cel_actual=er*COLS+ec;

        if(no_centro && cel_actual!=e->ultima_cel){
            e->x=cx; e->y=cy;
            e->ultima_cel=cel_actual;
            Decidir_No_Centro(e,i,ec,er,pc,pr);
        }

        if(e->dir_x==0 && e->dir_y==0){
            e->x=cx; e->y=cy;
            Decidir_No_Centro(e,i,ec,er,pc,pr);
            if(e->dir_x==0 && e->dir_y==0){
                int dx[]={1,-1,0,0}, dy[]={0,0,1,-1};
                for(int d=0;d<4;d++)
                    if(!Bloqueia_Inimigo(ec+dx[d],er+dy[d],e->tipo)){
                        e->dir_x=dx[d]; e->dir_y=dy[d]; break;
                    }
            }
        }

        float nx=e->x+e->dir_x*e->vel;
        float ny=e->y+e->dir_y*e->vel;

        if(Pode_Estar(nx,ny,false,e->tipo)){
            e->x=nx; e->y=ny;
        } else {
            e->x=cx; e->y=cy;
            e->ultima_cel=-1;
            e->dir_x=0; e->dir_y=0;
        }
    }
}

/* ============================================================================
   [18] UPDATE
============================================================================ */

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.18f; p->dx*=0.98f;
        p->vida--;
    }
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    if(combo_janela>0){ combo_janela--; if(!combo_janela) combo=0; }
    Update_Parts();
    Update_Ambiente();
    Update_Celebracao();

    if(game_over||esperando||pausado||fase_limpa) return;

    if(p_invenc>0) p_invenc--;

    Mover_Jogador();

    for(int i=0;i<MAX_BOMBAS;i++){
        if(!g_bombas[i].ativa) continue;
        int antes=g_bombas[i].timer;
        g_bombas[i].timer--;
        if((antes/10)!=(g_bombas[i].timer/10)) g_perigo_sujo=1;
        if(g_bombas[i].timer<=0) Explodir(i);
    }

    int pc=(int)((p_x+TILE*0.5f)/TILE);
    int pr=(int)((p_y+TILE*0.5f)/TILE);

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            if(!g_fogo[r][c].ativo) continue;
            g_fogo[r][c].timer--;
            if(g_fogo[r][c].timer<=0){
                g_fogo[r][c].ativo=false;
                g_perigo_sujo=1;
                continue;
            }
            if(c==pc&&r==pr) Perder_Vida();
            for(int i=0;i<MAX_INIM;i++){
                if(!g_inim[i].vivo) continue;
                int ec=(int)((g_inim[i].x+TILE*0.5f)/TILE);
                int er=(int)((g_inim[i].y+TILE*0.5f)/TILE);
                if(ec==c&&er==r) Matar_Inimigo(i);
            }
        }

    if(g_perigo_sujo) Recalcular_Perigo();

    Mover_Inimigos();

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].vivo) continue;
        float ddx=g_inim[i].x-p_x;
        float ddy=g_inim[i].y-p_y;
        if(fabsf_(ddx)<TILE*0.58f && fabsf_(ddy)<TILE*0.58f){
            Perder_Vida();
            break;
        }
    }

    for(int i=0;i<MAX_POWER;i++){
        if(!g_power[i].ativo) continue;
        g_power[i].vida--;
        if(g_power[i].vida<=0){ g_power[i].ativo=false; continue; }

        if(g_power[i].gx==pc && g_power[i].gy==pr){
            int t=g_power[i].tipo;
            g_power[i].ativo=false;
            score+=50;
            switch(t){
                case PU_BOMBA:
                    p_max_bombas++;
                    if(p_max_bombas>MAX_BOMBAS) p_max_bombas=MAX_BOMBAS;
                    Tocar(S_POWER,1);
                    break;
                case PU_FOGO:
                    p_range++;
                    if(p_range>8) p_range=8;
                    Tocar(S_POWER,1);
                    break;
                case PU_VELOC:
                    p_vel+=0.55f;
                    if(p_vel>VEL_JOGADOR_MAX) p_vel=VEL_JOGADOR_MAX;
                    Tocar(S_POWER,1);
                    break;
                case PU_ESCUDO:
                    p_escudo=true;
                    Tocar(S_POWER,1);
                    break;
                case PU_REMOTO:
                    p_remoto=true;
                    Tocar(S_REMOTO,2);
                    break;
                case PU_PASSA:
                    p_passa=true;
                    Tocar(S_PASSA,2);
                    break;
            }
            Msg(pu_nome[t]);
            Spawn_Parts(MX+pc*TILE+TILE*0.5f,MY+pr*TILE+TILE*0.5f,pu_cor[t],10);
        }
    }

    /* PORTA — condicao unica, verificada TODOS os frames.
       Independente da ordem: matar tudo primeiro ou revelar depois. */
    {
        bool devia_abrir = porta_revelada && (inim_vivos<=0);
        if(devia_abrir && !porta_aberta){
            porta_aberta=true;
            Tocar(S_PORTA,2);
            Msg("PORTA ABERTA! ENTRE NELA");
            Spawn_Parts(MX+porta_gx*TILE+TILE*0.5f,
                        MY+porta_gy*TILE+TILE*0.5f,0xFFD700,18);
        }
    }

    if(porta_aberta && pc==porta_gx && pr==porta_gy){
        fase_limpa=true;
        int bonus=600+vidas*200+blocos_rest*5;
        score+=bonus;
        Tocar(S_FASE,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }

        if(fase>=N_FASES && Cfg.final_rico){
            Iniciar_Celebracao();
            Msg("CAMPEAO DO BOMBERMAN!");
        } else {
            Msg("FASE CONCLUIDA!");
        }
    }
}

/* ============================================================================
   [19] RENDER — PAREDES E BLOCOS POR TEMA
============================================================================ */

static void Sombra(int cx,int by,int larg){
    const Tema* T=Tema_Actual();
    uint32_t s1=Shade(T->chao_a,-30), s2=Shade(T->chao_a,-18);
    graphics_fill_rect(cx-larg/2,by,larg,2,s2);
    graphics_fill_rect(cx-larg/2+3,by+2,larg-6,2,s1);
}

static void Draw_Muro(int px,int py,const Tema* T){
    uint32_t base=T->muro_base, luz=T->muro_luz,
             som=T->muro_sombra, det=T->muro_detalhe;

    switch(T->muro_estilo){

    case 0:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,3,luz);
        graphics_fill_rect(px,py,3,TILE,Shade(base,16));
        graphics_fill_rect(px,py+TILE-3,TILE,3,som);
        graphics_fill_rect(px+TILE-3,py,3,TILE,Shade(base,-16));
        graphics_fill_rect(px+6,py+6,3,3,Shade(luz,16));
        graphics_fill_rect(px+TILE-9,py+TILE-9,3,3,Shade(som,16));
        graphics_fill_rect(px+3,py+TILE-6,10,3,det);
        graphics_fill_rect(px+TILE-14,py+3,11,3,Shade(det,-16));
        graphics_fill_rect(px+4,py+TILE-5,3,2,Shade(det,26));
        break;

    case 1:
        graphics_fill_rect(px,py,TILE,TILE,base);
        for(int k=0;k<5;k++){
            int yy=py+3+k*8;
            uint32_t sc=(k%2)?Shade(base,12):Shade(base,-12);
            graphics_fill_rect(px+2,yy,TILE-4,4,sc);
        }
        graphics_fill_rect(px,py,TILE,2,luz);
        graphics_fill_rect(px,py+TILE-3,TILE,3,som);
        graphics_fill_rect(px+TILE-3,py,3,TILE,Shade(base,-24));
        graphics_fill_rect(px+8,py+12,4,2,det);
        graphics_fill_rect(px+24,py+26,5,2,det);
        break;

    case 2:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,2,luz);
        graphics_fill_rect(px,py+TILE-2,TILE,2,som);
        graphics_fill_rect(px,py+13,TILE,1,som);
        graphics_fill_rect(px,py+26,TILE,1,som);
        graphics_fill_rect(px+20,py+2,1,11,som);
        graphics_fill_rect(px+10,py+14,1,12,som);
        graphics_fill_rect(px+30,py+14,1,12,som);
        graphics_fill_rect(px+20,py+27,1,11,som);
        graphics_fill_rect(px+3,py+3,8,1,det);
        graphics_fill_rect(px+23,py+16,7,1,det);
        break;

    case 3:
        graphics_fill_rect(px,py,TILE,TILE,base);
        for(int k=0;k<TILE;k+=2){
            int w=TILE-k;
            graphics_fill_rect(px+k,py+k,w>0?2:1,2,Mistura(luz,base,(k*100)/TILE));
        }
        graphics_fill_rect(px,py,TILE,3,luz);
        graphics_fill_rect(px,py,3,TILE,Mistura(luz,base,30));
        graphics_fill_rect(px,py+TILE-3,TILE,3,som);
        graphics_fill_rect(px+TILE-3,py,3,TILE,Shade(base,-20));
        graphics_fill_rect(px+8,py+6,2,12,det);
        graphics_fill_rect(px+10,py+16,10,2,det);
        graphics_fill_rect(px+26,py+22,2,10,det);
        graphics_fill_rect(px+5,py+4,6,2,0xFFFFFF);
        break;

    case 4:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,3,luz);
        graphics_fill_rect(px,py,3,TILE,Shade(base,14));
        graphics_fill_rect(px,py+TILE-3,TILE,3,som);
        graphics_fill_rect(px+TILE-3,py,3,TILE,Shade(base,-18));
        graphics_fill_rect(px+5,py+8,14,2,det);
        graphics_fill_rect(px+17,py+10,3,8,det);
        graphics_fill_rect(px+19,py+18,12,2,det);
        graphics_fill_rect(px+8,py+26,10,2,Shade(det,-24));
        graphics_fill_rect(px+10,py+14,2,2,Shade(luz,10));
        graphics_fill_rect(px+28,py+8,2,2,Shade(som,20));
        graphics_fill_rect(px+22,py+30,2,2,Shade(luz,10));
        break;

    case 5:
        graphics_fill_rect(px,py,TILE,TILE,base);
        for(int k=0;k<6;k++){
            int yy=py+2+k*6;
            uint32_t sc=(k%2)?Shade(base,16):Shade(base,-14);
            graphics_fill_rect(px+1,yy,TILE-2,3,sc);
        }
        graphics_fill_rect(px,py,TILE,2,luz);
        graphics_fill_rect(px,py+TILE-3,TILE,3,som);
        graphics_fill_rect(px+TILE-2,py,2,TILE,Shade(base,-30));
        graphics_fill_rect(px+14,py+2,2,TILE-4,Shade(som,10));
        graphics_fill_rect(px+28,py+8,2,20,Shade(som,10));
        graphics_fill_rect(px+16,py+10,4,2,det);
        break;

    case 6:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,3,luz);
        graphics_fill_rect(px,py+TILE-3,TILE,3,som);
        graphics_fill_rect(px,py,3,TILE,Shade(base,12));
        graphics_fill_rect(px+TILE-3,py,3,TILE,Shade(base,-14));
        graphics_fill_rect(px+6,py+7,7,6,det);
        graphics_fill_rect(px+7,py+6,5,8,det);
        graphics_fill_rect(px+22,py+20,8,7,Shade(det,-20));
        graphics_fill_rect(px+23,py+19,6,9,Shade(det,-20));
        graphics_fill_rect(px+24,py+7,7,5,0xF8F0E8);
        graphics_fill_rect(px+25,py+6,5,7,0xF8F0E8);
        graphics_fill_rect(px+26,py+8,3,2,Shade(det,-40));
        graphics_fill_rect(px+8,py+28,3,6,0x4C9060);
        graphics_fill_rect(px+12,py+30,3,4,0x3C7850);
        break;

    default:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,2,luz);
        graphics_fill_rect(px,py,2,TILE,Shade(base,20));
        graphics_fill_rect(px,py+TILE-2,TILE,2,som);
        graphics_fill_rect(px+TILE-2,py,2,TILE,Shade(base,-16));
        {
            int pulso=(tick/14)%3;
            uint32_t vc=(pulso==0)?det:(pulso==1)?Shade(det,30):Shade(det,-30);
            graphics_fill_rect(px+6,py+6,2,14,vc);
            graphics_fill_rect(px+8,py+18,12,2,vc);
            graphics_fill_rect(px+18,py+20,2,12,vc);
            graphics_fill_rect(px+26,py+8,2,10,Shade(vc,-40));
            graphics_fill_rect(px+22,py+6,6,2,Shade(vc,-40));
        }
        graphics_fill_rect(px+4,py+4,7,2,Shade(luz,40));
        graphics_fill_rect(px+4,py+6,2,5,Shade(luz,20));
        break;
    }
}

static void Draw_Bloco(int px,int py,const Tema* T){
    uint32_t base=T->bloco_base, luz=T->bloco_luz,
             som=T->bloco_sombra, jun=T->bloco_junta;

    switch(T->bloco_estilo){

    case 0:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        graphics_fill_rect(px+1,py+1,TILE-2,3,luz);
        graphics_fill_rect(px+1,py+TILE-4,TILE-2,3,som);
        graphics_fill_rect(px+1,py+13,TILE-2,2,jun);
        graphics_fill_rect(px+1,py+26,TILE-2,2,jun);
        graphics_fill_rect(px+19,py+2,2,11,jun);
        graphics_fill_rect(px+10,py+15,2,11,jun);
        graphics_fill_rect(px+28,py+15,2,11,jun);
        graphics_fill_rect(px+19,py+28,2,10,jun);
        break;

    case 1:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        graphics_fill_rect(px+1,py+1,TILE-2,3,luz);
        graphics_fill_rect(px+1,py+TILE-4,TILE-2,3,som);
        graphics_fill_rect(px+4,py+6,10,7,Shade(base,10));
        graphics_fill_rect(px+22,py+8,12,6,Shade(base,-10));
        graphics_fill_rect(px+8,py+22,14,8,Shade(base,8));
        graphics_fill_rect(px+16,py+4,2,12,jun);
        graphics_fill_rect(px+18,py+14,8,2,jun);
        graphics_fill_rect(px+24,py+16,2,10,jun);
        graphics_fill_rect(px+10,py+30,2,7,jun);
        break;

    case 2:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        graphics_fill_rect(px+1,py+1,TILE-2,2,luz);
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,som);
        for(int k=0;k<4;k++){
            int xx=px+3+k*9;
            graphics_fill_rect(xx,py+3,7,TILE-6,Shade(base,(k%2)?8:-8));
            graphics_fill_rect(xx+7,py+3,1,TILE-6,jun);
        }
        graphics_fill_rect(px+2,py+8,TILE-4,3,som);
        graphics_fill_rect(px+2,py+28,TILE-4,3,som);
        graphics_fill_rect(px+5,py+9,2,2,0xC0C0C8);
        graphics_fill_rect(px+32,py+9,2,2,0xC0C0C8);
        graphics_fill_rect(px+5,py+29,2,2,0xC0C0C8);
        graphics_fill_rect(px+32,py+29,2,2,0xC0C0C8);
        break;

    case 3:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        graphics_fill_rect(px+1,py+1,TILE-2,4,luz);
        graphics_fill_rect(px+1,py+TILE-4,TILE-2,3,som);
        graphics_fill_rect(px+4,py+5,12,5,luz);
        graphics_fill_rect(px+20,py+7,14,4,luz);
        graphics_fill_rect(px+8,py+18,16,5,Shade(base,10));
        graphics_fill_rect(px+4,py+10,12,2,jun);
        graphics_fill_rect(px+20,py+11,14,2,jun);
        graphics_fill_rect(px+8,py+23,16,2,jun);
        graphics_fill_rect(px+12,py+28,2,2,0xFFFFFF);
        graphics_fill_rect(px+26,py+30,2,2,0xFFFFFF);
        break;

    case 4:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        graphics_fill_rect(px+1,py+1,TILE-2,3,luz);
        graphics_fill_rect(px+1,py+TILE-4,TILE-2,3,som);
        graphics_fill_rect(px+3,py+5,15,11,Shade(base,12));
        graphics_fill_rect(px+20,py+4,16,9,Shade(base,-12));
        graphics_fill_rect(px+5,py+19,13,14,Shade(base,-6));
        graphics_fill_rect(px+21,py+16,15,17,Shade(base,8));
        graphics_fill_rect(px+18,py+3,2,TILE-6,jun);
        graphics_fill_rect(px+3,py+17,TILE-6,2,jun);
        graphics_fill_rect(px+19,py+18,2,15,jun);
        break;

    case 5:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        graphics_fill_rect(px+1,py+1,TILE-2,3,luz);
        graphics_fill_rect(px+1,py+TILE-4,TILE-2,3,som);
        for(int k=0;k<4;k++){
            int yy=py+5+k*8;
            graphics_fill_rect(px+3,yy,TILE-6,4,Shade(base,(k%2)?10:-10));
            graphics_fill_rect(px+3,yy+4,TILE-6,1,jun);
        }
        graphics_fill_rect(px+8,py+6,4,2,luz);
        graphics_fill_rect(px+26,py+22,5,2,luz);
        break;

    case 6:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        graphics_fill_rect(px+1,py+1,TILE-2,2,luz);
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,som);
        for(int k=0;k<4;k++){
            int yy=py+3+k*9;
            graphics_fill_rect(px+3,yy,TILE-6,7,Shade(base,(k%2)?8:-8));
            graphics_fill_rect(px+3,yy+7,TILE-6,1,jun);
        }
        graphics_fill_rect(px+2,py+2,6,3,0x8C8C94);
        graphics_fill_rect(px+2,py+2,3,6,0x8C8C94);
        graphics_fill_rect(px+TILE-8,py+2,6,3,0x8C8C94);
        graphics_fill_rect(px+TILE-5,py+2,3,6,0x8C8C94);
        graphics_fill_rect(px+2,py+TILE-5,6,3,0x707078);
        graphics_fill_rect(px+TILE-8,py+TILE-5,6,3,0x707078);
        graphics_fill_rect(px+18,py+3,3,TILE-6,0xC0A870);
        break;

    default:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,base);
        graphics_fill_rect(px+1,py+1,TILE-2,3,luz);
        graphics_fill_rect(px+1,py+TILE-4,TILE-2,3,som);
        graphics_fill_rect(px+5,py+5,12,12,Shade(base,20));
        graphics_fill_rect(px+22,py+7,13,11,Shade(base,-16));
        graphics_fill_rect(px+7,py+21,14,13,Shade(base,-8));
        graphics_fill_rect(px+23,py+20,12,14,Shade(base,14));
        {
            int pulso=(tick/10)%3;
            uint32_t nc=(pulso==0)?jun:(pulso==1)?Shade(jun,40):Shade(jun,-30);
            graphics_fill_rect(px+16,py+14,8,10,nc);
            graphics_fill_rect(px+14,py+17,12,4,nc);
            graphics_fill_rect(px+18,py+17,4,4,0xFFFFFF);
        }
        graphics_fill_rect(px+5,py+5,12,1,Shade(luz,40));
        graphics_fill_rect(px+5,py+5,1,12,Shade(luz,20));
        break;
    }
}

/* ============================================================================
   [20] SPRITES DOS PERSONAGENS
============================================================================ */

static void Draw_Jogador(int px,int py,bool piscando){
    if(piscando && (tick/4)%2==0) return;

    bool fantasma = p_passa && p_dentro_bloco;

    uint32_t corpo   = p_escudo ? 0x50B0F0 : 0xF0F0F8;
    uint32_t capac   = Cfg_CorCapacete();
    uint32_t macacao = Cfg_CorMacacao();

    if(p_passa && !fantasma){
        corpo = Mistura(corpo,0x50D080,22);
        capac = Mistura(capac,0x50D080,18);
    }
    if(fantasma){
        const Tema* T=Tema_Actual();
        corpo   = Mistura(corpo,T->bloco_base,45);
        capac   = Mistura(capac,T->bloco_base,45);
        macacao = Mistura(macacao,T->bloco_base,45);
    }

    Sombra(px+20,py+37,24);

    int passo=p_andando?(p_anim/5)%4:0;
    int pe_e=(passo==1)?2:((passo==3)?-1:0);
    int pe_d=(passo==1)?-1:((passo==3)?2:0);
    graphics_fill_rect(px+10,py+31+pe_e,8,6,macacao);
    graphics_fill_rect(px+22,py+31+pe_d,8,6,macacao);
    graphics_fill_rect(px+9, py+35+pe_e,10,3,Shade(macacao,-30));
    graphics_fill_rect(px+21,py+35+pe_d,10,3,Shade(macacao,-30));

    graphics_fill_rect(px+10,py+19,20,13,corpo);
    graphics_fill_rect(px+8, py+21,24,9, corpo);
    graphics_fill_rect(px+10,py+19,20,3, Shade(corpo,35));
    graphics_fill_rect(px+9, py+28,22,3, macacao);
    graphics_fill_rect(px+17,py+28,6,3,0xFFD040);

    int br_e=(passo==1)?-1:((passo==3)?1:0);
    int br_d=(passo==1)?1:((passo==3)?-1:0);
    graphics_fill_rect(px+5, py+21+br_e,5,8,corpo);
    graphics_fill_rect(px+30,py+21+br_d,5,8,corpo);
    graphics_fill_rect(px+5, py+27+br_e,5,3,0xFFC8A0);
    graphics_fill_rect(px+30,py+27+br_d,5,3,0xFFC8A0);

    graphics_fill_rect(px+11,py+3,18,3,capac);
    graphics_fill_rect(px+9, py+5,22,4,capac);
    graphics_fill_rect(px+8, py+8,24,8,capac);
    graphics_fill_rect(px+11,py+3,18,2,Shade(capac,55));
    graphics_fill_rect(px+9, py+5,6,3,Shade(capac,35));
    graphics_fill_rect(px+19,py+0,2,4,0xFFD040);
    graphics_fill_rect(px+18,py+0,4,2,0xFFF080);

    graphics_fill_rect(px+10,py+9,20,7,0xE8F4FF);
    graphics_fill_rect(px+10,py+9,20,2,0xFFFFFF);
    int ox=p_dir_x*2;
    int oy=p_dir_y*1;
    graphics_fill_rect(px+13+ox,py+11+oy,4,4,0x182848);
    graphics_fill_rect(px+23+ox,py+11+oy,4,4,0x182848);
    graphics_fill_rect(px+14+ox,py+11+oy,2,2,0x4878C0);
    graphics_fill_rect(px+24+ox,py+11+oy,2,2,0x4878C0);

    if(p_escudo){
        uint32_t an=(tick/6)%2?0x70D0FF:0x40A0E0;
        Borda(px+3,py+1,34,38,an);
        Borda(px+2,py+0,36,40,Shade(an,-40));
    }
    if(p_passa && (tick/8)%2==0){
        Borda(px+1,py-1,38,42,0x50D080);
    }
}

static void Draw_Inimigo(int px,int py,int tipo,int estado,int anim,
                         int dir_x,int dir_y){
    uint32_t c=cor_inim[tipo];
    int bal=(anim/7)%2;
    int flut=(anim/14)%2;
    int yo=flut?0:1;

    Sombra(px+20,py+37,22);

    if(estado==1 && (tick/4)%2==0){
        Borda(px+4,py+2+yo,32,34,0xFF6040);
    } else if(estado==2 && (tick/8)%2==0){
        Borda(px+5,py+3+yo,30,32,Shade(c,70));
    }

    if(tipo==IN_FANTASMA){
        const Tema* T=Tema_Actual();
        uint32_t cc=Mistura(c,T->chao_a,25);
        graphics_fill_rect(px+13,py+3+yo,14,3,Shade(cc,40));
        graphics_fill_rect(px+10,py+5+yo,20,4,cc);
        graphics_fill_rect(px+8, py+8+yo,24,16,cc);
        graphics_fill_rect(px+10,py+5+yo,20,2,Shade(cc,60));
        graphics_fill_rect(px+8, py+8+yo,4,10,Shade(cc,30));
        for(int k=0;k<5;k++){
            int alt=4+(((k+bal)%2)?3:0);
            graphics_fill_rect(px+8+k*5,py+24+yo,5,alt,cc);
            graphics_fill_rect(px+8+k*5,py+24+yo+alt-1,5,1,Shade(cc,-40));
        }
        graphics_fill_rect(px+12,py+12+yo,6,7,0xE8F0FF);
        graphics_fill_rect(px+22,py+12+yo,6,7,0xE8F0FF);
        graphics_fill_rect(px+13+dir_x,py+14+yo+dir_y,4,4,0x6048A0);
        graphics_fill_rect(px+23+dir_x,py+14+yo+dir_y,4,4,0x6048A0);
        graphics_fill_rect(px+17,py+21+yo,6,2,Shade(cc,-50));
        return;
    }

    int topo_y=py+4+yo;
    int corpo_y=py+9+yo;
    int corpo_h=16;

    if(tipo==IN_PATRULHA){
        graphics_fill_rect(px+12,topo_y+1,16,3,c);
        graphics_fill_rect(px+9, topo_y+3,22,4,c);
        graphics_fill_rect(px+8, corpo_y,24,corpo_h,c);
        graphics_fill_rect(px+14,topo_y-2,12,3,Shade(c,-45));
        graphics_fill_rect(px+16,topo_y-4,8,3,Shade(c,-25));
    } else {
        graphics_fill_rect(px+13,topo_y,14,3,c);
        graphics_fill_rect(px+10,topo_y+2,20,4,c);
        graphics_fill_rect(px+8, corpo_y,24,corpo_h,c);
    }

    graphics_fill_rect(px+13,topo_y,14,2,Shade(c,55));
    graphics_fill_rect(px+8, corpo_y,4,corpo_h-4,Shade(c,30));
    graphics_fill_rect(px+28,corpo_y,4,corpo_h-4,Shade(c,-35));

    for(int k=0;k<4;k++){
        int yy=py+25+yo+(((k+bal)%2)?2:0);
        graphics_fill_rect(px+8+k*6,yy,6,4,c);
        graphics_fill_rect(px+8+k*6,yy+3,6,1,Shade(c,-45));
    }

    if(tipo==IN_CACADOR){
        uint32_t lc=(tick/5)%2?0xFFFF90:0xFFD040;
        graphics_fill_rect(px+12,topo_y-5,3,6,Shade(c,50));
        graphics_fill_rect(px+25,topo_y-5,3,6,Shade(c,50));
        graphics_fill_rect(px+11,topo_y-7,5,3,lc);
        graphics_fill_rect(px+24,topo_y-7,5,3,lc);
    }
    else if(tipo==IN_LENTO){
        graphics_fill_rect(px+19,topo_y-4,2,5,Shade(c,40));
        graphics_fill_rect(px+18,topo_y-6,4,3,Shade(c,70));
    }

    int eye_y=py+13+yo;
    if(tipo==IN_LENTO){
        graphics_fill_rect(px+11,eye_y+2,7,5,0xFFFFFF);
        graphics_fill_rect(px+22,eye_y+2,7,5,0xFFFFFF);
        graphics_fill_rect(px+11,eye_y+1,7,2,Shade(c,-30));
        graphics_fill_rect(px+22,eye_y+1,7,2,Shade(c,-30));
        graphics_fill_rect(px+13+dir_x,eye_y+3+dir_y,3,3,0x181828);
        graphics_fill_rect(px+24+dir_x,eye_y+3+dir_y,3,3,0x181828);
    }
    else if(tipo==IN_CACADOR){
        graphics_fill_rect(px+10,eye_y,8,8,0xFFFFFF);
        graphics_fill_rect(px+22,eye_y,8,8,0xFFFFFF);
        graphics_fill_rect(px+12+dir_x*2,eye_y+2+dir_y*2,4,4,0x101020);
        graphics_fill_rect(px+24+dir_x*2,eye_y+2+dir_y*2,4,4,0x101020);
        graphics_fill_rect(px+12+dir_x*2,eye_y+2+dir_y*2,2,2,0x405070);
        graphics_fill_rect(px+24+dir_x*2,eye_y+2+dir_y*2,2,2,0x405070);
        graphics_fill_rect(px+14,py+22+yo,12,3,0x201020);
        for(int k=0;k<3;k++)
            graphics_fill_rect(px+15+k*4,py+22+yo,2,2,0xFFFFFF);
    }
    else {
        graphics_fill_rect(px+11,eye_y,7,7,0xFFFFFF);
        graphics_fill_rect(px+22,eye_y,7,7,0xFFFFFF);
        graphics_fill_rect(px+13+dir_x,eye_y+2+dir_y,3,3,0x181828);
        graphics_fill_rect(px+24+dir_x,eye_y+2+dir_y,3,3,0x181828);
        graphics_fill_rect(px+11,eye_y-1,7,2,Shade(c,-50));
        graphics_fill_rect(px+22,eye_y-1,7,2,Shade(c,-50));
        graphics_fill_rect(px+16,py+22+yo,8,2,Shade(c,-60));
    }
}

/* ============================================================================
   [21] PAINEL
============================================================================ */

static void Render_Painel(void){
    const Tema* T=Tema_Actual();

    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"BOMBERMAN",0xFF9030,1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,0x607090,1);
    graphics_fill_rect(PX+PW-34,y-1,22,10,Cfg_CorCapacete());
    Borda(PX+PW-35,y-2,24,12,0x506878);
    y+=18;

    sys_draw_string(PX+12,y,"TEMA",0x8090A0,1); y+=11;
    sys_draw_string(PX+12,y,T->nome,0x60C0E0,1); y+=16;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"FASE",0x8090A0,1);
    sys_draw_string(PX+90,y,"VIDAS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),fase);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),N_FASES);
    sys_draw_string(PX+12,y,b,0x40D0FF,1);
    for(int i=0;i<vidas&&i<6;i++){
        int nx=PX+90+i*15;
        graphics_fill_rect(nx+2,y,9,4,Cfg_CorCapacete());
        graphics_fill_rect(nx,y+4,13,5,0xF0F0F8);
    }
    y+=18;

    sys_draw_string(PX+12,y,"ARSENAL",0x8090A0,1); y+=12;
    b[0]='\0'; s_copy(b,sizeof(b),"BOMBAS "); num_cat(b,sizeof(b),p_max_bombas);
    s_cat(b,sizeof(b),"  FOGO "); num_cat(b,sizeof(b),p_range);
    sys_draw_string(PX+12,y,b,0xE08050,1); y+=12;
    b[0]='\0'; s_copy(b,sizeof(b),"VELOC ");
    num_cat(b,sizeof(b),(int)(p_vel*10.0f));
    sys_draw_string(PX+12,y,b,0x40C0E0,1);
    if(p_escudo) sys_draw_string(PX+90,y,"ESCUDO",0x40A0E0,1);
    y+=13;

    if(p_remoto) sys_draw_string(PX+12,y,"RELOGIO [J]",0xB060E0,1);
    if(p_passa)  sys_draw_string(PX+108,y,"PASSA-PAREDES",0x50D080,1);
    if(p_remoto||p_passa) y+=13;
    y+=5;

    sys_draw_string(PX+12,y,"PORTA",0x8090A0,1);
    {
        const char* pe = porta_aberta ? "ABERTA!" :
                         (porta_revelada ? "REVELADA" : "ESCONDIDA");
        uint32_t pc2 = porta_aberta ? 0xFFD700 :
                       (porta_revelada ? 0xC0A060 : 0x607080);
        sys_draw_string(PX+64,y,pe,pc2,1);
    }
    y+=16;

    sys_draw_string(PX+12,y,"INIMIGOS",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),inim_vivos);
    sys_draw_string(PX+90,y,b,inim_vivos?0xE06080:0x50D060,1);
    y+=13;

    for(int i=0;i<MAX_INIM && y<PY+GH-170;i++){
        if(!g_inim[i].vivo) continue;
        int t=g_inim[i].tipo;
        graphics_fill_rect(PX+13,y+1,8,2,cor_inim[t]);
        graphics_fill_rect(PX+12,y+3,10,6,cor_inim[t]);
        graphics_fill_rect(PX+14,y+4,2,2,0xFFFFFF);
        graphics_fill_rect(PX+18,y+4,2,2,0xFFFFFF);
        sys_draw_string(PX+26,y,nome_inim[t],0x90A0B0,1);
        const char* est = g_inim[i].estado==1 ? "FOGE" :
                          (g_inim[i].estado==2 ? "CACA" : "");
        uint32_t ce = g_inim[i].estado==1 ? 0xFF6040 : 0xFFD040;
        if(est[0]) sys_draw_string(PX+112,y,est,ce,1);
        y+=11;
    }
    y+=8;

    sys_draw_string(PX+12,y,"POWER-UPS",0x8090A0,1); y+=12;
    for(int i=0;i<N_PU;i++){
        graphics_fill_rect(PX+12,y,10,9,pu_cor[i]);
        sys_draw_string(PX+14,y+1,pu_letra[i],0x000000,1);
        sys_draw_string(PX+28,y+1,pu_nome[i],0x90A0B0,1);
        y+=11;
    }
    y+=8;

    sys_draw_string(PX+12,y,"WASD mover",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESP bomba  J detona",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC pause M som R reset",0x607080,1); y+=13;
    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
}

/* ============================================================================
   [22] RENDER DO CENARIO
   
   Fundo, chao, detalhes, perigo, porta, muros, blocos, power-ups,
   bombas, fogo, inimigos, jogador, particulas, ambiente, moldura.
   
   NAO desenha caixas de estado nem painel — isso e do Render_Game().
   O menu chama esta funcao para ter o jogo sem os relatorios.
============================================================================ */

static void Render_Cenario(void){
    const Tema* T=Tema_Actual();

    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    for(int i=0;i<10;i++){
        int fh=GH/10;
        int fy=GY+i*fh;
        if(i==9) fh=GH-9*(GH/10);
        graphics_fill_rect(GX,fy,GW,fh,
                           Mistura(T->fundo_topo,T->fundo_base,i*100/9));
    }

    for(int i=0;i<8;i++){
        int fh=MH/8;
        int fy=MY+i*fh;
        if(i==7) fh=MH-7*(MH/8);
        uint32_t c=Mistura(T->chao_a,T->chao_b,i*100/7);
        graphics_fill_rect(MX,fy,MW,fh,c);
    }

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            if((r+c)%2==0 && g_mapa[r][c]==C_VAZIO)
                graphics_fill_rect(MX+c*TILE,MY+r*TILE,TILE,TILE,T->chao_b);

    /* detalhes do chao por tema */
    for(int r=1;r<ROWS-1;r++)
        for(int c=1;c<COLS-1;c++){
            if(g_mapa[r][c]!=C_VAZIO) continue;
            int px=MX+c*TILE, py=MY+r*TILE;
            unsigned h=(unsigned)(r*COLS+c)*2654435761u;
            switch(T->muro_estilo){
                case 0:
                    for(int k=0;k<3;k++){
                        int ox=(int)((h>>(k*5))&0xF);
                        int oy=(int)((h>>(k*3+2))&0xF);
                        graphics_fill_rect(px+4+ox,py+4+oy,2,2,T->chao_detalhe);
                    }
                    break;
                case 1:
                    graphics_fill_rect(px+6,py+12,12,1,T->chao_detalhe);
                    graphics_fill_rect(px+20,py+26,14,1,T->chao_detalhe);
                    break;
                case 2:
                    if((h&7)==0){
                        graphics_fill_rect(px+8,py+14,20,10,T->chao_detalhe);
                        graphics_fill_rect(px+10,py+16,8,2,Shade(T->chao_detalhe,30));
                    }
                    break;
                case 3:
                    graphics_fill_rect(px+8,py+10,6,2,T->chao_detalhe);
                    graphics_fill_rect(px+22,py+24,7,2,T->chao_detalhe);
                    break;
                case 4:
                    for(int k=0;k<2;k++){
                        int ox=(int)((h>>(k*6))&0xF);
                        int oy=(int)((h>>(k*4+3))&0xF);
                        graphics_fill_rect(px+6+ox,py+6+oy,2,2,T->chao_detalhe);
                    }
                    break;
                case 5:
                    graphics_fill_rect(px+10,py+8,2,10,T->chao_detalhe);
                    graphics_fill_rect(px+12,py+16,10,2,T->chao_detalhe);
                    break;
                case 6:
                    if((h&3)==0){
                        graphics_fill_rect(px+14,py+18,4,3,T->chao_detalhe);
                        graphics_fill_rect(px+15,py+17,2,5,T->chao_detalhe);
                    }
                    break;
                default:
                    if((h&3)==0){
                        int pulso=(tick/16)%3;
                        uint32_t fc=(pulso==0)?0x8C3820:(pulso==1)?0xA04828:0x703018;
                        graphics_fill_rect(px+8,py+16,22,2,fc);
                        graphics_fill_rect(px+18,py+10,2,14,fc);
                    }
                    break;
            }
        }

    /* celulas em risco */
    if(Cfg.perigo_vis){
        for(int r=0;r<ROWS;r++)
            for(int c=0;c<COLS;c++){
                if(g_perigo[r][c]<=0) continue;
                if(g_fogo[r][c].ativo) continue;
                if(g_mapa[r][c]!=C_VAZIO) continue;
                int p=g_perigo[r][c];
                if(p<35) continue;
                int px=MX+c*TILE+sx, py=MY+r*TILE+sy;
                uint32_t tint=(p>70)?0x502018:0x382018;
                graphics_fill_rect(px+2,py+2,TILE-4,1,tint);
                graphics_fill_rect(px+2,py+TILE-3,TILE-4,1,tint);
                graphics_fill_rect(px+2,py+2,1,TILE-4,tint);
                graphics_fill_rect(px+TILE-3,py+2,1,TILE-4,tint);
            }
    }

    /* porta */
    if(porta_revelada){
        int px=MX+porta_gx*TILE+sx, py=MY+porta_gy*TILE+sy;
        uint32_t pc=porta_aberta?T->porta_aberta:T->porta_fechada;
        graphics_fill_rect(px+6,py+4,28,34,pc);
        graphics_fill_rect(px+9,py+7,22,28,Shade(pc,-40));
        graphics_fill_rect(px+26,py+20,4,4,Shade(pc,60));
        if(porta_aberta){
            if((tick/8)%2==0) Borda(px+4,py+2,32,38,Shade(pc,60));
            {
                int alt=14+(int)(msin((float)tick*0.10f)*6.0f);
                uint32_t fc=(tick/6)%2?0xFFFF80:0xFFD700;
                graphics_fill_rect(px+18,py-alt,4,alt,fc);
                graphics_fill_rect(px+16,py-alt-4,8,4,Shade(fc,40));
            }
        }
    }

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            int px=MX+c*TILE+sx, py=MY+r*TILE+sy;
            int t=g_mapa[r][c];
            if(t==C_MURO)       Draw_Muro(px,py,T);
            else if(t==C_BLOCO) Draw_Bloco(px,py,T);
        }

    for(int i=0;i<MAX_POWER;i++){
        if(!g_power[i].ativo) continue;
        if(g_power[i].vida<160 && (tick/5)%2==0) continue;
        int px=MX+g_power[i].gx*TILE+sx;
        int py=MY+g_power[i].gy*TILE+sy;
        uint32_t c=pu_cor[g_power[i].tipo];
        int pulso=(tick/10)%2;
        graphics_fill_rect(px+7,py+7,26,26,c);
        graphics_fill_rect(px+7,py+7,26,3,Shade(c,60));
        Borda(px+6,py+6,28,28,pulso?Shade(c,80):Shade(c,-30));
        sys_draw_string(px+16,py+16,pu_letra[g_power[i].tipo],0x000000,1);
    }

    /* bombas */
    for(int i=0;i<MAX_BOMBAS;i++){
        if(!g_bombas[i].ativa) continue;
        int px=MX+(int)g_bombas[i].x+sx;
        int py=MY+(int)g_bombas[i].y+sy;
        bool relogio=g_bombas[i].remota;
        bool urgente=!relogio && g_bombas[i].timer<35;
        int pulso=urgente?((tick/3)%2):((tick/10)%2);
        uint32_t corpo=pulso?0x383848:0x181820;
        if(relogio) corpo=pulso?0x403058:0x201830;

        Sombra(px+20,py+35,22);
        graphics_fill_rect(px+12,py+10,16,3,corpo);
        graphics_fill_rect(px+9, py+13,22,16,corpo);
        graphics_fill_rect(px+12,py+29,16,4,corpo);
        graphics_fill_rect(px+13,py+15,6,5,Shade(corpo,70));

        if(relogio){
            graphics_fill_rect(px+15,py+16,11,11,0xE8E0F8);
            Borda(px+14,py+15,13,13,0x8050B0);
            {
                float ang=(float)tick*0.12f;
                int hx=px+20+(int)(mcos(ang)*4.0f);
                int hy=py+21+(int)(msin(ang)*4.0f);
                graphics_fill_rect(px+20,py+21,1,1,0x301848);
                graphics_fill_rect(hx,hy,2,2,0xB060E0);
            }
            if((tick/8)%2==0) graphics_fill_rect(px+18,py+6,5,4,0xE080FF);
            else              graphics_fill_rect(px+18,py+6,5,4,0x603880);
        } else {
            graphics_fill_rect(px+19,py+6,3,5,0x806040);
            uint32_t faisca=urgente?0xFF4020:0xFFC040;
            graphics_fill_rect(px+17,py+3,7,4,faisca);
            if(pulso) graphics_fill_rect(px+19,py+1,3,3,0xFFFF80);
        }
    }

    /* fogo */
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            if(!g_fogo[r][c].ativo) continue;
            int px=MX+c*TILE+sx, py=MY+r*TILE+sy;
            int t=g_fogo[r][c].timer;
            float inten=(float)t/(float)FOGO_FRAMES;
            uint32_t ext=(inten>0.6f)?0xFF6020:((inten>0.3f)?0xE04010:0xA02808);
            uint32_t mei=(inten>0.6f)?0xFFC040:((inten>0.3f)?0xE09020:0xA06010);
            uint32_t nuc=(inten>0.5f)?0xFFFFC0:0xFFD080;

            graphics_fill_rect(px,py,TILE,TILE,ext);
            if(g_fogo[r][c].tipo==0){
                graphics_fill_rect(px+4,py+4,TILE-8,TILE-8,mei);
                graphics_fill_rect(px+12,py+12,TILE-24,TILE-24,nuc);
            } else {
                int d=g_fogo[r][c].dir;
                if(d==0||d==1){
                    graphics_fill_rect(px+8,py,TILE-16,TILE,mei);
                    graphics_fill_rect(px+15,py,TILE-30,TILE,nuc);
                } else {
                    graphics_fill_rect(px,py+8,TILE,TILE-16,mei);
                    graphics_fill_rect(px,py+15,TILE,TILE-30,nuc);
                }
            }
        }

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].vivo) continue;
        Draw_Inimigo(MX+(int)g_inim[i].x+sx,MY+(int)g_inim[i].y+sy,
                     g_inim[i].tipo,g_inim[i].estado,g_inim[i].anim,
                     g_inim[i].dir_x,g_inim[i].dir_y);
    }

    if(!game_over)
        Draw_Jogador(MX+(int)p_x+sx,MY+(int)p_y+sy,p_invenc>0);

    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        ArenaRect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    Render_Ambiente();
    Render_Celebracao();

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
    }

    Borda(MX-2,MY-2,MW+4,MH+4,T->borda_maze);
    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);
}

/* ============================================================================
   [23] RENDER DO JOGO — cenario + mensagens + caixas + painel
   
   O FINAL DA FASE 8 usa o formato do Top Gear: caixa grande,
   moldura dourada pulsante, titulo escala 3, cinco estatisticas.
============================================================================ */

static void Render_Game(void){
    Render_Cenario();

    if(msg_timer>0 && !bm_no_menu){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    int cx=MX+MW/2, cy=MY+MH/2;

    if(bm_no_menu){
        /* nada — o menu trata do seu proprio desenho */
    }
    else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x102040);
        Borda(cx-110,cy-30,220,60,0x4080D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    }
    else if(game_over){
        graphics_fill_rect(cx-140,cy-60,280,120,0x301010);
        Borda(cx-140,cy-60,280,120,0xA03030);
        sys_draw_string(cx-36,cy-44,"GAME OVER",0xFFFFFF,1);
        char b[64];
        b[0]='\0';
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-18,b,0xFFD700,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"FASE: "); num_cat(b,sizeof(b),fase);
        sys_draw_string(cx-40,cy-2,b,0x40D0FF,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"COMBO MAX: "); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(cx-64,cy+14,b,0xFF8000,1);
        sys_draw_string(cx-64,cy+38,"R para recomecar",0xFFFF00,1);
    }
    else if(fase_limpa){
        char b[80];

        if(fase>=N_FASES && Cfg.final_rico){
            /* FINAL ESTILO TOP GEAR — so na fase 8 */
            int bx=cx-185, by=cy-100;
            int bw=370, bh=200;

            graphics_fill_rect(bx,by,bw,bh,0x181030);
            {
                int p=(tick/8)%2;
                Borda(bx,by,bw,bh,p?0xFFD700:0xFFA030);
                Borda(bx+2,by+2,bw-4,bh-4,p?0xFFA030:0xFFD700);
                Borda(bx-2,by-2,bw+4,bh+4,0x604010);
            }
            {
                const char* tit="CAMPEAO!";
                int tw=(int)strlen(tit)*8*3;
                uint32_t tc=(tick/10)%2?0xFFE060:0xFFD000;
                sys_draw_string(cx-tw/2,by+14,tit,tc,3);
            }
            sys_draw_string(cx-104,by+48,"MUNDIAL DE BOMBERMAN",0xFFD020,1);
            sys_draw_string(cx-108,by+64,"Os 8 labirintos conquistados!",0x80E0A0,1);

            int ly=by+88;
            b[0]='\0'; s_copy(b,sizeof(b),"PONTOS FINAIS: ");
            num_cat(b,sizeof(b),score);
            sys_draw_string(cx-88,ly,b,0xFFFFFF,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"RECORDE: ");
            num_cat(b,sizeof(b),hiscore);
            sys_draw_string(cx-72,ly,b,0xFFD700,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"COMBO MAXIMO: x");
            num_cat(b,sizeof(b),combo_max);
            sys_draw_string(cx-80,ly,b,0xFF8000,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"VIDAS RESTANTES: ");
            num_cat(b,sizeof(b),vidas);
            sys_draw_string(cx-88,ly,b,0xFF6090,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"FASES: ");
            num_cat(b,sizeof(b),N_FASES);
            s_cat(b,sizeof(b)," / ");
            num_cat(b,sizeof(b),N_FASES);
            sys_draw_string(cx-56,ly,b,0x50D060,1); ly+=22;

            if((tick/16)%2==0)
                sys_draw_string(cx-100,ly,"ESPACO para jogar de novo",0xFFFF00,1);
        }
        else {
            graphics_fill_rect(cx-160,cy-62,320,124,0x103010);
            Borda(cx-160,cy-62,320,124,0x30A030);
            sys_draw_string(cx-56,cy-46,"FASE CONCLUIDA",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"BONUS: ");
            num_cat(b,sizeof(b),600+vidas*200+blocos_rest*5);
            sys_draw_string(cx-56,cy-18,b,0xFFD700,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"PROXIMO: ");
            if(fase<N_FASES) s_cat(b,sizeof(b),g_tema[fase].nome);
            sys_draw_string(cx-120,cy+4,b,0x60C0E0,1);
            sys_draw_string(cx-104,cy+34,"ESPACO para a proxima fase",0xFFFF00,1);
        }
    }

    Render_Painel();
}

static void Flush_Grafico_Janela(void){
    if(my_app_slot<0||!MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    Render_Game();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

/* ============================================================================
   [24] MENUS
   
   BM_RUNTIME.H ja entrou no topo.
   BM_MENU.H entra AQUI porque usa Render_Cenario, Borda, Shade,
   s_copy, num_cat, Tocar, Msg e bm_no_menu.
============================================================================ */
#include "BM_MENU.H"

/* ============================================================================
   [25] IPC
============================================================================ */
static char Obter_Tecla_Entrada(void){
    if (my_app_slot < 0) return 0;
    volatile AppWindowInfo* w = &IPC_WINDOW_LIST[my_app_slot];
    if (w->tem_evento_teclado == 1) {
        char key = (char)w->fila_teclado_virtual;
        w->tem_evento_teclado = 0;
        return key;
    }
    return get_key();
}

static void Tratar_Fechamento_Software(void){
    if(my_app_slot<0) return;
    Audio_Stop();
    hda_fechar();
    Cfg_Salvar();
    if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0) memset(b0,0,WIN_W*WIN_H*4);
    if(b1) memset(b1,0,WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

/* ============================================================================
   [26] COMANDOS DISCRETOS
============================================================================ */

static void Ir_Para_Menu(void){
    Audio_Stop();
    Cfg_Salvar();
    tela_actual=TELA_MENU;
    menu_sel=1;
    bm_no_menu=1;
}

static void Tratar_Tecla(unsigned char k){
    if(k==0) return;

    if(k=='r'||k=='R'){ Audio_Stop(); Novo_Jogo(); return; }
    if(k=='m'||k=='M'){
        mudo=!mudo;
        if(mudo) Audio_Stop(); else aud_iniciado=0;
        Msg(mudo?"SOM DESLIGADO":"SOM LIGADO");
        return;
    }
    if(k=='j'||k=='J'){ Detonar_Remoto(); return; }

    if(k==' '){
        if(game_over){ Audio_Stop(); Novo_Jogo(); return; }
        if(fase_limpa){
            Audio_Stop();
            if(fase>=N_FASES) Novo_Jogo();
            else Nova_Fase(fase+1);
            return;
        }
        if(pausado){ pausado=false; Msg("CONTINUANDO"); return; }
        return;
    }
}

/* ============================================================================
   [27] MAIN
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

    Cfg_Carregar();
    Gerar_SFX();
    hda_abrir();
    Carregar_Hiscore();

    /* Cena de fundo do menu: fase inicial montada, jogador posicionado. */
    Novo_Jogo();
    esperando=true;
    tick=0;
    msg_timer=0;

    tela_actual=TELA_MENU;
    menu_sel=0;
    bm_no_menu=1;

    Flush_Grafico_Janela();

    bool ultimo_foco=false;
    static int mouse_down=0,click_quiet=3;
    static int ultimo_x=0,ultimo_y=0;
    uint64_t kb_ant=0;

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
            Tratar_Fechamento_Software();
            break;
        }

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow) ((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            if(!focado){
                k_esq=k_dir=k_cima=k_baixo=false;
                kb_ant=0;
            }
        }

        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        /* ---------------- MENUS ---------------- */
        if(tela_actual!=TELA_JOGO){
            bm_no_menu=1;

            if(focado){
                Menu_Input(kb,kb_ant);
                kb_ant=kb;
            }

            if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
                Tratar_Fechamento_Software();
                break;
            }
            bm_no_menu=(tela_actual!=TELA_JOGO)?1:0;

            Audio_Tick();
            tick++;

            if(my_app_slot>=0&&MyApp.MainWindow){
                gui_draw_form((TForm*)MyApp.MainWindow);
                gui_render_form((TForm*)MyApp.MainWindow);

                if(tela_actual==TELA_MENU)        Render_Menu();
                else if(tela_actual==TELA_CONFIG) Render_Config();
                else                             Render_Game();

                OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
            }
            sys_sleep(16);
            continue;
        }

        bm_no_menu=0;

        /* ---------------- JOGO ---------------- */
        if(focado){
            k_esq   =(kb&KB_LEFT)!=0;
            k_dir   =(kb&KB_RIGHT)!=0;
            k_cima  =(kb&KB_UP)!=0;
            k_baixo =(kb&KB_DOWN)!=0;

            if((kb&KB_SPACE)&&!(kb_ant&KB_SPACE))
                Plantar_Bomba();

            if((kb&KB_ENTER)&&!(kb_ant&KB_ENTER))
                Detonar_Remoto();
            if((kb&KB_J)&&!(kb_ant&KB_J))
                Detonar_Remoto();

            if((kb&KB_ESC)&&!(kb_ant&KB_ESC)){
                if(!game_over&&!esperando&&!fase_limpa){
                    pausado=!pausado;
                    if(pausado) Audio_Stop(); else aud_iniciado=0;
                    Msg(pausado?"PAUSADO":"CONTINUANDO");
                }
            }

            kb_ant=kb;

            char key=Obter_Tecla_Entrada();
            if(key!=0){
                unsigned char kk=(unsigned char)key;
                rng_state^=(uint32_t)kk*2654435761u;
                Tratar_Tecla(kk);
            }
        }

        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;
            if(focado){
                int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
                int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
                ultimo_x=rx; ultimo_y=ry;
                mouse_down=1;
                if(rx>=MX&&rx<MX+MW&&ry>=MY&&ry<MY+MH){
                    if(game_over){ Audio_Stop(); Novo_Jogo(); }
                    else if(fase_limpa){
                        Audio_Stop();
                        if(fase>=N_FASES) Novo_Jogo(); else Nova_Fase(fase+1);
                    }
                    else if(!pausado) Plantar_Bomba();
                }
                events_process_mouse(rx,ry,1,0);
                GUI_ProcessMouseClick(&MyApp,rx,ry);
            }
        } else {
            if(click_quiet<3) click_quiet++;
        }

        if(click_quiet>=3&&mouse_down){
            events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            mouse_down=0;
        }

        Update_Game();
        Flush_Grafico_Janela();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
