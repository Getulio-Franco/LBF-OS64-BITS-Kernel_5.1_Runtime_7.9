/* ============================================================================
   PAC-MAN LBF v3.2
   
   ---------------------------------------------------------------------------
   CORRECCOES v3.2 — DIVISAO POR ZERO ELIMINADA
   
   [1] TODAS AS DIVISOES PROTEGIDAS. O crash em Ring 0 acontecia no
       arranque. Tres pontos estavam expostos:
         - Gerar_SFX caso S_COME dividia por (n/2), que e 0 se n<2
         - Render_Painel dividia por medo_total antes de Nova_Fase
         - Consumir_Celula dividia total_pastilhas sem verificar
       Agora usam helpers Div_Int / Div_Float que devolvem 0 quando
       o divisor e zero, mais guardas explicitas nos pontos criticos.
   
   [2] LABIRINTO INVALIDO DETECTADO. Se total_pastilhas ficar 0 (layout
       corrompido ou lido errado), remonta com o classico em vez de
       continuar e dividir por zero.
   
   [3] ESTADO INICIALIZADO ANTES DO PRIMEIRO FRAME. medo_total,
       total_pastilhas e modo_timer recebem valores seguros na
       declaracao, para o painel poder desenhar antes de Nova_Fase.
   
   ---------------------------------------------------------------------------
   MANTIDO DA v3.1
   
   Lab_Actual() usa a fase correcta (era sempre 1).
   Oito labirintos abertos, sem aneis concentricos.
   Guia deterministico dos olhos: chegam sempre a casa e regeneram.
   Fantasmas a ~72% da velocidade do Pac-Man.
   Oito temas com particulas ambientais.
   Contagem 3-2-1 antes de cada fase e apos cada morte.
   
   OS QUATRO FANTASMAS
     BLINKY  alvo = celula do jogador
     PINKY   alvo = 4 celulas A FRENTE
     INKY    alvo = reflexo do Blinky sobre 2 a frente
     CLYDE   persegue de longe, foge se perto (<8)
   
   CONTROLES
     WASD / setas    direcao (buffer de curva)
     Mouse           clique guia o Pac-Man
     ESPACO          iniciar / proxima fase
     ESC             pause      M mute      R reiniciar
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);
extern int64_t sys_gui_get_prop(void* handle, int prop);

/* ============================================================================
   [1] CONFIGURACAO
============================================================================ */

#define APP_TITLE   "Pac-Man LBF v3.2"

#define WIN_W       900
#define WIN_H       680

#define GX          20
#define GY          60
#define GW          640
#define GH          560

#define PX          (GX + GW + 20)
#define PY          GY
#define PW          (WIN_W - PX - 20)

#define TILE        20
#define COLS        28
#define ROWS        27
#define MW          (COLS * TILE)
#define MH          (ROWS * TILE)
#define MX          (GX + (GW - MW)/2)
#define MY          (GY + (GH - MH)/2)

#define MAX_PARTS   160
#define N_FASES     8
#define N_FANT      4

#define HS_FILE     "PACMAN.DAT"

#define M_PI_F      3.14159265358979f

#define VEL_PAC_BASE    2.70f
#define VEL_PAC_MAX     3.30f
#define VEL_FANT_BASE   1.95f
#define VEL_FANT_MAX    2.45f
#define VEL_FANT_MEDO   1.25f
#define VEL_FANT_VOLTA  4.40f
#define VEL_TUNEL_MULT  0.62f

#define ASSIST_PAC      3.0f
#define TOL_CURVA       5.0f

#define MORTE_FRAMES    80
#define MEDO_PISCA      110
#define REGEN_FRAMES    46

#define COUNT_FRAMES    40

#define BFS_MAX     (ROWS*COLS)

#define MAX_AMB     64

enum {
    AMB_NADA=0, AMB_FOLHAS, AMB_AREIA, AMB_CHUVA, AMB_NEVE,
    AMB_POEIRA, AMB_GAIVOTA, AMB_BRASA
};

int my_app_slot = -1;
TGUIEnvironment MyApp;

static int fase = 1;

/* ============================================================================
   [2] TIPOS DE CELULA
============================================================================ */

#define C_VAZIO     0
#define C_MURO      1
#define C_PASTILHA  2
#define C_PILULA    3
#define C_PORTA     4
#define C_CASA      5
#define C_TUNEL     6

static int g_mapa[ROWS][COLS];

/* ============================================================================
   [3] OS OITO LABIRINTOS
============================================================================ */

static const char* lab_classico[ROWS] = {
    "############################",
    "#............##............#",
    "#.####.#####.##.#####.####.#",
    "#o####.#####.##.#####.####o#",
    "#.####.#####.##.#####.####.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#.####.##.########.##.####.#",
    "#......##....##....##......#",
    "######.##### ## #####.######",
    "######.##### ## #####.######",
    "######.##          ##.######",
    "######.## ###--### ##.######",
    "######.## #HHHHHH# ##.######",
    "TTTTTT.   #HHHHHH#   .TTTTTT",
    "######.## #HHHHHH# ##.######",
    "######.## ######## ##.######",
    "######.##          ##.######",
    "######.## ######## ##.######",
    "######.## ######## ##.######",
    "#............##............#",
    "#.####.#####.##.#####.####.#",
    "#.####.#####.##.#####.####.#",
    "#o..##.......  .......##..o#",
    "###.##.##.########.##.##.###",
    "#......##....##....##......#",
    "############################"
};

static const char* lab_cruz[ROWS] = {
    "############################",
    "#o..........#..#..........o#",
    "#.####.####.#..#.####.####.#",
    "#.####.####.#..#.####.####.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#......##....##....##......#",
    "#.####.##### ## #####.####.#",
    "#.####.##### ## #####.####.#",
    "#..........................#",
    "#.######. ###--### .######.#",
    "#.######. #HHHHHH# .######.#",
    "TTTTT.    #HHHHHH#    .TTTTT",
    "#.######. #HHHHHH# .######.#",
    "#.######. ######## .######.#",
    "#..........................#",
    "#.####.##### ## #####.####.#",
    "#.####.##### ## #####.####.#",
    "#......##....##....##......#",
    "#.####.##.########.##.####.#",
    "#..........................#",
    "#.####.####.#..#.####.####.#",
    "#o####.####.#..#.####.####o#",
    "#...........#..#...........#",
    "#.####.####.####.####.####.#",
    "#..........................#",
    "############################"
};

static const char* lab_serpente[ROWS] = {
    "############################",
    "#o........................o#",
    "#.####.####.##.####.####.#.#",
    "#.####.####.##.####.####.#.#",
    "#..........................#",
    "#.##.####.######.####.##.#.#",
    "#....##.....##.....##....#.#",
    "#.##.##.### ## ###.##.##.#.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#.####.## ###--### ##.####.#",
    "#........ #HHHHHH# ........#",
    "TTTTTT.   #HHHHHH#   .TTTTTT",
    "#........ #HHHHHH# ........#",
    "#.####.## ######## ##.####.#",
    "#.####.##          ##.####.#",
    "#..........................#",
    "#.##.##.### ## ###.##.##.#.#",
    "#....##.....##.....##....#.#",
    "#.##.####.######.####.##.#.#",
    "#..........................#",
    "#.####.####.##.####.####.#.#",
    "#o####.####.##.####.####o#.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#..........................#",
    "############################"
};

static const char* lab_arena[ROWS] = {
    "############################",
    "#o........................o#",
    "#.####.####.##.####.####.#.#",
    "#.####.####.##.####.####.#.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#......##....##....##......#",
    "#.####.##### ## #####.####.#",
    "#..........................#",
    "#.##.####.###--###.####.##.#",
    "#........#HHHHHH#..........#",
    "#.####.  #HHHHHH#  .####...#",
    "TTTTTT.  #HHHHHH#  .TTTTTTTT",
    "#.####.  ########  .####...#",
    "#..........................#",
    "#.####.##### ## #####.####.#",
    "#......##....##....##......#",
    "#.####.##.########.##.####.#",
    "#..........................#",
    "#.####.####.##.####.####.#.#",
    "#o####.####.##.####.####o#.#",
    "#..........................#",
    "#.##.####.######.####.##.#.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#..........................#",
    "############################"
};

static const char* lab_grade[ROWS] = {
    "############################",
    "#o........................o#",
    "#.##.##.##.####.##.##.##.#.#",
    "#.##.##.##.####.##.##.##.#.#",
    "#..........................#",
    "#.##.##.##.####.##.##.##.#.#",
    "#....##....####....##......#",
    "#.##.##### #### #####.##.#.#",
    "#..........................#",
    "#.##.##.## ###--### ##.##..#",
    "#........#HHHHHH#..........#",
    "#.##.##. #HHHHHH# .##.##.#.#",
    "TTTTT.   #HHHHHH#   .TTTTTTT",
    "#.##.##. ######## .##.##.#.#",
    "#..........................#",
    "#.##.##### #### #####.##.#.#",
    "#....##....####....##......#",
    "#.##.##.##.####.##.##.##.#.#",
    "#..........................#",
    "#.##.##.##.####.##.##.##.#.#",
    "#o##.##.##.####.##.##.##o#.#",
    "#..........................#",
    "#.##.##.##.####.##.##.##.#.#",
    "#..........................#",
    "#.##.##.##.####.##.##.##.#.#",
    "#..........................#",
    "############################"
};

static const char* lab_espiral[ROWS] = {
    "############################",
    "#o........................o#",
    "#.########.####.########.#.#",
    "#.########.####.########.#.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "#......##....##....##......#",
    "#.####.##### ## #####.####.#",
    "#..........................#",
    "#.######. ###--### .######.#",
    "#.######. #HHHHHH# .######.#",
    "#........ #HHHHHH# ........#",
    "TTTTTT.   #HHHHHH#   .TTTTTT",
    "#........ ######## ........#",
    "#.######.          .######.#",
    "#..........................#",
    "#.####.##### ## #####.####.#",
    "#......##....##....##......#",
    "#.####.##.########.##.####.#",
    "#..........................#",
    "#.########.####.########.#.#",
    "#o########.####.########o#.#",
    "#..........................#",
    "#.####.####.##.####.####.#.#",
    "#..........................#",
    "#.####.##.########.##.####.#",
    "############################"
};

static const char* lab_ilhas[ROWS] = {
    "############################",
    "#o........................o#",
    "#.###.###.######.###.###...#",
    "#.###.###.######.###.###...#",
    "#..........................#",
    "#.###.##.########.##.###...#",
    "#.....##....##....##.......#",
    "#.###.##### ## #####.###...#",
    "#..........................#",
    "#.##.###.###--###.###.##...#",
    "#........#HHHHHH#..........#",
    "#.##.###.#HHHHHH#.###.##...#",
    "TTTTT.   #HHHHHH#   .TTTTTTT",
    "#.##.###.########.###.##...#",
    "#..........................#",
    "#.###.##### ## #####.###...#",
    "#.....##....##....##.......#",
    "#.###.##.########.##.###...#",
    "#..........................#",
    "#.###.###.######.###.###...#",
    "#o###.###.######.###.###o..#",
    "#..........................#",
    "#.##.##.##.####.##.##.##...#",
    "#..........................#",
    "#.###.###.######.###.###...#",
    "#..........................#",
    "############################"
};

static const char* lab_final[ROWS] = {
    "############################",
    "#o..##..............##....o#",
    "#.#.##.####.##.####.##.#.#.#",
    "#.#....####.##.####....#.#.#",
    "#.####................####.#",
    "#.####.##.########.##.####.#",
    "#......##....##....##......#",
    "######.##### ## #####.######",
    "######.##### ## #####.######",
    "######.## ###--### ##.######",
    "######.## #HHHHHH# ##.######",
    "######.   #HHHHHH#   .######",
    "TTTTTT.## #HHHHHH# ##.TTTTTT",
    "######.## ######## ##.######",
    "######.##          ##.######",
    "######.## ######## ##.######",
    "######.## ######## ##.######",
    "#......##....##....##......#",
    "#.####.#####.##.#####.####.#",
    "#.####.#####.##.#####.####.#",
    "#o..##.......  .......##..o#",
    "###.##.##.########.##.##.###",
    "#......##....##....##......#",
    "#.##########.##.##########.#",
    "#..........................#",
    "#.####.####.####.####.####.#",
    "############################"
};

typedef struct {
    const char** linhas;
    const char*  nome;
    const char*  tema;
    uint32_t     cor_muro;
    uint32_t     fundo_topo, fundo_base;
    uint32_t     chao;
    uint32_t     pastilha_cor, pilula_cor, porta_cor;
    int          muro_estilo;
    int          ciclos_curtos;
    int          amb_tipo;
    uint32_t     amb_cor;
} Labirinto;

static const Labirinto g_labs[N_FASES] = {
    { lab_classico, "CLASSICO", "ARCADE NEON",
      0x1030A0, 0x04060C, 0x0C1020, 0x000000,
      0xFFE8C0, 0xFFFFFF, 0xFFB8DE, 0, 0, AMB_NADA,   0x6080C0 },

    { lab_cruz, "CRUZ", "DESERTO DOURADO",
      0xC09040, 0x2A1808, 0x503018, 0x1C1408,
      0xFFF0C0, 0xFFE070, 0xE0A050, 1, 0, AMB_AREIA,  0xF0D898 },

    { lab_serpente, "SERPENTE", "CIDADE NOTURNA",
      0x404C6C, 0x04060C, 0x101830, 0x0A0C16,
      0xD8E4FF, 0x80C0FF, 0x6090D0, 2, 1, AMB_CHUVA,  0x90A8D0 },

    { lab_arena, "ARENA", "PLANICIE DE GELO",
      0x88B8E0, 0x101C2C, 0x28405C, 0x141F2C,
      0xFFFFFF, 0xC0F0FF, 0xA0D8F0, 3, 0, AMB_NEVE,   0xFFFFFF },

    { lab_grade, "GRADE", "PASSEIO ALPINO",
      0x808890, 0x0E1620, 0x203038, 0x181C20,
      0xF0E8D0, 0xFFD870, 0xC0A880, 4, 1, AMB_POEIRA, 0xB8A890 },

    { lab_espiral, "ESPIRAL", "CANYON VERMELHO",
      0xB06038, 0x200E08, 0x481C10, 0x241208,
      0xFFE0A0, 0xFFB050, 0xD08050, 5, 1, AMB_POEIRA, 0xE0A070 },

    { lab_ilhas, "ILHAS", "PRAIA DE CORAL",
      0xD0B8A8, 0x0C2430, 0x18485C, 0x102C34,
      0xFFF8E0, 0xFFFFFF, 0xF0C0B0, 6, 0, AMB_GAIVOTA,0xF8F8FF },

    { lab_final, "FINAL", "NUCLEO VULCANICO",
      0x603080, 0x180618, 0x3C1038, 0x1C0A24,
      0xFFD0FF, 0xFF80FF, 0xE060C0, 7, 1, AMB_BRASA,  0xFF8040 }
};

static const Labirinto* Lab_Actual(void){
    int f=fase;
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;
    return &g_labs[f-1];
}

/* ============================================================================
   [4] FANTASMAS
============================================================================ */

#define F_BLINKY    0
#define F_PINKY     1
#define F_INKY      2
#define F_CLYDE     3

static const char* fant_nome[N_FANT] = { "BLINKY","PINKY","INKY","CLYDE" };
static const uint32_t fant_cor[N_FANT] = {
    0xE03030, 0xFFB8DE, 0x00E8E8, 0xFFB850
};
static int fant_canto_x[N_FANT];
static int fant_canto_y[N_FANT];

#define FE_NORMAL   0
#define FE_MEDO     1
#define FE_VOLTA    2
#define FE_CASA     3
#define FE_SAINDO   4

typedef struct {
    float x, y;
    int   dir_x, dir_y;
    int   estado;
    int   solto;
    int   espera;
    float vel;
    int   bfs_idade;
    int   alvo_c, alvo_r;
    int   regen;
    bool  comido;
} Fantasma;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
typedef struct { float x,y,vx,vy; int tam,fase; uint32_t cor; } Ambiental;

static Fantasma g_fant[N_FANT];
static Particula g_parts[MAX_PARTS];
static Ambiental g_amb[MAX_AMB];
static int g_n_amb=0;

static int bfs_fila[BFS_MAX];
static int bfs_pai[BFS_MAX];
static int bfs_dist[BFS_MAX];

/* ============================================================================
   [5] ESTADO
   
   [3] Valores iniciais seguros: o painel pode desenhar antes de
   Nova_Fase sem dividir por zero.
============================================================================ */

static float p_x, p_y;
static int   p_dir_x=-1, p_dir_y=0;
static int   p_quer_x=-1, p_quer_y=0;
static float p_vel=VEL_PAC_BASE;
static int   p_anim=0;
static bool  p_parado=false;

static int vidas=3, score=0, hiscore=0;
static int pastilhas_rest=1, total_pastilhas=1;
static int combo_fantasma=0, combo_max=0;

static int medo_timer=0, medo_total=440;
static int modo_timer=420, modo_fase=0;
static bool modo_dispersao=true;

static bool fruta_ativa=false;
static int  fruta_timer=0, fruta_gx=1, fruta_gy=1, fruta_tipo=0;
static int  frutas_comidas=0;

static int morte_timer=0;
static int tick=0, msg_timer=0, shake=0, flash=0;
static char msg[64]="";

static int countdown=0, count_num=0, count_vai_timer=0;

static bool pausado=false, mudo=false;
static bool game_over=false, fase_limpa=false, esperando=true;

static int casa_c0=11, casa_c1=16, casa_r0=13, casa_r1=15;
static int porta_c=13, porta_r=12;
static int pac_spawn_c=13, pac_spawn_r=23;
static int fant_spawn_c[N_FANT]={13,13,12,15};
static int fant_spawn_r[N_FANT]={11,14,14,14};
static int blinky_out_c=13, blinky_out_r=11;

static int g_alcance[ROWS][COLS];

static uint32_t rng_state = 0xAC0001u;

/* ============================================================================
   [6] HELPERS
============================================================================ */

/* ---------------------------------------------------------------------------
   [1] DIVISOES SEGURAS
   
   Substituem toda divisao por valor que possa ser zero. Devolvem o
   fallback em vez de executar a instrucao div com divisor 0.
--------------------------------------------------------------------------- */
static int Div_Int(int num,int den,int fallback){
    if(den==0) return fallback;
    return num/den;
}
static float Div_Float(float num,float den,float fallback){
    if(den==0.0f) return fallback;
    return num/den;
}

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
static int iabs_(int a){ return a<0?-a:a; }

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

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=0.8f+frand()*3.0f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-0.6f;
            g_parts[i].vida=10+rand_int(14);
            g_parts[i].cor=cor;
            break;
        }
}

/* ============================================================================
   [7] AUDIO — MIXER EM SOFTWARE
============================================================================ */

#define MIX_FRAMES  24000
#define MIX_TICKS   30
#define SFX_MAX     15000
#define EV_SLOTS    4

enum {
    S_COME=0, S_PILULA, S_FANTASMA, S_FRUTA, S_MORTE,
    S_FASE, S_GAMEOVER, S_INICIO, S_COMBO, S_VOLTA, S_PRONTO,
    S_BIP, S_REGEN,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));

typedef struct { int id; uint32_t pos; int prio; } EvSlot;
static EvSlot ev[EV_SLOTS];
static int ev_cool = 0;
static int mix_tick_count = MIX_TICKS;
static bool audio_rodando = false;

static void Gerar_SFX(void){
    const float sr=48000.0f;
    for(int s=0;s<N_SFX;s++){
        int n;
        switch(s){
            case S_COME:                        n=3200;  break;
            case S_PILULA: case S_FRUTA:
            case S_COMBO: case S_VOLTA:
            case S_BIP: case S_REGEN:           n=9000;  break;
            default:                            n=15000; break;
        }
        /* [1] garante n>=4 para nenhuma divisao interna rebentar */
        if(n<4) n=4;
        if(n>SFX_MAX) n=SFX_MAX;
        sfx_frames[s]=(uint32_t)n;

        /* [1] meio-periodo do S_COME calculado com guarda */
        int meio = n/2;
        if(meio<1) meio=1;

        float acc=0.0f;
        for(int i=0;i<n;i++){
            /* [1] t usa Div_Float: n nunca e 0 mas fica explicito */
            float t=Div_Float((float)i,(float)n,0.0f);
            float env=1.0f-t;
            float freq,val;
            switch(s){
                case S_COME:
                    /* [1] era (i/(n/2))%2 — rebentava se n<2 */
                    freq = ((i/meio)%2==0) ? 440.0f : 620.0f;
                    val = msin(acc)*13000.0f*env;
                    break;
                case S_PILULA:
                    freq=300.0f+700.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)*14000.0f*(1.0f-t*0.4f);
                    break;
                case S_FANTASMA:
                    freq=280.0f+1400.0f*t;
                    val=(msin(acc)*0.5f+msin(acc*3.0f)*0.5f)*15000.0f*env;
                    break;
                case S_FRUTA:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.25f,1.6f};
                    freq=660.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=msin(acc)*14000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_MORTE:
                    freq=900.0f-820.0f*t;
                    if(freq<40.0f) freq=40.0f;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*17000.0f*env;
                    break;
                case S_FASE:{
                    int d=(int)(t*6.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=440.0f*m[d>5?5:d];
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
                case S_COMBO:
                    freq=800.0f+500.0f*msin(t*26.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*13000.0f*env;
                    break;
                case S_VOLTA:
                    freq=1200.0f-600.0f*t;
                    val=(msin(acc)*0.5f+msin(acc*2.5f)*0.5f)*11000.0f*env;
                    break;
                case S_PRONTO:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,1.5f,2.0f,1.5f};
                    freq=520.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=msin(acc)*13000.0f*(1.0f-loc*0.45f);
                    break;}
                case S_BIP:
                    freq=880.0f;
                    val=msin(acc)*14000.0f*(1.0f-t*0.7f);
                    if(t<0.02f) val*=Div_Float(t,0.02f,1.0f);
                    break;
                case S_REGEN:
                    freq=340.0f+520.0f*t+70.0f*msin(t*34.0f);
                    val=(msin(acc)*0.5f+msin(acc*2.01f)*0.3f+msin(acc*3.02f)*0.2f)
                        *12000.0f*(1.0f-t*0.4f);
                    break;
                default:{
                    int d=(int)(t*5.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f};
                    freq=440.0f*m[d>4?4:d];
                    float loc=(t*5.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*14000.0f*(1.0f-loc*0.4f);
                    break;}
            }
            acc+=(2.0f*M_PI_F*freq)/sr;
            if(acc>2.0f*M_PI_F) acc-=2.0f*M_PI_F;
            sfx[s][i]=(int16_t)val;
        }
    }
    for(int i=0;i<EV_SLOTS;i++){ ev[i].id=-1; ev[i].pos=0; ev[i].prio=0; }
}

static void Tocar(int id,int prio){
    if(mudo||id<0||id>=N_SFX) return;
    if(prio==0 && ev_cool>0) return;

    int livre=-1;
    for(int i=0;i<EV_SLOTS;i++)
        if(ev[i].id<0){ livre=i; break; }

    if(livre<0){
        int pior=0;
        for(int i=1;i<EV_SLOTS;i++)
            if(ev[i].prio<ev[pior].prio) pior=i;
        if(prio<=ev[pior].prio) return;
        livre=pior;
    }

    ev[livre].id=id; ev[livre].pos=0; ev[livre].prio=prio;
    if(prio==0) ev_cool=2;
    mix_tick_count=MIX_TICKS;
}

static void Audio_Stop(void){
    sys_audio_stop();
    audio_rodando=false;
    for(int i=0;i<EV_SLOTS;i++){ ev[i].id=-1; ev[i].pos=0; ev[i].prio=0; }
    mix_tick_count=MIX_TICKS;
}

static void Mixar_E_Tocar(void){
    bool tem=false;
    for(int s=0;s<EV_SLOTS;s++) if(ev[s].id>=0){ tem=true; break; }
    if(!tem){
        if(audio_rodando){ sys_audio_stop(); audio_rodando=false; }
        return;
    }

    for(int i=0;i<MIX_FRAMES;i++){
        float v=0.0f;
        for(int s=0;s<EV_SLOTS;s++){
            if(ev[s].id<0) continue;
            uint32_t idx=ev[s].pos+(uint32_t)i;
            if(idx<sfx_frames[ev[s].id])
                v += (float)sfx[ev[s].id][idx]*0.90f;
        }
        if(v> 32000.0f) v= 32000.0f;
        if(v<-32000.0f) v=-32000.0f;
        int16_t sv=(int16_t)v;
        g_mix[i*2]=sv; g_mix[i*2+1]=sv;
    }

    for(int s=0;s<EV_SLOTS;s++){
        if(ev[s].id<0) continue;
        ev[s].pos += MIX_FRAMES;
        if(ev[s].pos>=sfx_frames[ev[s].id]){
            ev[s].id=-1; ev[s].pos=0; ev[s].prio=0;
        }
    }

    sys_audio_stop();
    sys_audio_play(g_mix,(uint32_t)(MIX_FRAMES*4),false);
    audio_rodando=true;
    mix_tick_count=0;
}

static void Audio_Tick(void){
    if(ev_cool>0) ev_cool--;
    if(mudo){
        if(audio_rodando){ sys_audio_stop(); audio_rodando=false; }
        return;
    }
    mix_tick_count++;
    if(mix_tick_count>=MIX_TICKS) Mixar_E_Tocar();
}

/* ============================================================================
   [8] HIGH SCORE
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
    char buf[32];
    buf[0]='\0';
    num_cat(buf,sizeof(buf),hiscore);
    s_cat(buf,sizeof(buf),"\n");
    sys_fat_write(HS_FILE,buf,(uint32_t)strlen(buf));
}

/* ============================================================================
   [9] CONSULTA DE CELULA
============================================================================ */

static int Cel_Em(int c,int r){
    if(r<0||r>=ROWS) return C_MURO;
    if(c<0) c=COLS-1;
    if(c>=COLS) c=0;
    return g_mapa[r][c];
}

static bool Bloqueia_Pac(int c,int r){
    int t=Cel_Em(c,r);
    return (t==C_MURO || t==C_PORTA || t==C_CASA);
}

static bool Bloqueia_Fant(int c,int r,int estado){
    int t=Cel_Em(c,r);
    if(t==C_MURO) return true;
    if((t==C_PORTA||t==C_CASA) &&
       estado!=FE_VOLTA && estado!=FE_CASA && estado!=FE_SAINDO) return true;
    return false;
}

/* ============================================================================
   [10] DETECCAO DE GEOMETRIA
============================================================================ */

static void Detectar_Geometria(void){
    casa_c0=COLS; casa_c1=-1; casa_r0=ROWS; casa_r1=-1;
    porta_c=13; porta_r=11;

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            if(g_mapa[r][c]==C_CASA){
                if(c<casa_c0) casa_c0=c;
                if(c>casa_c1) casa_c1=c;
                if(r<casa_r0) casa_r0=r;
                if(r>casa_r1) casa_r1=r;
            }
            if(g_mapa[r][c]==C_PORTA){
                porta_c=c; porta_r=r;
            }
        }

    if(casa_c1<0){
        casa_c0=11; casa_c1=16; casa_r0=13; casa_r1=15;
    }

    {
        int soma=0,n=0,minr=ROWS;
        for(int r=0;r<ROWS;r++)
            for(int c=0;c<COLS;c++)
                if(g_mapa[r][c]==C_PORTA){
                    soma+=c; n++;
                    if(r<minr) minr=r;
                }
        /* [1] Div_Int protege a media das colunas da porta */
        if(n>0){ porta_c=Div_Int(soma,n,13); porta_r=minr; }
    }

    blinky_out_c=porta_c;
    blinky_out_r=porta_r-2;
    if(blinky_out_r<1) blinky_out_r=1;

    while(blinky_out_r>1 && g_mapa[blinky_out_r][blinky_out_c]==C_MURO)
        blinky_out_r--;
    if(g_mapa[blinky_out_r][blinky_out_c]==C_MURO){
        for(int r=porta_r-1;r>0;r--){
            if(g_mapa[r][porta_c]!=C_MURO &&
               g_mapa[r][porta_c]!=C_CASA &&
               g_mapa[r][porta_c]!=C_PORTA){
                blinky_out_r=r; break;
            }
        }
    }

    int meio=(casa_c0+casa_c1)/2;
    int rm=(casa_r0+casa_r1)/2;
    fant_spawn_c[F_BLINKY]=blinky_out_c;
    fant_spawn_r[F_BLINKY]=blinky_out_r;
    fant_spawn_c[F_PINKY]=meio;
    fant_spawn_r[F_PINKY]=rm;
    fant_spawn_c[F_INKY]=casa_c0+1;
    fant_spawn_r[F_INKY]=rm;
    fant_spawn_c[F_CLYDE]=casa_c1-1;
    fant_spawn_r[F_CLYDE]=rm;

    pac_spawn_c=meio;
    pac_spawn_r=ROWS-4;
    for(int r=ROWS-3;r>casa_r1;r--){
        if(g_mapa[r][meio]!=C_MURO && g_mapa[r][meio]!=C_CASA &&
           g_mapa[r][meio]!=C_PORTA){
            pac_spawn_r=r; break;
        }
    }

    fant_canto_x[F_BLINKY]=COLS-2; fant_canto_y[F_BLINKY]=1;
    fant_canto_x[F_PINKY]=1;       fant_canto_y[F_PINKY]=1;
    fant_canto_x[F_INKY]=COLS-2;   fant_canto_y[F_INKY]=ROWS-2;
    fant_canto_x[F_CLYDE]=1;       fant_canto_y[F_CLYDE]=ROWS-2;
}

/* ============================================================================
   [11] VALIDACAO DE CONECTIVIDADE
============================================================================ */

static void Flood_Fill(int c0,int r0){
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            g_alcance[r][c]=0;

    if(Bloqueia_Pac(c0,r0)) return;

    static int fila[BFS_MAX];
    int head=0,tail=0;
    fila[tail++]=r0*COLS+c0;
    g_alcance[r0][c0]=1;

    int dx[]={1,-1,0,0};
    int dy[]={0,0,1,-1};

    while(head<tail){
        int cur=fila[head++];
        int cc=cur%COLS, rr=cur/COLS;
        for(int d=0;d<4;d++){
            int nc=cc+dx[d], nr=rr+dy[d];
            if(nr<0||nr>=ROWS) continue;
            if(nc<0) nc=COLS-1;
            if(nc>=COLS) nc=0;
            if(g_alcance[nr][nc]) continue;
            if(Bloqueia_Pac(nc,nr)) continue;
            g_alcance[nr][nc]=1;
            if(tail<BFS_MAX) fila[tail++]=nr*COLS+nc;
        }
    }
}

static int Pastilhas_Isoladas(void){
    int n=0;
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            int t=g_mapa[r][c];
            if((t==C_PASTILHA||t==C_PILULA) && !g_alcance[r][c]) n++;
        }
    return n;
}

static bool Abrir_Passagem(void){
    int melhor_c=-1, melhor_r=-1, melhor_pts=-1;
    int dx[]={1,-1,0,0};
    int dy[]={0,0,1,-1};

    for(int r=1;r<ROWS-1;r++)
        for(int c=1;c<COLS-1;c++){
            if(g_mapa[r][c]!=C_MURO) continue;

            int alc=0, iso=0;
            for(int d=0;d<4;d++){
                int nc=c+dx[d], nr=r+dy[d];
                if(nr<0||nr>=ROWS||nc<0||nc>=COLS) continue;
                if(g_mapa[nr][nc]==C_MURO) continue;
                if(g_alcance[nr][nc]) alc++;
                else iso++;
            }
            if(alc>0 && iso>0){
                int pts=alc*10+iso;
                if(pts>melhor_pts){ melhor_pts=pts; melhor_c=c; melhor_r=r; }
            }
        }

    if(melhor_c<0) return false;
    g_mapa[melhor_r][melhor_c]=C_VAZIO;
    return true;
}

static void Garantir_Saida_Casa(void){
    int r=porta_r-1;
    while(r>0 && g_mapa[r][porta_c]==C_MURO){
        g_mapa[r][porta_c]=C_VAZIO;
        r--;
    }
}

static void Validar_Labirinto(void){
    if(Bloqueia_Pac(pac_spawn_c,pac_spawn_r)){
        bool achou=false;
        for(int r=ROWS-2;r>0 && !achou;r--)
            for(int c=1;c<COLS-1;c++)
                if(!Bloqueia_Pac(c,r)){
                    pac_spawn_c=c; pac_spawn_r=r;
                    achou=true; break;
                }
    }

    Garantir_Saida_Casa();

    for(int tentativa=0;tentativa<160;tentativa++){
        Flood_Fill(pac_spawn_c,pac_spawn_r);
        if(Pastilhas_Isoladas()==0) break;
        if(!Abrir_Passagem()) break;
    }

    if(Bloqueia_Pac(blinky_out_c,blinky_out_r) ||
       !g_alcance[blinky_out_r][blinky_out_c]){
        bool achou=false;
        for(int r=1;r<ROWS-1 && !achou;r++)
            for(int c=1;c<COLS-1;c++)
                if(!Bloqueia_Pac(c,r) && g_alcance[r][c]){
                    blinky_out_c=c; blinky_out_r=r;
                    fant_spawn_c[F_BLINKY]=c;
                    fant_spawn_r[F_BLINKY]=r;
                    achou=true; break;
                }
    }
}

/* ---------------------------------------------------------------------------
   [2] MONTAR LABIRINTO com fallback
   
   Se o layout nao produzir pastilhas, remonta com o classico. Se
   mesmo assim ficar 0, marca 1 para nenhuma divisao rebentar e o
   jogador ve a fase concluida em vez de crash.
--------------------------------------------------------------------------- */
static void Montar_Labirinto(int f){
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;

    for(int passe=0;passe<2;passe++){
        const char** lay = (passe==0) ? g_labs[f-1].linhas
                                      : g_labs[0].linhas;
        pastilhas_rest=0;

        for(int r=0;r<ROWS;r++){
            const char* linha=lay[r];
            if(!linha) continue;
            for(int c=0;c<COLS;c++){
                char ch=linha[c];
                if(!ch) ch=' ';
                switch(ch){
                    case '#': g_mapa[r][c]=C_MURO;     break;
                    case '.': g_mapa[r][c]=C_PASTILHA; pastilhas_rest++; break;
                    case 'o': g_mapa[r][c]=C_PILULA;   pastilhas_rest++; break;
                    case '-': g_mapa[r][c]=C_PORTA;    break;
                    case 'H': g_mapa[r][c]=C_CASA;     break;
                    case 'T': g_mapa[r][c]=C_TUNEL;    break;
                    default:  g_mapa[r][c]=C_VAZIO;    break;
                }
            }
        }
        if(pastilhas_rest>0) break;
    }

    /* [2] ultimo recurso: nunca deixar 0 */
    if(pastilhas_rest<=0) pastilhas_rest=1;
    total_pastilhas=pastilhas_rest;

    Detectar_Geometria();
    Validar_Labirinto();
}

/* ============================================================================
   [12] BFS PARA O RETORNO DOS OLHOS
============================================================================ */

static inline int IDX(int c,int r){ return r*COLS+c; }

static bool BFS_Casa(int c0,int r0,int* out_c,int* out_r){
    int n=ROWS*COLS;
    for(int i=0;i<n;i++){ bfs_pai[i]=-1; bfs_dist[i]=-1; }

    int ini=IDX(c0,r0);
    int head=0,tail=0;
    bfs_fila[tail++]=ini;
    bfs_dist[ini]=0;

    int achou=-1;
    int dx[]={0,-1,0,1};
    int dy[]={-1,0,1,0};

    while(head<tail && tail<BFS_MAX){
        int cur=bfs_fila[head++];
        int cc=cur%COLS, rr=cur/COLS;

        if(Cel_Em(cc,rr)==C_CASA && cur!=ini){ achou=cur; break; }

        for(int d=0;d<4;d++){
            int nc=cc+dx[d], nr=rr+dy[d];
            if(nr<0||nr>=ROWS) continue;
            if(nc<0) nc=COLS-1;
            if(nc>=COLS) nc=0;
            int ni=IDX(nc,nr);
            if(bfs_dist[ni]>=0) continue;
            if(Bloqueia_Fant(nc,nr,FE_VOLTA)) continue;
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
   [13] AMBIENTE
============================================================================ */

static void Init_Ambiente(void){
    const Labirinto* L=Lab_Actual();
    g_n_amb=0;
    if(L->amb_tipo==AMB_NADA) return;

    int n;
    switch(L->amb_tipo){
        case AMB_FOLHAS:  n=22; break;
        case AMB_AREIA:   n=40; break;
        case AMB_CHUVA:   n=MAX_AMB; break;
        case AMB_NEVE:    n=48; break;
        case AMB_POEIRA:  n=30; break;
        case AMB_GAIVOTA: n=5;  break;
        case AMB_BRASA:   n=34; break;
        default:          n=18; break;
    }
    if(n>MAX_AMB) n=MAX_AMB;
    g_n_amb=n;

    for(int i=0;i<n;i++){
        g_amb[i].x=GX+frand()*GW;
        g_amb[i].y=GY+frand()*GH;
        g_amb[i].fase=rand_int(240);
        g_amb[i].cor=L->amb_cor;

        switch(L->amb_tipo){
            case AMB_FOLHAS:
                g_amb[i].vx=(frand()-0.5f)*0.7f;
                g_amb[i].vy=0.30f+frand()*0.45f;
                g_amb[i].tam=2+rand_int(2);
                break;
            case AMB_AREIA:
                g_amb[i].vx=-0.8f-frand()*1.4f;
                g_amb[i].vy=0.12f+frand()*0.30f;
                g_amb[i].tam=1+rand_int(2);
                break;
            case AMB_CHUVA:
                g_amb[i].vx=-1.0f-frand()*0.8f;
                g_amb[i].vy=5.5f+frand()*3.5f;
                g_amb[i].tam=5+rand_int(6);
                break;
            case AMB_NEVE:
                g_amb[i].vx=(frand()-0.5f)*0.45f;
                g_amb[i].vy=0.35f+frand()*0.80f;
                g_amb[i].tam=1+rand_int(3);
                break;
            case AMB_POEIRA:
                g_amb[i].vx=-0.35f-frand()*0.8f;
                g_amb[i].vy=(frand()-0.5f)*0.22f;
                g_amb[i].tam=1+rand_int(2);
                break;
            case AMB_GAIVOTA:
                g_amb[i].vx=(frand()<0.5f?-1.0f:1.0f)*(0.30f+frand()*0.45f);
                g_amb[i].vy=0;
                g_amb[i].tam=4+rand_int(4);
                g_amb[i].y=GY+8+frand()*60.0f;
                break;
            case AMB_BRASA:
                g_amb[i].vx=(frand()-0.5f)*0.6f;
                g_amb[i].vy=-0.45f-frand()*1.0f;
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
    const Labirinto* L=Lab_Actual();
    if(L->amb_tipo==AMB_NADA) return;

    for(int i=0;i<g_n_amb;i++){
        Ambiental* a=&g_amb[i];
        a->fase++;
        if(a->fase>=240) a->fase=0;

        switch(L->amb_tipo){
            case AMB_FOLHAS:
                a->x += a->vx + msin((float)a->fase*0.05f)*0.45f;
                a->y += a->vy;
                if(a->y>GY+GH){ a->y=GY-4.0f; a->x=GX+frand()*GW; }
                break;
            case AMB_AREIA:
            case AMB_POEIRA:
                a->x += a->vx; a->y += a->vy;
                if(a->x<GX-6.0f){ a->x=GX+GW+4.0f; a->y=GY+frand()*GH; }
                if(a->y<GY) a->y=GY+GH;
                if(a->y>GY+GH) a->y=GY;
                break;
            case AMB_CHUVA:
                a->x += a->vx; a->y += a->vy;
                if(a->y>GY+GH){ a->y=GY-10.0f; a->x=GX+frand()*(GW+80)-20.0f; }
                if(a->x<GX-30.0f) a->x=GX+GW+20.0f;
                break;
            case AMB_NEVE:
                a->x += a->vx + msin((float)a->fase*0.03f)*0.30f;
                a->y += a->vy;
                if(a->y>GY+GH){ a->y=GY-3.0f; a->x=GX+frand()*GW; }
                break;
            case AMB_GAIVOTA:
                a->x += a->vx;
                a->y += msin((float)a->fase*0.02f)*0.18f;
                if(a->x<GX-30.0f) a->x=GX+GW+20.0f;
                if(a->x>GX+GW+30.0f) a->x=GX-20.0f;
                if(a->y<GY+6.0f) a->y=GY+6.0f;
                if(a->y>GY+80.0f) a->y=GY+80.0f;
                break;
            case AMB_BRASA:
                a->x += a->vx + msin((float)a->fase*0.06f)*0.28f;
                a->y += a->vy;
                if(a->y<GY-4.0f){ a->y=GY+GH+4.0f; a->x=GX+frand()*GW; }
                break;
            default:
                a->y += a->vy;
                if(a->y>GY+GH) a->y=GY;
                break;
        }
    }
}

static void Render_Ambiente(void){
    const Labirinto* L=Lab_Actual();
    if(L->amb_tipo==AMB_NADA) return;

    for(int i=0;i<g_n_amb;i++){
        Ambiental* a=&g_amb[i];
        int px=(int)a->x, py=(int)a->y;

        switch(L->amb_tipo){
            case AMB_FOLHAS:
                ArenaRect(px,py,a->tam,a->tam,a->cor);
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
                int pulso=Div_Int(a->fase,6,0)%3;
                uint32_t bc=(pulso==0)?0xFFE090:(pulso==1)?0xFF9040:0xE05020;
                ArenaRect(px,py,a->tam,a->tam,bc);
                break;}
            default: break;
        }
    }
}

/* ============================================================================
   [14] POSICIONAMENTO
============================================================================ */

static float Cel_X(int c){ return (float)(c*TILE); }
static float Cel_Y(int r){ return (float)(r*TILE); }
static int De_X(float x){ return (int)((x+TILE*0.5f)/TILE); }
static int De_Y(float y){ return (int)((y+TILE*0.5f)/TILE); }

static void Posicionar_Pac(void){
    p_x=Cel_X(pac_spawn_c);
    p_y=Cel_Y(pac_spawn_r);
    p_dir_x=-1; p_dir_y=0;
    p_quer_x=-1; p_quer_y=0;
    p_anim=0;
    p_parado=false;
}

static void Posicionar_Fantasmas(void){
    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];
        f->dir_x=0; f->dir_y=-1;
        f->estado=FE_NORMAL;
        f->solto=0;
        f->bfs_idade=99;
        f->regen=0;
        f->comido=false;
        f->vel=VEL_FANT_BASE + (float)(fase-1)*0.07f;
        if(f->vel>VEL_FANT_MAX) f->vel=VEL_FANT_MAX;

        f->x=Cel_X(fant_spawn_c[i]);
        f->y=Cel_Y(fant_spawn_r[i]);

        if(i==F_BLINKY){
            f->solto=1;
            f->espera=0;
            f->dir_x=-1; f->dir_y=0;
        } else {
            f->estado=FE_CASA;
            f->espera = (i==F_PINKY)?70:((i==F_INKY)?220:400);
            f->espera -= (fase-1)*18;
            if(f->espera<12) f->espera=12;
        }
    }
}

static void Limpar_Entidades(void){
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;
    fruta_ativa=false;
    fruta_timer=0;
}

static void Escolher_Ponto_Fruta(void){
    int meio=(casa_c0+casa_c1)/2;
    for(int r=casa_r1+2;r<ROWS-1;r++){
        for(int dc=0;dc<6;dc++){
            for(int s=0;s<2;s++){
                int c=meio+(s?-dc:dc);
                if(c<1||c>=COLS-1) continue;
                int t=g_mapa[r][c];
                if((t==C_VAZIO||t==C_PASTILHA) && g_alcance[r][c]){
                    fruta_gx=c; fruta_gy=r;
                    return;
                }
            }
        }
    }
    for(int r=1;r<ROWS-1;r++)
        for(int c=1;c<COLS-1;c++)
            if(g_alcance[r][c] && !Bloqueia_Pac(c,r)){
                fruta_gx=c; fruta_gy=r;
                return;
            }
    fruta_gx=pac_spawn_c; fruta_gy=pac_spawn_r;
}

static void Iniciar_Contagem(void){
    countdown=COUNT_FRAMES;
    count_num=3;
    count_vai_timer=0;
    Tocar(S_BIP,2);
}

/* ============================================================================
   [15] FASE E JOGO
============================================================================ */

static void Nova_Fase(int f){
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;
    fase=f;

    Montar_Labirinto(f);
    Limpar_Entidades();
    Escolher_Ponto_Fruta();
    Posicionar_Pac();
    Posicionar_Fantasmas();
    Init_Ambiente();

    p_vel = VEL_PAC_BASE + (float)(f-1)*0.085f;
    if(p_vel>VEL_PAC_MAX) p_vel=VEL_PAC_MAX;

    medo_total = 440 - (f-1)*42;
    if(medo_total<150) medo_total=150;
    medo_timer=0;
    combo_fantasma=0;

    modo_fase=0;
    modo_dispersao=true;
    modo_timer = g_labs[f-1].ciclos_curtos ? 480 : 420;

    frutas_comidas=0;
    morte_timer=0;
    fase_limpa=false;
    esperando=false;

    Iniciar_Contagem();

    char m[80];
    s_copy(m,sizeof(m),"FASE ");
    num_cat(m,sizeof(m),f);
    s_cat(m,sizeof(m)," - ");
    s_cat(m,sizeof(m),g_labs[f-1].tema);
    Msg(m);
}

static void Novo_Jogo(void){
    vidas=3; score=0; combo_max=0;
    game_over=false; pausado=false;
    shake=0; flash=0; msg_timer=0;
    Nova_Fase(1);
    esperando=true;
    countdown=0; count_num=0; count_vai_timer=0;
    Msg("ESPACO PARA COMECAR");
}

static void Perder_Vida(void){
    if(morte_timer>0) return;
    vidas--;
    shake=16; flash=10;
    morte_timer=MORTE_FRAMES;
    Spawn_Parts(MX+p_x+TILE*0.5f, MY+p_y+TILE*0.5f, 0xFFE000, 24);
    Tocar(S_MORTE,2);
    medo_timer=0;
    combo_fantasma=0;
}

static void Apos_Morte(void){
    if(vidas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
        return;
    }
    Posicionar_Pac();
    Posicionar_Fantasmas();
    Iniciar_Contagem();
    modo_dispersao=true;
    modo_timer=420;
    Msg("VIDA PERDIDA");
}

/* ============================================================================
   [16] MOVIMENTO DO PAC-MAN
============================================================================ */

static bool Pac_Livre(float nx,float ny){
    const int M=3;
    int x0=(int)(nx+M)/TILE;
    int x1=(int)(nx+TILE-1-M)/TILE;
    int y0=(int)(ny+M)/TILE;
    int y1=(int)(ny+TILE-1-M)/TILE;
    for(int r=y0;r<=y1;r++)
        for(int c=x0;c<=x1;c++)
            if(Bloqueia_Pac(c,r)) return false;
    return true;
}

static void Wrap_Pac(void){
    if(p_x < -TILE*0.5f)          p_x=(float)(MW)-TILE*0.5f;
    else if(p_x > MW-TILE*0.5f)   p_x=-TILE*0.5f;
}

static void Mover_Pac(void){
    int cc=De_X(p_x), cr=De_Y(p_y);
    float cx=Cel_X(cc), cy=Cel_Y(cr);
    float dx_centro=fabsf_(p_x-cx);
    float dy_centro=fabsf_(p_y-cy);

    if(p_quer_x!=p_dir_x || p_quer_y!=p_dir_y){
        if(p_quer_x==-p_dir_x && p_quer_y==-p_dir_y &&
           (p_dir_x!=0||p_dir_y!=0)){
            p_dir_x=p_quer_x; p_dir_y=p_quer_y;
        }
        else if(p_quer_x!=0 && dy_centro<TOL_CURVA &&
                !Bloqueia_Pac(cc+p_quer_x,cr)){
            p_y=cy;
            p_dir_x=p_quer_x; p_dir_y=0;
        }
        else if(p_quer_y!=0 && dx_centro<TOL_CURVA &&
                !Bloqueia_Pac(cc,cr+p_quer_y)){
            p_x=cx;
            p_dir_x=0; p_dir_y=p_quer_y;
        }
    }

    if(p_dir_x==0 && p_dir_y==0){ p_parado=true; return; }

    float passo=p_vel;
    if(Cel_Em(cc,cr)==C_TUNEL) passo*=VEL_TUNEL_MULT;

    float nx=p_x+p_dir_x*passo;
    float ny=p_y+p_dir_y*passo;

    if(Pac_Livre(nx,ny)){
        p_x=nx; p_y=ny;
        p_parado=false;
        p_anim++;
    } else {
        const float ASSIST=ASSIST_PAC;
        if(p_dir_x!=0){
            float alvo=Cel_X(cc);
            if(fabsf_(p_x-alvo)>0.6f){
                float ax=p_x+((alvo>p_x)?ASSIST:-ASSIST);
                if(Pac_Livre(ax,p_y)) p_x=ax;
            } else p_x=alvo;
        } else {
            float alvo=Cel_Y(cr);
            if(fabsf_(p_y-alvo)>0.6f){
                float ay=p_y+((alvo>p_y)?ASSIST:-ASSIST);
                if(Pac_Livre(p_x,ay)) p_y=ay;
            } else p_y=alvo;
        }
        p_parado=true;
    }

    Wrap_Pac();
}

/* ============================================================================
   [17] IA DOS FANTASMAS
============================================================================ */

static void Alvo_Fantasma(int i,int* tx,int* ty){
    Fantasma* f=&g_fant[i];
    int pc=De_X(p_x), pr=De_Y(p_y);

    if(f->estado==FE_VOLTA){
        *tx=(casa_c0+casa_c1)/2;
        *ty=(casa_r0+casa_r1)/2;
        return;
    }
    if(f->estado==FE_MEDO){
        *tx=rand_int(COLS); *ty=rand_int(ROWS);
        return;
    }
    if(modo_dispersao){
        *tx=fant_canto_x[i]; *ty=fant_canto_y[i];
        return;
    }

    switch(i){
        case F_BLINKY:
            *tx=pc; *ty=pr; break;
        case F_PINKY:
            *tx=pc+p_dir_x*4; *ty=pr+p_dir_y*4; break;
        case F_INKY:{
            int ax=pc+p_dir_x*2, ay=pr+p_dir_y*2;
            int bc=De_X(g_fant[F_BLINKY].x), br=De_Y(g_fant[F_BLINKY].y);
            *tx=ax+(ax-bc); *ty=ay+(ay-br);
            break;}
        default:{
            int ec=De_X(f->x), er=De_Y(f->y);
            int dist=iabs_(pc-ec)+iabs_(pr-er);
            if(dist>8){ *tx=pc; *ty=pr; }
            else { *tx=fant_canto_x[i]; *ty=fant_canto_y[i]; }
            break;}
    }
}

static void Guia_Olhos(Fantasma* f,int ec,int er){
    if(ec==porta_c && er<porta_r){
        if(!Bloqueia_Fant(ec,er+1,FE_VOLTA)){
            f->dir_x=0; f->dir_y=1; return;
        }
    }

    if(er<porta_r){
        int dx=(porta_c>ec)?1:((porta_c<ec)?-1:0);
        if(dx!=0 && !Bloqueia_Fant(ec+dx,er,FE_VOLTA)){
            f->dir_x=dx; f->dir_y=0; return;
        }
        if(!Bloqueia_Fant(ec,er+1,FE_VOLTA)){
            f->dir_x=0; f->dir_y=1; return;
        }
    }

    if(er>casa_r1){
        if(!Bloqueia_Fant(ec,er-1,FE_VOLTA)){
            f->dir_x=0; f->dir_y=-1; return;
        }
        int dx=(porta_c>ec)?1:((porta_c<ec)?-1:0);
        if(dx!=0 && !Bloqueia_Fant(ec+dx,er,FE_VOLTA)){
            f->dir_x=dx; f->dir_y=0; return;
        }
    }

    f->bfs_idade++;
    if(f->bfs_idade>=4){
        int sc,sr;
        if(BFS_Casa(ec,er,&sc,&sr)){
            f->alvo_c=sc; f->alvo_r=sr;
            f->bfs_idade=0;
        }
    }
    {
        int dx=f->alvo_c-ec, dy=f->alvo_r-er;
        if(dx>1)dx=1; if(dx<-1)dx=-1;
        if(dy>1)dy=1; if(dy<-1)dy=-1;
        if(iabs_(f->alvo_c-ec)>=iabs_(f->alvo_r-er)){
            if(dx!=0 && !Bloqueia_Fant(ec+dx,er,FE_VOLTA)){
                f->dir_x=dx; f->dir_y=0; return;
            }
            if(dy!=0 && !Bloqueia_Fant(ec,er+dy,FE_VOLTA)){
                f->dir_x=0; f->dir_y=dy; return;
            }
        } else {
            if(dy!=0 && !Bloqueia_Fant(ec,er+dy,FE_VOLTA)){
                f->dir_x=0; f->dir_y=dy; return;
            }
            if(dx!=0 && !Bloqueia_Fant(ec+dx,er,FE_VOLTA)){
                f->dir_x=dx; f->dir_y=0; return;
            }
        }
    }

    {
        static const int ddx[4]={0,-1,0,1};
        static const int ddy[4]={-1,0,1,0};
        for(int d=0;d<4;d++){
            if(!Bloqueia_Fant(ec+ddx[d],er+ddy[d],FE_VOLTA)){
                f->dir_x=ddx[d]; f->dir_y=ddy[d]; return;
            }
        }
    }
}

static void Escolher_Direcao(int i){
    Fantasma* f=&g_fant[i];
    int ec=De_X(f->x), er=De_Y(f->y);

    if(f->estado==FE_VOLTA){
        Guia_Olhos(f,ec,er);
        return;
    }

    int tx,ty;
    Alvo_Fantasma(i,&tx,&ty);

    static const int dx[4]={0,-1,0,1};
    static const int dy[4]={-1,0,1,0};

    int melhor=-1;
    int melhor_dist=0x7FFFFFFF;

    for(int d=0;d<4;d++){
        if(dx[d]==-f->dir_x && dy[d]==-f->dir_y &&
           (f->dir_x!=0||f->dir_y!=0)) continue;
        if(Bloqueia_Fant(ec+dx[d],er+dy[d],f->estado)) continue;

        int nc=ec+dx[d], nr=er+dy[d];
        if(nc<0) nc=COLS-1;
        if(nc>=COLS) nc=0;

        int dist=iabs_(tx-nc)+iabs_(ty-nr);
        if(dist<melhor_dist){ melhor_dist=dist; melhor=d; }
    }

    if(melhor<0){
        f->dir_x=-f->dir_x;
        f->dir_y=-f->dir_y;
        return;
    }
    f->dir_x=dx[melhor];
    f->dir_y=dy[melhor];
}

static bool Fant_Livre(float nx,float ny,int estado){
    const int M=3;
    int x0=(int)(nx+M)/TILE;
    int x1=(int)(nx+TILE-1-M)/TILE;
    int y0=(int)(ny+M)/TILE;
    int y1=(int)(ny+TILE-1-M)/TILE;
    for(int r=y0;r<=y1;r++)
        for(int c=x0;c<=x1;c++)
            if(Bloqueia_Fant(c,r,estado)) return false;
    return true;
}

static void Mover_Fantasmas(void){
    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];

        if(f->estado==FE_CASA){
            if(f->regen>0){
                f->regen--;
                if(f->regen==0) f->comido=false;
                continue;
            }
            if(f->espera>0){ f->espera--; continue; }
            f->estado=FE_SAINDO;
            f->dir_x=0; f->dir_y=-1;
            f->solto=1;
            f->bfs_idade=99;
            f->x=Cel_X(porta_c);
        }

        float passo;
        if(f->estado==FE_VOLTA)       passo=VEL_FANT_VOLTA;
        else if(f->estado==FE_SAINDO) passo=1.8f;
        else if(f->estado==FE_MEDO)   passo=VEL_FANT_MEDO;
        else                          passo=f->vel;

        int ec=De_X(f->x), er=De_Y(f->y);
        if(Cel_Em(ec,er)==C_TUNEL && f->estado!=FE_VOLTA)
            passo*=VEL_TUNEL_MULT;

        float cx=Cel_X(ec), cy=Cel_Y(er);
        bool no_centro=(fabsf_(f->x-cx)<passo*0.9f) &&
                       (fabsf_(f->y-cy)<passo*0.9f);

        if(no_centro){
            f->x=cx; f->y=cy;

            if(f->estado==FE_VOLTA &&
               er>=casa_r0 && er<=casa_r1 && ec>=casa_c0 && ec<=casa_c1){
                f->estado=FE_CASA;
                f->dir_x=0; f->dir_y=-1;
                f->regen=REGEN_FRAMES;
                f->comido=true;
                f->espera=24;
                Tocar(S_REGEN,1);
                continue;
            }

            if(f->estado==FE_SAINDO){
                if(er <= porta_r-1){
                    f->estado=(medo_timer>0)?FE_MEDO:FE_NORMAL;
                    f->bfs_idade=99;
                    f->dir_x = (rand_int(2)?1:-1);
                    f->dir_y = 0;
                    if(Bloqueia_Fant(ec+f->dir_x,er,f->estado)){
                        f->dir_x=-f->dir_x;
                        if(Bloqueia_Fant(ec+f->dir_x,er,f->estado)){
                            f->dir_x=0; f->dir_y=-1;
                        }
                    }
                } else {
                    f->dir_x=0; f->dir_y=-1;
                }
            }
            else {
                Escolher_Direcao(i);
            }
        }

        float nx=f->x+f->dir_x*passo;
        float ny=f->y+f->dir_y*passo;

        if(Fant_Livre(nx,ny,f->estado)){
            f->x=nx; f->y=ny;
        } else {
            f->x=cx; f->y=cy;
            Escolher_Direcao(i);
        }

        if(f->x < -TILE*0.5f)        f->x=(float)(MW)-TILE*0.5f;
        else if(f->x > MW-TILE*0.5f) f->x=-TILE*0.5f;
    }
}

/* ============================================================================
   [18] CONSUMO E COLISOES
============================================================================ */

static void Ativar_Medo(void){
    medo_timer=medo_total;
    combo_fantasma=0;
    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];
        if(f->estado==FE_NORMAL){
            f->estado=FE_MEDO;
            f->dir_x=-f->dir_x;
            f->dir_y=-f->dir_y;
        }
    }
    Tocar(S_PILULA,1);
    Msg("PODER!");
}

static void Comer_Fantasma(int i){
    Fantasma* f=&g_fant[i];
    combo_fantasma++;
    if(combo_fantasma>4) combo_fantasma=4;
    if(combo_fantasma>combo_max) combo_max=combo_fantasma;

    int pts=200<<(combo_fantasma-1);
    score+=pts;

    f->estado=FE_VOLTA;
    f->solto=1;
    f->bfs_idade=99;
    f->comido=true;
    f->alvo_c=(casa_c0+casa_c1)/2;
    f->alvo_r=(casa_r0+casa_r1)/2;

    Spawn_Parts(MX+f->x+TILE*0.5f, MY+f->y+TILE*0.5f, fant_cor[i], 16);
    Tocar(S_FANTASMA,2);
    if(combo_fantasma>1) Tocar(S_COMBO,1);

    char m[64];
    s_copy(m,sizeof(m),fant_nome[i]);
    s_cat(m,sizeof(m)," +");
    num_cat(m,sizeof(m),pts);
    Msg(m);

    if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
}

static void Consumir_Celula(void){
    int cc=De_X(p_x), cr=De_Y(p_y);
    if(cc<0||cc>=COLS||cr<0||cr>=ROWS) return;

    int t=g_mapa[cr][cc];
    if(t==C_PASTILHA){
        g_mapa[cr][cc]=C_VAZIO;
        pastilhas_rest--;
        score+=10;
        Tocar(S_COME,0);
    } else if(t==C_PILULA){
        g_mapa[cr][cc]=C_VAZIO;
        pastilhas_rest--;
        score+=50;
        Ativar_Medo();
        Spawn_Parts(MX+cc*TILE+TILE*0.5f, MY+cr*TILE+TILE*0.5f, 0xFFFFFF, 8);
    }

    /* [1] marcos calculados com guarda: total nunca e 0 mas fica explicito */
    if(total_pastilhas>0){
        int comidas=total_pastilhas-pastilhas_rest;
        int marco1=Div_Int(total_pastilhas,4,1);
        int marco2=Div_Int(total_pastilhas*2,3,1);
        if(!fruta_ativa && frutas_comidas<2 &&
           (comidas==marco1 || comidas==marco2)){
            fruta_ativa=true;
            fruta_timer=560;
            fruta_tipo=fase-1;
            if(fruta_tipo<0) fruta_tipo=0;
            if(fruta_tipo>7) fruta_tipo=7;
        }
    }

    if(fruta_ativa && cc==fruta_gx && cr==fruta_gy){
        static const int pts_fruta[8]={100,300,500,700,1000,2000,3000,5000};
        fruta_ativa=false;
        frutas_comidas++;
        int ft=fruta_tipo;
        if(ft<0) ft=0; if(ft>7) ft=7;
        int pts=pts_fruta[ft];
        score+=pts;
        Tocar(S_FRUTA,1);
        Spawn_Parts(MX+fruta_gx*TILE+TILE*0.5f, MY+fruta_gy*TILE+TILE*0.5f,
                    0xFF4060, 14);
        char m[64];
        s_copy(m,sizeof(m),"FRUTA +");
        num_cat(m,sizeof(m),pts);
        Msg(m);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    }

    if(pastilhas_rest<=0){
        fase_limpa=true;
        score+=500+vidas*250;
        Tocar(S_FASE,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
        Msg("FASE CONCLUIDA!");
    }
}

static void Checar_Colisao_Fantasmas(void){
    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];
        if(f->estado==FE_VOLTA || f->estado==FE_CASA || f->estado==FE_SAINDO) continue;
        float ddx=f->x-p_x, ddy=f->y-p_y;
        if(fabsf_(ddx)<TILE*0.62f && fabsf_(ddy)<TILE*0.62f){
            if(f->estado==FE_MEDO) Comer_Fantasma(i);
            else { Perder_Vida(); return; }
        }
    }
}

/* ============================================================================
   [19] UPDATE
============================================================================ */

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.16f; p->dx*=0.98f;
        p->vida--;
    }
}

static void Update_Modo(void){
    if(medo_timer>0) return;

    modo_timer--;
    if(modo_timer>0) return;

    modo_fase++;
    modo_dispersao=!modo_dispersao;

    int idx=fase-1;
    if(idx<0) idx=0; if(idx>=N_FASES) idx=N_FASES-1;
    int curto = g_labs[idx].ciclos_curtos;
    if(modo_dispersao) modo_timer = (modo_fase<4) ? (curto?480:420) : (curto?360:300);
    else               modo_timer = (modo_fase<4) ? (curto?900:1200) : (curto?1400:1800);

    for(int i=0;i<N_FANT;i++){
        Fantasma* f=&g_fant[i];
        if(f->estado==FE_NORMAL){
            f->dir_x=-f->dir_x;
            f->dir_y=-f->dir_y;
        }
    }
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    if(count_vai_timer>0) count_vai_timer--;
    Update_Parts();
    Update_Ambiente();

    if(game_over||esperando||pausado||fase_limpa) return;

    if(morte_timer>0){
        morte_timer--;
        if(morte_timer==0) Apos_Morte();
        return;
    }

    if(countdown>0){
        countdown--;
        if(countdown==0){
            count_num--;
            if(count_num>0){ countdown=COUNT_FRAMES; Tocar(S_BIP,2); }
            else { count_vai_timer=36; Tocar(S_PRONTO,2); Msg("VAI!"); }
        }
        return;
    }

    if(medo_timer>0){
        medo_timer--;
        if(medo_timer==0){
            for(int i=0;i<N_FANT;i++)
                if(g_fant[i].estado==FE_MEDO) g_fant[i].estado=FE_NORMAL;
            combo_fantasma=0;
        }
    }

    if(fruta_ativa){
        fruta_timer--;
        if(fruta_timer<=0) fruta_ativa=false;
    }

    Update_Modo();
    Mover_Pac();
    Consumir_Celula();
    if(fase_limpa) return;
    Mover_Fantasmas();
    Checar_Colisao_Fantasmas();
}

/* ============================================================================
   [20] RENDER — SPRITES
============================================================================ */

static void Draw_Pac(int px,int py){
    int fb = p_parado ? 1 : Div_Int(p_anim,3,0)%4;
    int abertura=(fb==0)?0:((fb==2)?5:3);

    uint32_t cor=0xFFE000;
    uint32_t esc=Shade(cor,-45);

    graphics_fill_rect(px+5, py+2, 10, 16, cor);
    graphics_fill_rect(px+3, py+4, 14, 12, cor);
    graphics_fill_rect(px+2, py+6, 16, 8,  cor);
    graphics_fill_rect(px+6, py+1, 8,  2,  cor);
    graphics_fill_rect(px+6, py+17,8,  2,  cor);
    graphics_fill_rect(px+6, py+3, 6, 2, Shade(cor,45));

    if(abertura>0){
        uint32_t fundo=Lab_Actual()->chao;
        if(p_dir_x>0){
            for(int k=0;k<abertura;k++)
                graphics_fill_rect(px+10+k, py+9-k, 9-k, 1+k*2, fundo);
        } else if(p_dir_x<0){
            for(int k=0;k<abertura;k++)
                graphics_fill_rect(px+1+k, py+9-k, 9-k, 1+k*2, fundo);
        } else if(p_dir_y<0){
            for(int k=0;k<abertura;k++)
                graphics_fill_rect(px+9-k, py+1+k, 1+k*2, 9-k, fundo);
        } else {
            for(int k=0;k<abertura;k++)
                graphics_fill_rect(px+9-k, py+10+k, 1+k*2, 9-k, fundo);
        }
    }

    int ox=(p_dir_x<0)?px+5:px+11;
    int oy=(p_dir_y<0)?py+4:py+5;
    graphics_fill_rect(ox,oy,3,3,esc);
}

static void Draw_Fantasma(int px,int py,int i){
    Fantasma* f=&g_fant[i];
    uint32_t c;

    if(f->estado==FE_VOLTA){
        uint32_t tr=Mistura(fant_cor[i], Lab_Actual()->chao, 70);
        int tx=px+8-f->dir_x*4, ty=py+9-f->dir_y*4;
        graphics_fill_rect(tx,ty,4,3,tr);
        graphics_fill_rect(px+4, py+7, 5, 6, 0xFFFFFF);
        graphics_fill_rect(px+11,py+7, 5, 6, 0xFFFFFF);
        int ex=f->dir_x, ey=f->dir_y;
        graphics_fill_rect(px+5+ex, py+9+ey, 3, 3, 0x2040C0);
        graphics_fill_rect(px+12+ex,py+9+ey, 3, 3, 0x2040C0);
        return;
    }

    if(f->estado==FE_MEDO){
        bool piscando=(medo_timer<MEDO_PISCA)&&(Div_Int(tick,6,0)%2==0);
        c=piscando?0xFFFFFF:0x2040E0;
    } else c=fant_cor[i];

    int bal=Div_Int(tick,7,0)%2;

    int corpo_alt = 19;
    int yo = 0;
    if(f->estado==FE_CASA && f->comido && f->regen>0){
        /* [1] REGEN_FRAMES e constante >0, mas usar helper por clareza */
        float prog = 1.0f - Div_Float((float)f->regen,(float)REGEN_FRAMES,0.0f);
        corpo_alt = (int)(19.0f*prog);
        if(corpo_alt<2) corpo_alt=2;
        yo = 19-corpo_alt;
        if(Div_Int(tick,3,0)%2==0) c=Shade(c,50);
    }

    if(corpo_alt>10){
        graphics_fill_rect(px+6, py+1+yo, 8, 3, c);
        graphics_fill_rect(px+4, py+3+yo, 12, 4, c);
        graphics_fill_rect(px+4, py+3+yo, 12, 2, Shade(c,45));
    }
    graphics_fill_rect(px+2, py+6+yo, 16, corpo_alt-6>0?corpo_alt-6:2, c);

    if(corpo_alt>=18){
        for(int k=0;k<4;k++){
            int yy=py+16+(((k+bal)%2)?1:0);
            graphics_fill_rect(px+2+k*4, yy, 4, 3, c);
        }
    }

    if(corpo_alt>12){
        if(f->estado==FE_MEDO){
            uint32_t traco=(medo_timer<MEDO_PISCA&&Div_Int(tick,6,0)%2==0)
                           ?0xE03030:0xFFFFFF;
            graphics_fill_rect(px+5, py+7+yo, 3, 3, traco);
            graphics_fill_rect(px+12,py+7+yo, 3, 3, traco);
            for(int k=0;k<4;k++)
                graphics_fill_rect(px+4+k*3, py+12+yo+((k%2)?0:1), 2, 1, traco);
        } else {
            graphics_fill_rect(px+4, py+6+yo, 5, 6, 0xFFFFFF);
            graphics_fill_rect(px+11,py+6+yo, 5, 6, 0xFFFFFF);
            int ex=f->dir_x, ey=f->dir_y;
            graphics_fill_rect(px+5+ex, py+8+yo+ey, 3, 3, 0x2040C0);
            graphics_fill_rect(px+12+ex,py+8+yo+ey, 3, 3, 0x2040C0);
        }
    }
}

static void Draw_Fruta(int px,int py,int tipo){
    static const uint32_t cores[8]={
        0xE02040, 0xFF4080, 0xFF9020, 0xE04020,
        0x40C040, 0x4080E0, 0xFFD020, 0xFFE060
    };
    if(tipo<0) tipo=0; if(tipo>7) tipo=7;
    uint32_t c=cores[tipo];
    graphics_fill_rect(px+5,py+7,10,9,c);
    graphics_fill_rect(px+4,py+9,12,5,c);
    graphics_fill_rect(px+6,py+8,4,2,Shade(c,60));
    graphics_fill_rect(px+9,py+3,2,5,0x40A040);
    graphics_fill_rect(px+11,py+3,4,2,0x60C060);
}

static void Draw_Muro(int px,int py,const Labirinto* L){
    uint32_t cm=L->cor_muro;

    switch(L->muro_estilo){

    case 0:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
        graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,55));
        graphics_fill_rect(px+1,py+1,2,TILE-2,Shade(cm,30));
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-55));
        graphics_fill_rect(px+TILE-3,py+1,2,TILE-2,Shade(cm,-35));
        graphics_fill_rect(px+4,py+4,TILE-8,TILE-8,Shade(cm,-25));
        break;

    case 1:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
        for(int k=0;k<3;k++){
            int yy=py+2+k*6;
            graphics_fill_rect(px+2,yy,TILE-4,3,Shade(cm,(k%2)?14:-14));
        }
        graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,50));
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-50));
        graphics_fill_rect(px+5,py+8,4,1,Shade(cm,-30));
        break;

    case 2:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
        graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,45));
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-45));
        graphics_fill_rect(px+1,py+9,TILE-2,1,Shade(cm,-35));
        graphics_fill_rect(px+9,py+2,1,7,Shade(cm,-35));
        graphics_fill_rect(px+5,py+11,1,6,Shade(cm,-35));
        graphics_fill_rect(px+3,py+3,5,1,Shade(cm,65));
        break;

    case 3:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
        for(int k=0;k<TILE-2;k+=3)
            graphics_fill_rect(px+1+k,py+1+k,2,2,
                               Mistura(Shade(cm,55),cm,Div_Int(k*100,TILE,0)));
        graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,65));
        graphics_fill_rect(px+1,py+1,2,TILE-2,Mistura(Shade(cm,45),cm,30));
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-40));
        graphics_fill_rect(px+5,py+4,4,1,0xFFFFFF);
        graphics_fill_rect(px+11,py+11,3,1,Shade(cm,75));
        break;

    case 4:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
        graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,45));
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-45));
        graphics_fill_rect(px+3,py+5,9,1,Shade(cm,28));
        graphics_fill_rect(px+11,py+6,1,5,Shade(cm,28));
        graphics_fill_rect(px+7,py+12,8,1,Shade(cm,-28));
        graphics_fill_rect(px+5,py+9,2,2,Shade(cm,38));
        break;

    case 5:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
        for(int k=0;k<4;k++){
            int yy=py+2+k*4;
            graphics_fill_rect(px+2,yy,TILE-4,2,Shade(cm,(k%2)?18:-16));
        }
        graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,55));
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-50));
        graphics_fill_rect(px+8,py+2,1,TILE-4,Shade(cm,-32));
        break;

    case 6:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
        graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,50));
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-40));
        graphics_fill_rect(px+4,py+5,5,4,Shade(cm,-22));
        graphics_fill_rect(px+5,py+4,3,6,Shade(cm,-22));
        graphics_fill_rect(px+11,py+11,5,4,Shade(cm,22));
        graphics_fill_rect(px+12,py+10,3,6,Shade(cm,22));
        graphics_fill_rect(px+13,py+4,3,2,0xF8F0E8);
        break;

    default:
        graphics_fill_rect(px+1,py+1,TILE-2,TILE-2,cm);
        graphics_fill_rect(px+1,py+1,TILE-2,2,Shade(cm,50));
        graphics_fill_rect(px+1,py+TILE-3,TILE-2,2,Shade(cm,-45));
        {
            int pulso=Div_Int(tick,14,0)%3;
            uint32_t vc=(pulso==0)?0xC050A0:(pulso==1)?0xE070C0:0x904078;
            graphics_fill_rect(px+4,py+4,1,8,vc);
            graphics_fill_rect(px+5,py+11,7,1,vc);
            graphics_fill_rect(px+12,py+7,1,7,vc);
            graphics_fill_rect(px+9,py+4,4,1,Shade(vc,-30));
        }
        graphics_fill_rect(px+3,py+3,4,1,Shade(cm,75));
        break;
    }
}

/* ============================================================================
   [21] CONTAGEM REGRESSIVA
============================================================================ */

static void Render_Countdown(void){
    int cx=MX+MW/2, cy=MY+(casa_r1+3)*TILE;

    if(countdown>0 && count_num>0){
        int f=COUNT_FRAMES-countdown;
        int escala=(f<8)?4:3;

        int bw=132,bh=96;
        graphics_fill_rect(cx-bw/2,cy-bh/2,bw,bh,0x08101C);
        Borda(cx-bw/2,cy-bh/2,bw,bh,0xFFE000);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x605010);

        for(int k=0;k<3;k++){
            int lx=cx-30+k*30, ly=cy-bh/2+11;
            bool acesa=(k>=count_num-1);
            graphics_fill_rect(lx-6,ly-6,12,12,acesa?0xFFE000:0x302810);
            Borda(lx-7,ly-7,14,14,0x403818);
        }

        char nb[8]; nb[0]='\0'; num_cat(nb,sizeof(nb),count_num);
        int tw=(int)strlen(nb)*8*escala;
        int th=8*escala;
        sys_draw_string(cx-tw/2,cy-th/2+12,nb,
                        (count_num==1)?0xFFFF80:0xFFFFFF,escala);
        sys_draw_string(cx-32,cy+bh/2-16,"READY...",0x8090A0,1);
    }
    else if(count_vai_timer>0){
        int bw=150,bh=64;
        graphics_fill_rect(cx-bw/2,cy-bh/2,bw,bh,0x182008);
        Borda(cx-bw/2,cy-bh/2,bw,bh,0xFFE000);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x806010);
        sys_draw_string(cx-48,cy-16,"VAI!",0xFFFF60,4);
    }
}

/* ============================================================================
   [22] PAINEL
============================================================================ */

static void Render_Painel(void){
    const Labirinto* L=Lab_Actual();

    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+12;
    char b[96];

    sys_draw_string(PX+12,y,"PAC-MAN",0xFFE000,1); y+=14;
    sys_draw_string(PX+12,y,"LBF v3.2",0x607090,1); y+=18;

    sys_draw_string(PX+12,y,"TEMA",0x8090A0,1); y+=11;
    sys_draw_string(PX+12,y,L->tema,0x60C0E0,1); y+=17;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"FASE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),fase);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),N_FASES);
    s_cat(b,sizeof(b)," ");
    s_cat(b,sizeof(b),L->nome);
    sys_draw_string(PX+12,y,b,0x40D0FF,1); y+=16;

    sys_draw_string(PX+12,y,"VIDAS",0x8090A0,1); y+=13;
    for(int i=0;i<vidas&&i<6;i++){
        int nx=PX+12+i*16;
        graphics_fill_rect(nx+2,y,10,10,0xFFE000);
        graphics_fill_rect(nx+1,y+2,12,6,0xFFE000);
        graphics_fill_rect(nx+8,y+4,5,2,0x101828);
    }
    y+=18;

    sys_draw_string(PX+12,y,"PASTILHAS",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
    /* [1] barra protegida: so calcula se total>0 */
    if(total_pastilhas>0){
        int feitas=total_pastilhas-pastilhas_rest;
        if(feitas<0) feitas=0;
        int w=Div_Int((PW-24)*feitas,total_pastilhas,0);
        if(w>PW-24) w=PW-24;
        if(w<0) w=0;
        graphics_fill_rect(PX+12,y,w,6,0xFFE000);
    }
    b[0]='\0'; num_cat(b,sizeof(b),pastilhas_rest);
    s_cat(b,sizeof(b)," restantes");
    sys_draw_string(PX+12,y+10,b,0x8090A0,1);
    y+=26;

    sys_draw_string(PX+12,y,"MODO",0x8090A0,1); y+=11;
    if(medo_timer>0){
        b[0]='\0'; s_copy(b,sizeof(b),"PODER ");
        num_cat(b,sizeof(b),Div_Int(medo_timer,60,0));
        s_cat(b,sizeof(b),"s");
        sys_draw_string(PX+12,y,b,0x40A0FF,1); y+=12;
        graphics_fill_rect(PX+12,y,PW-24,4,0x203040);
        /* [1] era (PW-24)*medo_timer/medo_total sem guarda */
        int w=Div_Int((PW-24)*medo_timer,medo_total,0);
        if(w>PW-24) w=PW-24;
        if(w<0) w=0;
        graphics_fill_rect(PX+12,y,w,4,0x40A0FF);
        y+=10;
        if(combo_fantasma>0){
            b[0]='\0'; s_copy(b,sizeof(b),"COMBO x");
            num_cat(b,sizeof(b),combo_fantasma);
            sys_draw_string(PX+12,y,b,0xFF8000,1); y+=12;
        }
    } else {
        sys_draw_string(PX+12,y,
            modo_dispersao?"DISPERSAO":"PERSEGUICAO",
            modo_dispersao?0x50D060:0xE06060,1);
        y+=12;
    }
    y+=8;

    sys_draw_string(PX+12,y,"FANTASMAS",0x8090A0,1); y+=13;
    for(int i=0;i<N_FANT;i++){
        uint32_t c=fant_cor[i];
        graphics_fill_rect(PX+12,y,10,9,c);
        graphics_fill_rect(PX+13,y+2,3,3,0xFFFFFF);
        graphics_fill_rect(PX+18,y+2,3,3,0xFFFFFF);
        const char* est;
        switch(g_fant[i].estado){
            case FE_MEDO:   est="MEDO";   break;
            case FE_VOLTA:  est="OLHOS";  break;
            case FE_CASA:   est=(g_fant[i].regen>0)?"REGEN":"CASA"; break;
            case FE_SAINDO: est="SAINDO"; break;
            default:        est="CACANDO"; break;
        }
        sys_draw_string(PX+28,y+1,fant_nome[i],c,1);
        sys_draw_string(PX+82,y+1,est,0x708090,1);
        y+=12;
    }
    y+=10;

    sys_draw_string(PX+12,y,"WASD / setas",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"Mouse guia",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC pause M som",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"R reiniciar",0x607080,1); y+=14;
    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
}

/* ============================================================================
   [23] RENDER PRINCIPAL
============================================================================ */

static void Render_Game(void){
    const Labirinto* L=Lab_Actual();

    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    for(int i=0;i<10;i++){
        int fh=Div_Int(GH,10,56);
        int fy=GY+i*fh;
        if(i==9) fh=GH-9*Div_Int(GH,10,56);
        graphics_fill_rect(GX,fy,GW,fh,
                           Mistura(L->fundo_topo,L->fundo_base,Div_Int(i*100,9,0)));
    }

    graphics_fill_rect(MX,MY,MW,MH,L->chao);

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            int px=MX+c*TILE+sx, py=MY+r*TILE+sy;
            int t=g_mapa[r][c];

            if(t==C_MURO){
                Draw_Muro(px,py,L);
            } else if(t==C_PORTA){
                graphics_fill_rect(px+2,py+8,TILE-4,4,L->porta_cor);
                graphics_fill_rect(px+2,py+8,TILE-4,1,Shade(L->porta_cor,50));
            } else if(t==C_PASTILHA){
                graphics_fill_rect(px+8,py+8,4,4,L->pastilha_cor);
                graphics_fill_rect(px+8,py+8,2,2,Shade(L->pastilha_cor,40));
            } else if(t==C_PILULA){
                if(Div_Int(tick,10,0)%2==0){
                    uint32_t pc=L->pilula_cor;
                    graphics_fill_rect(px+5,py+5,10,10,pc);
                    graphics_fill_rect(px+4,py+7,12,6,pc);
                    graphics_fill_rect(px+7,py+4,6,12,pc);
                    graphics_fill_rect(px+7,py+6,3,3,Shade(pc,60));
                }
            } else if(t==C_CASA){
                graphics_fill_rect(px,py,TILE,TILE,
                                   Mistura(L->chao,L->porta_cor,10));
            }
        }

    if(fruta_ativa){
        if(fruta_timer>120||Div_Int(tick,5,0)%2==0)
            Draw_Fruta(MX+fruta_gx*TILE+sx, MY+fruta_gy*TILE+sy, fruta_tipo);
    }

    for(int i=0;i<N_FANT;i++)
        Draw_Fantasma(MX+(int)g_fant[i].x+sx, MY+(int)g_fant[i].y+sy, i);

    if(morte_timer>0){
        int px=MX+(int)p_x+sx, py=MY+(int)p_y+sy;
        int etapa=MORTE_FRAMES-morte_timer;
        if(etapa<MORTE_FRAMES-14){
            int ab=Div_Int(etapa,4,0);
            if(ab>9) ab=9;
            graphics_fill_rect(px+5,py+2,10,16,0xFFE000);
            graphics_fill_rect(px+3,py+4,14,12,0xFFE000);
            for(int k=0;k<ab;k++)
                graphics_fill_rect(px+9-k,py+1,1+k*2,18,L->chao);
        }
    } else if(!game_over){
        Draw_Pac(MX+(int)p_x+sx, MY+(int)p_y+sy);
    }

    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        ArenaRect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    Render_Ambiente();

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
    }

    Borda(MX-2,MY-2,MW+4,MH+4,Shade(L->cor_muro,-30));
    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);

    if(msg_timer>0 && countdown==0 && count_vai_timer==0){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+6,tw+16,16,0x000000);
        sys_draw_string(mx,GY+10,msg,0xFFD700,1);
    }

    int cx=MX+MW/2, cy=MY+MH/2;
    if(esperando&&!game_over){
        graphics_fill_rect(cx-160,cy-64,320,128,0x101030);
        Borda(cx-160,cy-64,320,128,0x4060D0);
        sys_draw_string(cx-56,cy-46,"PAC-MAN LBF",0xFFE000,1);
        sys_draw_string(cx-112,cy-20,"8 labirintos abertos com temas",0x90A0B0,1);
        sys_draw_string(cx-108,cy-4,"Olhos voltam a casa e regeneram",0x6080C0,1);
        sys_draw_string(cx-104,cy+12,"Fantasmas mais lentos que voce",0x7090B0,1);
        sys_draw_string(cx-76,cy+40,"ESPACO para comecar",0xFFFF00,1);
    } else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x101030);
        Borda(cx-110,cy-30,220,60,0x4060D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    } else if(game_over){
        graphics_fill_rect(cx-150,cy-62,300,124,0x301010);
        Borda(cx-150,cy-62,300,124,0xA03030);
        sys_draw_string(cx-36,cy-46,"GAME OVER",0xFFFFFF,1);
        char b[64];
        b[0]='\0';
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-20,b,0xFFD700,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"FASE: "); num_cat(b,sizeof(b),fase);
        sys_draw_string(cx-40,cy-4,b,0x40D0FF,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"COMBO MAX: x"); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(cx-64,cy+12,b,0xFF8000,1);
        sys_draw_string(cx-88,cy+38,"ESPACO ou R recomecar",0xFFFF00,1);
    } else if(fase_limpa){
        graphics_fill_rect(cx-160,cy-62,320,124,0x103010);
        Borda(cx-160,cy-62,320,124,0x30A030);
        char b[64];
        if(fase>=N_FASES){
            sys_draw_string(cx-56,cy-46,"JOGO COMPLETO!",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"TOTAL: "); num_cat(b,sizeof(b),score);
            sys_draw_string(cx-56,cy-18,b,0xFFD700,1);
            sys_draw_string(cx-100,cy+30,"ESPACO para jogar de novo",0xFFFF00,1);
        } else {
            sys_draw_string(cx-56,cy-46,"FASE CONCLUIDA",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"BONUS: ");
            num_cat(b,sizeof(b),500+vidas*250);
            sys_draw_string(cx-52,cy-18,b,0xFFD700,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"PROXIMO: ");
            if(fase<N_FASES) s_cat(b,sizeof(b),g_labs[fase].tema);
            sys_draw_string(cx-120,cy+4,b,0x60C0E0,1);
            sys_draw_string(cx-104,cy+34,"ESPACO para a proxima fase",0xFFFF00,1);
        }
    }

    if(!pausado && !game_over && !fase_limpa && !esperando)
        Render_Countdown();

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
   [24] IPC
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
   [25] ENTRADA
============================================================================ */

static void Pedir_Direcao(int dx,int dy){
    p_quer_x=dx; p_quer_y=dy;
}

static void Tratar_Tecla(unsigned char k){
    if(k==0) return;

    if(k=='r'||k=='R'){ Audio_Stop(); Novo_Jogo(); return; }
    if(k=='m'||k=='M'){
        mudo=!mudo;
        if(mudo) Audio_Stop();
        Msg(mudo?"SOM DESLIGADO":"SOM LIGADO");
        return;
    }
    if(k==' '){
        if(game_over){ Audio_Stop(); Novo_Jogo(); return; }
        if(fase_limpa){
            Audio_Stop();
            if(fase>=N_FASES) Novo_Jogo();
            else Nova_Fase(fase+1);
            return;
        }
        if(esperando){
            esperando=false;
            Iniciar_Contagem();
            return;
        }
        return;
    }
}

/* ============================================================================
   [26] MAIN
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
    Carregar_Hiscore();
    Novo_Jogo();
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
            if(!focado) kb_ant=0;
        }

        if(focado){
            uint64_t kb=sys_key_state();

            if(kb & KB_LEFT)       Pedir_Direcao(-1,0);
            else if(kb & KB_RIGHT) Pedir_Direcao(1,0);
            else if(kb & KB_UP)    Pedir_Direcao(0,-1);
            else if(kb & KB_DOWN)  Pedir_Direcao(0,1);

            if((kb & KB_ESC) && !(kb_ant & KB_ESC)){
                if(!game_over&&!esperando&&!fase_limpa){
                    pausado=!pausado;
                    if(pausado) Audio_Stop();
                    Msg(pausado?"PAUSADO":"CONTINUANDO");
                }
            }

            kb_ant=kb;

            char key=Obter_Tecla_Entrada();
            if(key!=0){
                unsigned char kk=(unsigned char)key;
                rng_state ^= (uint32_t)kk*2654435761u;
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
                    if(esperando){ esperando=false; Iniciar_Contagem(); }
                    else if(game_over){ Audio_Stop(); Novo_Jogo(); }
                    else if(fase_limpa){
                        Audio_Stop();
                        if(fase>=N_FASES) Novo_Jogo(); else Nova_Fase(fase+1);
                    }
                    else if(!pausado && countdown==0){
                        int cx=MX+(int)p_x+TILE/2;
                        int cy=MY+(int)p_y+TILE/2;
                        int ddx=rx-cx, ddy=ry-cy;
                        if(iabs_(ddx)>iabs_(ddy)) Pedir_Direcao(ddx>0?1:-1,0);
                        else                      Pedir_Direcao(0,ddy>0?1:-1);
                    }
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
