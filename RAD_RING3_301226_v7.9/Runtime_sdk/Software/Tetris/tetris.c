/* ============================================================================
   TETRIS LBF v3.0 — NOVA BASE DOS JOGOS LBF-OS
   Puzzle de encaixe com rotacao SRS + INTEL HDA
   
   ARQUITECTURA EM TRES CAMADAS (igual ao Top Gear, Space, Arkanoid, Bomberman)
   ---------------------------------------------------------------------------
   TT_CONFIG.H   limites e valores base       (compilacao)
   TT_RUNTIME.H  configuracao viva + paletas  (execucao, sem desenho)
   TT_MENU.H     menu sobre o jogo            (execucao, com desenho)
   tetris.c      motor do jogo + musica
   
   ORDEM DE INCLUDE
   ---------------------------------------------------------------------------
   1. headers do sistema
   2. TT_CONFIG.H + TT_RUNTIME.H      <- no topo
   3. ... codigo do jogo ...
   4. TT_MENU.H na seccao [14]        <- depois do Render_Cenario
   
   A MUSICA esta DENTRO deste ficheiro, na seccao [6b], como nos outros
   jogos da base. Nao ha header de musica separado.
   
   ---------------------------------------------------------------------------
   AUDIO — HDA nao-blocante, orcamento por tempo real
   ---------------------------------------------------------------------------
   Blocos de 40 ms produzidos a cada 45 ms reais = 89% do consumo.
   O ring esvazia devagar, latencia ~20 ms, eventos nitidos sem eco.
   
   ---------------------------------------------------------------------------
   MUSICA — KOROBEEINIKI (tema tradicional do Tetris)
   ---------------------------------------------------------------------------
   Melodia russa do seculo XIX, dominio publico. Estrutura A-A-B-B,
   32 compassos em loop. Baixo em oitavas alternadas + armonia leve.
   A velocidade acompanha o nivel: acelera conforme o jogo aperta.
   
   ---------------------------------------------------------------------------
   JOGABILIDADE — intacta da v2.4
   ---------------------------------------------------------------------------
   [1] Input por estado fisico, DAS/ARR reais
   [2] Tempo correcto via get_system_ticks + deteccao do Hz do PIT
   [3] T-spin avaliado ANTES de travar
   [4] Lock reset com reavaliacao de apoio
   [5] Estatisticas por peca
   [6] Barra de velocidade
   
   Rotacao SRS com wall kick, fila de 4 + HOLD, ghost, bag de 7.
   
   CONTROLES
     A/D ou setas    mover (segurar = DAS/ARR)
     W / seta cima   girar horario
     Q               girar anti-horario
     S / seta baixo  soft drop
     ESPACO          hard drop
     C               hold
     ESC             pause      M mute      R reiniciar
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

/* --- camada de configuracao: limites primeiro, estado vivo depois --- */
#include "TT_CONFIG.H"
#include "TT_RUNTIME.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

/* ============================================================================
   [1] CONSTANTES DERIVADAS
============================================================================ */

#define APP_TITLE   CFG_NOME_JOGO " " CFG_VERSAO

#define N_FILA      TT_N_FILA
#define MAX_PARTS   TT_MAX_PARTS
#define LOCK_MAX_RESETS TT_LOCK_RESETS

#define HS_FILE     CFG_HS_FILE
#define M_PI_F      3.14159265358979f

#define MAX_FOGO_ART 170
#define MAX_CONFETE  90

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
   
   Os primeiros sao exigidos pelo TT_MENU.H.
============================================================================ */

static void Novo_Jogo(void);
static void Tratar_Fechamento_Software(void);
static void Render_Cenario(void);
static void Render_Game(void);
static void Render_Painel(void);

static inline int Cel_Peca(int tipo,int rot,int x,int y);
static uint32_t Shade(uint32_t c,int d);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void Draw_Bloco(int px,int py,int sz,uint32_t cor,bool ghost);
static void Draw_Mini_Cor(int ox,int oy,int tipo,int sz,uint32_t cor);
static void Draw_Mini(int ox,int oy,int tipo,int sz);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Nascer_Peca(void);
static void Travar_Peca(void);
static void Calc_Ghost(void);
static bool Pos_Valida(int tipo,int rot,int px,int py);
static void Salvar_Hiscore(void);
static void Audio_Stop(void);
static void Hard_Drop(void);
static void Fazer_Hold(void);
static bool Girar(int delta);
static bool Mover(int dx);

/* ============================================================================
   [3] PECAS — matrizes SRS e tabelas de wall kick
============================================================================ */

static const uint8_t g_peca[7][4][16] = {
    /* 0: I */
    {
        {0,0,0,0, 1,1,1,1, 0,0,0,0, 0,0,0,0},
        {0,0,1,0, 0,0,1,0, 0,0,1,0, 0,0,1,0},
        {0,0,0,0, 0,0,0,0, 1,1,1,1, 0,0,0,0},
        {0,1,0,0, 0,1,0,0, 0,1,0,0, 0,1,0,0}
    },
    /* 1: O */
    {
        {0,1,1,0, 0,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,1,0, 0,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,1,0, 0,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,1,0, 0,1,1,0, 0,0,0,0, 0,0,0,0}
    },
    /* 2: T */
    {
        {0,1,0,0, 1,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,0,0, 0,1,1,0, 0,1,0,0, 0,0,0,0},
        {0,0,0,0, 1,1,1,0, 0,1,0,0, 0,0,0,0},
        {0,1,0,0, 1,1,0,0, 0,1,0,0, 0,0,0,0}
    },
    /* 3: S */
    {
        {0,1,1,0, 1,1,0,0, 0,0,0,0, 0,0,0,0},
        {0,1,0,0, 0,1,1,0, 0,0,1,0, 0,0,0,0},
        {0,0,0,0, 0,1,1,0, 1,1,0,0, 0,0,0,0},
        {1,0,0,0, 1,1,0,0, 0,1,0,0, 0,0,0,0}
    },
    /* 4: Z */
    {
        {1,1,0,0, 0,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,0,1,0, 0,1,1,0, 0,1,0,0, 0,0,0,0},
        {0,0,0,0, 1,1,0,0, 0,1,1,0, 0,0,0,0},
        {0,1,0,0, 1,1,0,0, 1,0,0,0, 0,0,0,0}
    },
    /* 5: J */
    {
        {1,0,0,0, 1,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,1,0, 0,1,0,0, 0,1,0,0, 0,0,0,0},
        {0,0,0,0, 1,1,1,0, 0,0,1,0, 0,0,0,0},
        {0,1,0,0, 0,1,0,0, 1,1,0,0, 0,0,0,0}
    },
    /* 6: L */
    {
        {0,0,1,0, 1,1,1,0, 0,0,0,0, 0,0,0,0},
        {0,1,0,0, 0,1,0,0, 0,1,1,0, 0,0,0,0},
        {0,0,0,0, 1,1,1,0, 1,0,0,0, 0,0,0,0},
        {1,1,0,0, 0,1,0,0, 0,1,0,0, 0,0,0,0}
    }
};

static const char* nome_peca[7] = { "I","O","T","S","Z","J","L" };

static const int g_kick_normal[4][5][2] = {
    {{0,0},{-1,0},{-1,-1},{0,2},{-1,2}},
    {{0,0},{1,0},{1,1},{0,-2},{1,-2}},
    {{0,0},{1,0},{1,-1},{0,2},{1,2}},
    {{0,0},{-1,0},{-1,1},{0,-2},{-1,-2}}
};
static const int g_kick_I[4][5][2] = {
    {{0,0},{-2,0},{1,0},{-2,1},{1,-2}},
    {{0,0},{-1,0},{2,0},{-1,-2},{2,1}},
    {{0,0},{2,0},{-1,0},{2,-1},{-1,2}},
    {{0,0},{1,0},{-2,0},{1,2},{-2,-1}}
};

/* ============================================================================
   [4] ESTADO
============================================================================ */

/* Estado de ecra lido pelo Render_Game.
   1 = menu/config activo, 0 = jogo normal. */
static int tt_no_menu = 1;

static int  g_arena[ROWS][COLS];
static int  g_tipo, g_rot, g_px, g_py;
static int  g_fila[N_FILA];
static int  g_bag[7], g_bag_n;
static int  g_hold;
static bool g_hold_usado;
static int  g_ghost_y;

static int score, linhas, nivel, hiscore;
static int combo, combo_max;
static int tetris_count, tspin_count, pecas_total;
static int pecas_por_tipo[7];

static int acum_ms, queda_ms;
static int lock_timer, lock_resets;
static bool no_chao;
static bool ultimo_foi_giro;

static int das_timer, das_dir, arr_timer;
static bool soft_drop;

static int tick, msg_timer, shake, flash;
static char msg[64];

static bool limpando;
static int  limpa_timer;
static int  limpa_linhas[4];
static int  limpa_n;

static bool pausado=false, mudo=false;
static bool game_over=false, esperando=true;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
static Particula g_parts[MAX_PARTS];

/* comemoracao de marco (a cada 100 linhas) */
typedef struct { float x,y,dx,dy; int vida,maxvida; uint32_t cor; } FogoArt;
typedef struct { float x,y,vy,vx; int fase,tam; uint32_t cor; } Confete;
static FogoArt g_fart[MAX_FOGO_ART];
static Confete g_conf[MAX_CONFETE];
static bool celebrando=false;
static int  celeb_timer=0, prox_fogo=0;
static int  marco_linhas=0;

/* conversao de ticks para ms */
static int g_hz = 100;
static uint64_t g_tick_anterior = 0;
static int g_dt_acum_us = 0;

static uint32_t rng_state = 0xC0FFEE11u;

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

static void ArenaRect(int x,int y,int w,int h,uint32_t cor){
    if(w<1)w=1; if(h<1)h=1;
    if(x<GX){ w-=(GX-x); x=GX; }
    if(y<GY){ h-=(GY-y); y=GY; }
    if(x+w>GX+GW) w=(GX+GW)-x;
    if(y+h>GY+GH) h=(GY+GH)-y;
    if(w>0&&h>0) graphics_fill_rect(x,y,w,h,cor);
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    if(!Cfg.particulas) return;
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*3.5f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.0f;
            g_parts[i].vida=12+rand_int(14);
            g_parts[i].cor=cor;
            break;
        }
}

/* ---------------------------------------------------------------------------
   DETECCAO DA FREQUENCIA DO PIT
   
   Sem SYS_TIMER_STATS nesta base, inferimos por amostragem: medimos
   quantos ticks passam num sys_sleep conhecido.
--------------------------------------------------------------------------- */
static void Detectar_Hz(void){
    uint64_t t0=get_system_ticks();
    sys_sleep(100);
    uint64_t t1=get_system_ticks();
    uint64_t d=t1-t0;
    if(d>=50)      g_hz=1000;
    else if(d>=5)  g_hz=100;
    else           g_hz=100;
}

static int Delta_Ms(void){
    uint64_t agora=get_system_ticks();
    uint64_t d=agora-g_tick_anterior;
    g_tick_anterior=agora;

    g_dt_acum_us += (int)((d*1000000ULL)/(uint64_t)g_hz);
    int ms=g_dt_acum_us/1000;
    g_dt_acum_us%=1000;
    if(ms>100) ms=100;
    return ms;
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
    S_MOVE=0,S_ROT,S_LOCK,S_HARD,S_LINE1,S_LINE2,S_LINE3,S_TETRIS,
    S_TSPIN,S_LEVEL,S_HOLD,S_GAMEOVER,S_COMBO,S_INICIO,
    S_FOGO_ART,S_MARCO,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));
static int16_t g_musica[MUS_FRAMES*2] __attribute__((aligned(4096)));

static uint32_t mus_pos=0;
static bool mus_pronta=false;
static float mus_rate=1.0f;      /* acelera com o nivel */
static float mus_pos_f=0.0f;     /* posicao fraccionaria para o rate */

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
            case S_MOVE: case S_ROT: case S_LOCK: case S_HARD: case S_HOLD:
                n=6500; break;
            case S_LINE1: case S_LINE2: case S_LINE3:
            case S_TSPIN: case S_LEVEL: case S_COMBO: case S_FOGO_ART:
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
                case S_MOVE:
                    freq=760.0f-260.0f*t;
                    val=msin(acc)*8000.0f*env*env; break;
                case S_ROT:
                    freq=980.0f+320.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*9000.0f*env*env;
                    break;
                case S_LOCK:
                    freq=280.0f-140.0f*t;
                    val=(msin(acc)*0.8f+(frand()-0.5f)*0.2f)*13000.0f*env*env;
                    break;
                case S_HARD:
                    freq=180.0f+90.0f*t;
                    val=(msin(acc)*0.6f+(frand()-0.5f)*0.4f)*15000.0f*env*env;
                    break;
                case S_LINE1:
                    freq=520.0f+520.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*1.5f)*0.3f)*14000.0f*env;
                    break;
                case S_LINE2:{
                    int d=(int)(t*2.0f);
                    float m[]={1.0f,1.33f};
                    freq=560.0f*m[d>1?1:d];
                    float loc=(t*2.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*15000.0f*(1.0f-loc*0.35f);
                    break;}
                case S_LINE3:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.25f,1.5f};
                    freq=600.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*15000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_TETRIS:{
                    int d=(int)(t*5.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f};
                    freq=620.0f*m[d>4?4:d];
                    float loc=(t*5.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.3f+msin(acc*3.0f)*0.1f)
                        *16000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_TSPIN:
                    freq=900.0f+700.0f*msin(t*26.0f);
                    val=(msin(acc)*0.6f+msin(acc*2.5f)*0.4f)*15000.0f*env;
                    break;
                case S_LEVEL:{
                    int d=(int)(t*6.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=440.0f*m[d>5?5:d];
                    float loc=(t*6.0f)-(float)d;
                    val=msin(acc)*16000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_HOLD:
                    freq=640.0f-200.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*1.5f)*0.3f)*10000.0f*env;
                    break;
                case S_GAMEOVER:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,0.8f,0.63f,0.5f};
                    freq=400.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*16000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_COMBO:
                    freq=800.0f+400.0f*msin(t*24.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*13000.0f*env;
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
                case S_MARCO:{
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
   [6b] MUSICA — KOROBEEINIKI (tema tradicional do Tetris)
   
   Vive AQUI, dentro do ficheiro do jogo, como no Top Gear, Space Invaders,
   Arkanoid e Bomberman. Nao ha header de musica separado.
   
   Melodia popular russa do seculo XIX ("Korobeiniki"), dominio publico,
   imortalizada como tema do Tetris.
   
   Estrutura: 32 compassos de 4 tempos, subdivididos em 8 colcheias cada
   = 256 posicoes. A 150 BPM dao ~25 segundos, em loop continuo.
   
     Compassos  0..15  SECCAO A — o tema principal, o mais reconhecivel
     Compassos 16..31  SECCAO B — a ponte descendente
   
   Tres camadas:
     MELODIA   quadrada suave com 3 harmonicos, timbre de chiptune
     BAIXO     oitavas alternadas, marca os 4 tempos
     HARMONIA  acordes curtos no contratempo
   
   A velocidade acompanha o nivel: mus_rate sobe de 1.0 ate 1.6,
   fazendo a musica apertar junto com a queda das pecas.
   
   Pre-gerada uma vez no arranque — custo zero em runtime.
============================================================================ */

#define MUS_BPM         150
#define MUS_PASSOS_COMP 8
#define MUS_COMPASSOS   32
#define MUS_TOTAL       (MUS_PASSOS_COMP * MUS_COMPASSOS)   /* 256 */

/* Escala cromatica a partir de MI (a tonalidade classica do tema):
   0=mi 2=fa# 4=sol# 5=la 7=si 9=do# 11=re# 12=mi
   14=fa# 16=sol# 17=la 19=si 21=do# 23=re# 24=mi
   -3=re -5=do -7=si grave -12=mi grave    -1 = silencio */

static const int8_t mus_mel[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    /* --- SECCAO A: o tema classico --- */
    /* c01 */ { 12,12, 7, 9, 11,11, 9, 7 },
    /* c02 */ {  5, 5, 5, 7,  9, 9,12,12 },
    /* c03 */ { 11,11, 9, 7,  5, 5, 5, 7 },
    /* c04 */ {  9, 9, 9,11, 12,12,12,-1 },
    /* c05 */ { 12,12, 7, 9, 11,11, 9, 7 },
    /* c06 */ {  5, 5, 5, 7,  9, 9,12,12 },
    /* c07 */ { 11,11, 9, 7,  5, 5, 5, 7 },
    /* c08 */ {  9, 9, 9, 7,  5, 5, 5,-1 },
    /* c09 */ {  9, 9, 9,12, 16,16,16,14 },
    /* c10 */ { 12,12,12, 9, 11,11,11, 9 },
    /* c11 */ {  7, 7, 7, 5,  7, 7, 9, 9 },
    /* c12 */ { 11,11,11, 9,  7, 7, 5, 5 },
    /* c13 */ {  4, 4, 4, 7, 11,11,11, 9 },
    /* c14 */ {  7, 7, 7, 5,  4, 4, 4, 2 },
    /* c15 */ {  0, 0, 0, 2,  4, 4, 7, 7 },
    /* c16 */ {  9, 9, 9, 7,  5, 5, 5,-1 },
    /* --- SECCAO B: a ponte --- */
    /* c17 */ { 12,12,12,12,  9, 9, 9, 9 },
    /* c18 */ { 11,11,11,11,  7, 7, 7, 7 },
    /* c19 */ {  9, 9, 9, 9,  5, 5, 5, 5 },
    /* c20 */ {  7, 7, 7, 7,  4, 4, 4,-1 },
    /* c21 */ { 12,12,12,12,  9, 9, 9, 9 },
    /* c22 */ { 11,11,11,11,  7, 7, 7, 7 },
    /* c23 */ {  9, 9,11,11, 12,12,16,16 },
    /* c24 */ { 17,17,17,16, 14,14,12,-1 },
    /* c25 */ { 12,12, 7, 9, 11,11, 9, 7 },
    /* c26 */ {  5, 5, 5, 7,  9, 9,12,12 },
    /* c27 */ { 11,11, 9, 7,  5, 5, 5, 7 },
    /* c28 */ {  9, 9, 9,11, 12,12,12,-1 },
    /* c29 */ { 16,16,16,14, 12,12,12, 9 },
    /* c30 */ { 11,11,11, 9,  7, 7, 7, 5 },
    /* c31 */ {  4, 4, 7, 7,  9, 9,11,11 },
    /* c32 */ { 12,12,12,12, 12,-1,-1,-1 }
};

/* Baixo: oitavas alternadas, uma nota por tempo */
static const int8_t mus_baixo[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    {  0,-1,-12,-1,  0,-1,-12,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    {  0,-1,-12,-1,  0,-1,-12,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -7,-1,-19,-1, -7,-1,-19,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -8,-1,-20,-1, -8,-1,-20,-1 },
    {-10,-1,-22,-1,-10,-1,-22,-1 },
    {-12,-1,-24,-1,-12,-1,-24,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    {  0,-1,  0,-1,  0,-1,  0,-1 },
    { -5,-1, -5,-1, -5,-1, -5,-1 },
    { -3,-1, -3,-1, -3,-1, -3,-1 },
    { -7,-1, -7,-1, -7,-1, -7,-1 },
    {  0,-1,  0,-1,  0,-1,  0,-1 },
    { -5,-1, -5,-1, -5,-1, -5,-1 },
    { -3,-1, -3,-1, -3,-1, -3,-1 },
    {  5,-1,  5,-1,  5,-1,  5,-1 },
    {  0,-1,-12,-1,  0,-1,-12,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    {  4,-1, -8,-1,  4,-1, -8,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -8,-1,-20,-1, -5,-1,-17,-1 },
    {  0,-1,-12,-1,  0,-1,  0,-1 }
};

/* Harmonia: um acorde por compasso, tocado no contratempo */
static const int8_t mus_harm[MUS_COMPASSOS] = {
     4, 1, 0, 1,  4, 1, 0, 1,
     1, 0,-3, 0, -4,-6,-8, 1,
     4, 0, 1,-3,  4, 0, 1, 9,
     4, 1, 0, 1,  8, 0,-4, 4
};

/* indice cromatico -> frequencia */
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

static void Gerar_Musica(void){
    const float sr=48000.0f;
    const float passo_frames=(sr*60.0f)/((float)MUS_BPM*2.0f);

    /* MI acima do do central — tonalidade classica do tema */
    float f_base=mus_freq(261.63f,4);

    float am=0, ab=0, ah=0;
    float fm=0, fb=0, fh=0;

    int mel_ant=-2, bx_ant=-2;
    float env_m=0, env_b=0, env_h=0;

    for(int i=0;i<MUS_FRAMES;i++){
        float pos_f=(float)i/passo_frames;
        int pos=(int)pos_f;
        while(pos>=MUS_TOTAL) pos-=MUS_TOTAL;

        int comp=pos/MUS_PASSOS_COMP;
        int sub =pos%MUS_PASSOS_COMP;

        /* ---- MELODIA ---- */
        int nm=mus_mel[comp][sub];
        if(nm!=mel_ant){
            if(nm>=-30){
                fm=mus_freq(f_base,nm);
                env_m=1.0f;
            } else {
                env_m=0.0f;
            }
            mel_ant=nm;
        }
        if(env_m>0.0f){
            env_m-=1.0f/(passo_frames*0.88f);
            if(env_m<0.0f) env_m=0.0f;
        }

        /* ---- BAIXO ---- */
        int nb=mus_baixo[comp][sub];
        if(nb!=bx_ant){
            if(nb>=-30){
                fb=mus_freq(f_base,nb-12);
                env_b=1.0f;
            } else {
                env_b*=0.50f;
            }
            bx_ant=nb;
        }
        if(env_b>0.0f){
            env_b-=1.0f/(passo_frames*1.30f);
            if(env_b<0.0f) env_b=0.0f;
        }

        /* ---- HARMONIA no contratempo ---- */
        if(sub==2||sub==6){
            fh=mus_freq(f_base,(int)mus_harm[comp]-12);
            env_h=0.80f;
        }
        if(env_h>0.0f){
            env_h-=1.0f/(passo_frames*0.50f);
            if(env_h<0.0f) env_h=0.0f;
        }

        /* ---- OSCILADORES ---- */
        am+=(2.0f*M_PI_F*fm)/sr; if(am>2.0f*M_PI_F) am-=2.0f*M_PI_F;
        ab+=(2.0f*M_PI_F*fb)/sr; if(ab>2.0f*M_PI_F) ab-=2.0f*M_PI_F;
        ah+=(2.0f*M_PI_F*fh)/sr; if(ah>2.0f*M_PI_F) ah-=2.0f*M_PI_F;

        /* onda quadrada suave — timbre de chiptune */
        float s=msin(am);
        float mel=s*0.70f + msin(am*2.0f)*0.18f + msin(am*3.0f)*0.10f;
        float baixo=msin(ab)*0.82f + msin(ab*2.0f)*0.12f;
        float harm=msin(ah)*0.60f + msin(ah*1.498f)*0.25f;

        /* ---- MISTURA ---- */
        float v = mel   * env_m * 0.42f
                + baixo * env_b * 0.30f
                + harm  * env_h * 0.14f;

        float tg=(float)i/(float)MUS_FRAMES;
        if(tg<0.003f)      v*=tg/0.003f;
        else if(tg>0.997f) v*=(1.0f-tg)/0.003f;

        int16_t sv=(int16_t)(v*8000.0f);
        g_musica[i*2]  =sv;
        g_musica[i*2+1]=(int16_t)((int32_t)sv*94/100);
    }

    mus_pos=0;
    mus_pos_f=0.0f;
    mus_pronta=true;
}

/* ============================================================================
   [6c] MISTURA E ENVIO
============================================================================ */

static float Vol_Do_Evento(int id){
    switch(id){
        case S_MOVE:                    return Cfg.vol_move     /100.0f;
        case S_ROT:                     return Cfg.vol_rot      /100.0f;
        case S_LOCK:                    return Cfg.vol_lock     /100.0f;
        case S_HARD:                    return Cfg.vol_hard     /100.0f;
        case S_LINE1: case S_LINE2:
        case S_LINE3: case S_COMBO:     return Cfg.vol_linha    /100.0f;
        case S_TETRIS:                  return Cfg.vol_tetris   /100.0f;
        case S_TSPIN:                   return Cfg.vol_tspin    /100.0f;
        case S_LEVEL: case S_INICIO:
        case S_MARCO:                   return Cfg.vol_level    /100.0f;
        case S_HOLD:                    return Cfg.vol_hold     /100.0f;
        case S_GAMEOVER:                return Cfg.vol_gameover /100.0f;
        case S_FOGO_ART:                return Cfg.vol_tetris   /100.0f;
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
    if(game_over)   mus_vol*=0.25f;
    if(celebrando)  mus_vol*=0.40f;
    if(tt_no_menu)  mus_vol*=0.60f;

    /* a musica acelera com o nivel, ate 1.6x */
    mus_rate=1.0f+(float)(nivel-1)*0.045f;
    if(mus_rate>1.60f) mus_rate=1.60f;
    if(pausado||tt_no_menu) mus_rate=1.0f;

    for(int i=0;i<MIX_FRAMES;i++){
        float v=0.0f;

        if(mus_pronta){
            /* leitura com interpolacao linear para o rate variavel */
            uint32_t i0=(uint32_t)mus_pos_f;
            while(i0>=MUS_FRAMES) i0-=MUS_FRAMES;
            uint32_t i1=i0+1;
            if(i1>=MUS_FRAMES) i1=0;
            float fr=mus_pos_f-(float)(uint32_t)mus_pos_f;
            float s0=(float)g_musica[i0*2];
            float s1=(float)g_musica[i1*2];
            v+=(s0+(s1-s0)*fr)*mus_vol;

            mus_pos_f+=mus_rate;
            while(mus_pos_f>=(float)MUS_FRAMES) mus_pos_f-=(float)MUS_FRAMES;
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

    mus_pos=(uint32_t)mus_pos_f;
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
   [8] COMEMORACAO DE MARCO — a cada 100 linhas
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
    if(!Cfg.final_rico) return;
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
    Tocar(S_MARCO,2);
}

static void Parar_Celebracao(void){
    celebrando=false;
    for(int i=0;i<MAX_FOGO_ART;i++) g_fart[i].vida=0;
}

static void Update_Celebracao(void){
    if(!celebrando) return;
    celeb_timer++;

    /* dura ~6 segundos e pára sozinho, nao atrapalha o jogo */
    if(celeb_timer>360){ Parar_Celebracao(); return; }

    prox_fogo--;
    if(prox_fogo<=0 && celeb_timer<300){
        Explodir_FogoArt(GX+60.0f+frand()*(GW-120.0f),
                         GY+50.0f+frand()*(GH*0.55f));
        prox_fogo=22+rand_int(18);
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
   [9] LOGICA
============================================================================ */

static inline int Cel_Peca(int tipo,int rot,int x,int y){
    if(tipo<0||tipo>6||rot<0||rot>3||x<0||x>3||y<0||y>3) return 0;
    return g_peca[tipo][rot][y*4+x];
}

static bool Pos_Valida(int tipo,int rot,int px,int py){
    for(int y=0;y<4;y++)
        for(int x=0;x<4;x++){
            if(!Cel_Peca(tipo,rot,x,y)) continue;
            int ax=px+x, ay=py+y;
            if(ax<0||ax>=COLS||ay>=ROWS) return false;
            if(ay>=0 && g_arena[ay][ax]) return false;
        }
    return true;
}

static void Calc_Ghost(void){
    int gy=g_py;
    while(Pos_Valida(g_tipo,g_rot,g_px,gy+1)) gy++;
    g_ghost_y=gy;
}

static int Proxima_Bag(void){
    if(g_bag_n<=0){
        for(int i=0;i<7;i++) g_bag[i]=i;
        for(int i=6;i>0;i--){
            int j=rand_int(i+1);
            int t=g_bag[i]; g_bag[i]=g_bag[j]; g_bag[j]=t;
        }
        g_bag_n=7;
    }
    return g_bag[--g_bag_n];
}

static void Nascer_Peca(void){
    g_tipo=g_fila[0];
    for(int i=0;i<N_FILA-1;i++) g_fila[i]=g_fila[i+1];
    g_fila[N_FILA-1]=Proxima_Bag();

    g_rot=0; g_px=3; g_py=-1;
    g_hold_usado=false;
    lock_timer=0; lock_resets=0; no_chao=false;
    acum_ms=0;
    ultimo_foi_giro=false;
    pecas_total++;
    if(g_tipo>=0&&g_tipo<7) pecas_por_tipo[g_tipo]++;

    if(!Pos_Valida(g_tipo,g_rot,g_px,g_py)){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        shake=16;
        Parar_Celebracao();
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
        return;
    }
    Calc_Ghost();
}

static void Reavaliar_Apoio(bool foi_accao){
    bool apoiado = !Pos_Valida(g_tipo,g_rot,g_px,g_py+1);
    if(!apoiado){
        no_chao=false;
        lock_timer=0;
        return;
    }
    no_chao=true;
    if(foi_accao && lock_resets<LOCK_MAX_RESETS){
        lock_timer=0;
        lock_resets++;
    }
}

static bool Girar(int delta){
    int novo=(g_rot+delta+4)%4;
    const int (*tab)[5][2]=(g_tipo==0)?g_kick_I:g_kick_normal;
    int base=(delta>0)?g_rot:novo;
    for(int k=0;k<5;k++){
        int dx=tab[base][k][0], dy=tab[base][k][1];
        if(delta<0){ dx=-dx; dy=-dy; }
        if(Pos_Valida(g_tipo,novo,g_px+dx,g_py+dy)){
            g_rot=novo; g_px+=dx; g_py+=dy;
            Calc_Ghost();
            Tocar(S_ROT,0);
            ultimo_foi_giro=true;
            Reavaliar_Apoio(true);
            return true;
        }
    }
    return false;
}

static bool Mover(int dx){
    if(!Pos_Valida(g_tipo,g_rot,g_px+dx,g_py)) return false;
    g_px+=dx;
    Calc_Ghost();
    Tocar(S_MOVE,0);
    ultimo_foi_giro=false;
    Reavaliar_Apoio(true);
    return true;
}

static bool Descer(void){
    if(!Pos_Valida(g_tipo,g_rot,g_px,g_py+1)) return false;
    g_py++;
    ultimo_foi_giro=false;
    return true;
}

/* T-spin avaliado ANTES de colocar a peca na arena */
static bool Eh_TSpin(void){
    if(g_tipo!=2) return false;
    if(!ultimo_foi_giro) return false;
    int cx=g_px+1, cy=g_py+1, cantos=0;
    int dx[]={-1,1,-1,1}, dy[]={-1,-1,1,1};
    for(int i=0;i<4;i++){
        int ax=cx+dx[i], ay=cy+dy[i];
        if(ax<0||ax>=COLS||ay>=ROWS){ cantos++; continue; }
        if(ay>=0 && g_arena[ay][ax]) cantos++;
    }
    return cantos>=3;
}

static void Travar_Peca(void){
    bool tspin=Eh_TSpin();

    for(int y=0;y<4;y++)
        for(int x=0;x<4;x++){
            if(!Cel_Peca(g_tipo,g_rot,x,y)) continue;
            int ax=g_px+x, ay=g_py+y;
            if(ax>=0&&ax<COLS&&ay>=0&&ay<ROWS) g_arena[ay][ax]=g_tipo+1;
        }

    Tocar(S_LOCK,0);

    limpa_n=0;
    for(int y=0;y<ROWS;y++){
        bool cheia=true;
        for(int x=0;x<COLS;x++) if(!g_arena[y][x]){ cheia=false; break; }
        if(cheia&&limpa_n<4) limpa_linhas[limpa_n++]=y;
    }

    if(limpa_n>0){
        limpando=true; limpa_timer=18; flash=6;
        if(limpa_n==4){ shake=10; tetris_count++; }
        if(tspin) tspin_count++;

        int base_pts;
        if(tspin){
            switch(limpa_n){
                case 1: base_pts=800; break;
                case 2: base_pts=1200; break;
                default: base_pts=1600; break;
            }
            Tocar(S_TSPIN,2); Msg("T-SPIN!");
        } else {
            switch(limpa_n){
                case 1: base_pts=100; Tocar(S_LINE1,1); break;
                case 2: base_pts=300; Tocar(S_LINE2,1); break;
                case 3: base_pts=500; Tocar(S_LINE3,1); break;
                default: base_pts=800; Tocar(S_TETRIS,2); Msg("TETRIS!"); break;
            }
        }

        combo++;
        if(combo>combo_max) combo_max=combo;
        int bonus=(combo>1)?(50*(combo-1)*nivel):0;
        if(combo>1&&limpa_n<4) Tocar(S_COMBO,1);

        score += base_pts*nivel + bonus;
        linhas += limpa_n;

        int nn=linhas/10+1;
        if(nn>nivel){
            nivel=nn;
            Tocar(S_LEVEL,2); Msg("NIVEL SUBIU!");
            queda_ms=Cfg_QuedaNivel(nivel);
        }

        /* marco a cada 100 linhas: fogo de artificio */
        if(linhas/100 > marco_linhas){
            marco_linhas=linhas/100;
            Iniciar_Celebracao();
            char mm[48];
            s_copy(mm,sizeof(mm),"MARCO ");
            num_cat(mm,sizeof(mm),marco_linhas*100);
            s_cat(mm,sizeof(mm)," LINHAS!");
            Msg(mm);
        }

        for(int k=0;k<limpa_n;k++){
            int ly=limpa_linhas[k];
            for(int x=0;x<COLS;x++){
                int t=g_arena[ly][x];
                uint32_t pc=(t>0)?Cfg_CorPeca(t-1):0xFFFFFF;
                Spawn_Parts(AX+x*TILE+TILE*0.5f, AY+ly*TILE+TILE*0.5f, pc, 2);
            }
        }
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    } else {
        combo=0;
        Nascer_Peca();
    }
}

static void Colapsar_Linhas(void){
    for(int k=limpa_n-1;k>=0;k--){
        int ly=limpa_linhas[k];
        for(int y=ly;y>0;y--)
            for(int x=0;x<COLS;x++) g_arena[y][x]=g_arena[y-1][x];
        for(int x=0;x<COLS;x++) g_arena[0][x]=0;
    }
    limpando=false; limpa_n=0;
    Nascer_Peca();
}

static void Hard_Drop(void){
    int dist=0;
    while(Pos_Valida(g_tipo,g_rot,g_px,g_py+1)){ g_py++; dist++; }
    score += dist*2;
    Tocar(S_HARD,1);
    shake=4;
    ultimo_foi_giro=false;
    for(int x=0;x<4;x++)
        for(int y=3;y>=0;y--)
            if(Cel_Peca(g_tipo,g_rot,x,y)){
                Spawn_Parts(AX+(g_px+x)*TILE+TILE*0.5f,
                            AY+(g_py+y)*TILE+TILE, Cfg_CorPeca(g_tipo), 2);
                break;
            }
    Travar_Peca();
}

static void Fazer_Hold(void){
    if(g_hold_usado) return;
    Tocar(S_HOLD,1);
    if(g_hold<0){
        g_hold=g_tipo;
        Nascer_Peca();
    } else {
        int t=g_hold;
        g_hold=g_tipo;
        g_tipo=t;
        g_rot=0; g_px=3; g_py=-1;
        lock_timer=0; lock_resets=0; no_chao=false; acum_ms=0;
        ultimo_foi_giro=false;
        if(!Pos_Valida(g_tipo,g_rot,g_px,g_py)){
            game_over=true;
            Tocar(S_GAMEOVER,2);
            if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
            return;
        }
        Calc_Ghost();
    }
    g_hold_usado=true;
    Msg("HOLD");
}

static void Novo_Jogo(void){
    for(int y=0;y<ROWS;y++)
        for(int x=0;x<COLS;x++) g_arena[y][x]=0;

    score=0; linhas=0; nivel=Cfg.nivel_ini;
    combo=0; combo_max=0;
    tetris_count=0; tspin_count=0; pecas_total=0;
    marco_linhas=0;
    for(int i=0;i<7;i++) pecas_por_tipo[i]=0;
    queda_ms=Cfg_QuedaNivel(nivel);
    acum_ms=0;
    lock_timer=0; lock_resets=0; no_chao=false;
    ultimo_foi_giro=false;
    das_timer=0; das_dir=0; arr_timer=0; soft_drop=false;
    g_hold=-1; g_hold_usado=false; g_bag_n=0;
    limpando=false; limpa_n=0; limpa_timer=0;
    game_over=false; pausado=false;
    shake=0; flash=0; msg_timer=0;
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;
    Parar_Celebracao();

    for(int i=0;i<N_FILA;i++) g_fila[i]=Proxima_Bag();
    Nascer_Peca();
}

/* ============================================================================
   [10] UPDATE
============================================================================ */

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.20f; p->dx*=0.98f;
        p->vida--;
    }
}

static void Update_Game(int dt){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    Update_Parts();
    Update_Celebracao();

    if(game_over||esperando||pausado) return;

    if(limpando){
        limpa_timer--;
        if(limpa_timer<=0) Colapsar_Linhas();
        return;
    }

    /* DAS/ARR pelo estado real da tecla, gerido no main */
    if(das_dir!=0){
        das_timer+=dt;
        if(das_timer>=Cfg_DasMs()){
            arr_timer+=dt;
            int arr=Cfg_ArrMs();
            while(arr_timer>=arr){ arr_timer-=arr; Mover(das_dir); }
        }
    }

    int eff=queda_ms;
    if(soft_drop){ eff=queda_ms/12; if(eff<25) eff=25; }

    acum_ms+=dt;
    while(acum_ms>=eff){
        acum_ms-=eff;
        if(Descer()){
            if(soft_drop) score+=1;
            no_chao=false; lock_timer=0;
        } else { no_chao=true; break; }
    }

    if(!Pos_Valida(g_tipo,g_rot,g_px,g_py+1)){
        no_chao=true;
        lock_timer+=dt;
        if(lock_timer>=Cfg_LockMs()) Travar_Peca();
    } else { no_chao=false; lock_timer=0; }
}

/* ============================================================================
   [11] RENDER — BLOCOS
============================================================================ */

static void Borda(int x,int y,int w,int h,uint32_t cor){
    if(w<=0||h<=0) return;
    graphics_fill_rect(x,y,w,1,cor);
    graphics_fill_rect(x,y+h-1,w,1,cor);
    graphics_fill_rect(x,y,1,h,cor);
    graphics_fill_rect(x+w-1,y,1,h,cor);
}

static void Draw_Bloco(int px,int py,int sz,uint32_t cor,bool ghost){
    if(sz<6) return;
    if(ghost){
        Borda(px+2,py+2,sz-4,sz-4,Shade(cor,-40));
        return;
    }
    graphics_fill_rect(px+1,py+1,sz-2,sz-2,cor);
    graphics_fill_rect(px+1,py+1,sz-2,3,Shade(cor,60));
    graphics_fill_rect(px+1,py+1,3,sz-2,Shade(cor,35));
    graphics_fill_rect(px+1,py+sz-4,sz-2,3,Shade(cor,-60));
    graphics_fill_rect(px+sz-4,py+1,3,sz-2,Shade(cor,-35));
    if(sz>12) graphics_fill_rect(px+5,py+5,sz-10,2,Shade(cor,25));
}

static void Draw_Mini_Cor(int ox,int oy,int tipo,int sz,uint32_t cor){
    if(tipo<0||tipo>6) return;
    int minx=4,maxx=-1,miny=4,maxy=-1;
    for(int y=0;y<4;y++)
        for(int x=0;x<4;x++)
            if(Cel_Peca(tipo,0,x,y)){
                if(x<minx)minx=x;
                if(x>maxx)maxx=x;
                if(y<miny)miny=y;
                if(y>maxy)maxy=y;
            }
    if(maxx<0) return;
    int w=(maxx-minx+1)*sz, h=(maxy-miny+1)*sz;
    int bx=ox+(4*sz-w)/2-minx*sz;
    int by=oy+(4*sz-h)/2-miny*sz;
    for(int y=0;y<4;y++)
        for(int x=0;x<4;x++)
            if(Cel_Peca(tipo,0,x,y))
                Draw_Bloco(bx+x*sz,by+y*sz,sz,cor,false);
}

static void Draw_Mini(int ox,int oy,int tipo,int sz){
    if(tipo<0||tipo>6) return;
    Draw_Mini_Cor(ox,oy,tipo,sz,Cfg_CorPeca(tipo));
}

/* ============================================================================
   [12] PAINEL
============================================================================ */

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"TETRIS",0x30D0E0,1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,0x607090,1);
    /* amostra das 7 cores no cabecalho */
    for(int k=0;k<7;k++)
        graphics_fill_rect(PX+PW-92+k*11,y-1,9,9,Cfg_CorPeca(k));
    y+=18;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=15;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"NIVEL",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),nivel);
    sys_draw_string(PX+70,y,b,0xFF9040,1);
    sys_draw_string(PX+100,y,"LINHAS",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),linhas);
    sys_draw_string(PX+160,y,b,0x50D060,1);
    y+=13;

    graphics_fill_rect(PX+12,y,PW-24,5,0x203040);
    graphics_fill_rect(PX+12,y,(PW-24)*(linhas%10)/10,5,0x50D060);
    y+=11;

    sys_draw_string(PX+12,y,"VELOCIDADE",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y,PW-24,5,0x203040);
    {
        int base=Cfg_QuedaNivel(1);
        int frac=(base-queda_ms)*100/(base-CFG_QUEDA_PISO>0?base-CFG_QUEDA_PISO:1);
        if(frac<0)frac=0; if(frac>100)frac=100;
        uint32_t cv=(frac>75)?0xE05050:((frac>45)?0xFF9040:0x50D060);
        graphics_fill_rect(PX+12,y,(PW-24)*frac/100,5,cv);
    }
    y+=13;

    sys_draw_string(PX+12,y,"COMBO",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),combo);
    sys_draw_string(PX+70,y,b,combo>1?0xFF8000:0xC0C0C0,1);
    sys_draw_string(PX+110,y,Cfg_DifNome(),0x708090,1);
    y+=16;

    if(Cfg.stats){
        sys_draw_string(PX+12,y,"ESTATISTICAS",0x8090A0,1); y+=12;
        b[0]='\0'; s_copy(b,sizeof(b),"TETRIS "); num_cat(b,sizeof(b),tetris_count);
        sys_draw_string(PX+12,y,b,0x30D0E0,1);
        b[0]='\0'; s_copy(b,sizeof(b),"T-SPIN "); num_cat(b,sizeof(b),tspin_count);
        sys_draw_string(PX+100,y,b,0xB060E0,1);
        y+=12;
        b[0]='\0'; s_copy(b,sizeof(b),"COMBO MAX "); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(PX+12,y,b,0xFF8000,1);
        b[0]='\0'; s_copy(b,sizeof(b),"PECAS "); num_cat(b,sizeof(b),pecas_total);
        sys_draw_string(PX+120,y,b,0x90A0B0,1);
        y+=16;

        sys_draw_string(PX+12,y,"PECAS POR TIPO",0x8090A0,1); y+=12;
        for(int i=0;i<7;i++){
            int col=i%2, lin=i/2;
            int bx=PX+12+col*94, by=y+lin*11;
            graphics_fill_rect(bx,by+1,7,7,Cfg_CorPeca(i));
            sys_draw_string(bx+10,by,nome_peca[i],0x90A0B0,1);
            b[0]='\0'; num_cat(b,sizeof(b),pecas_por_tipo[i]);
            sys_draw_string(bx+24,by,b,0x708090,1);
        }
        y+=4*11+10;
    } else {
        y+=8;
    }

    sys_draw_string(PX+12,y,"CONTROLES",0x8090A0,1); y+=12;
    sys_draw_string(PX+12,y,"A/D mover  W/Q girar",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"S descer   ESP hard",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"C hold     ESC pause",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"M som      R restart",0x607080,1); y+=14;

    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
}

/* ============================================================================
   [13] RENDER DO CENARIO
   
   Fundo, arena, grade, blocos fixos, ghost, peca activa, particulas,
   HOLD, PROXIMAS, molduras.
   
   NAO desenha caixas de estado nem painel — isso e do Render_Game().
   O menu chama esta funcao para ter o jogo sem os relatorios.
============================================================================ */

static void Render_Cenario(void){
    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    for(int i=0;i<8;i++){
        uint32_t c=0x040810 + (uint32_t)(i*2)*0x010102;
        graphics_fill_rect(GX, GY+i*(GH/8), GW, GH/8, c);
    }

    for(int i=0;i<8;i++){
        int fh=AH/8;
        int fy=AY+i*fh;
        if(i==7) fh=AH-7*(AH/8);
        graphics_fill_rect(AX,fy,AW,fh,0x080C18);
    }
    if(Cfg.grade){
        for(int x=0;x<=COLS;x++)
            graphics_fill_rect(AX+x*TILE,AY,1,AH,0x141C30);
        for(int y=0;y<=ROWS;y++)
            graphics_fill_rect(AX,AY+y*TILE,AW,1,0x141C30);
    }

    for(int y=0;y<ROWS;y++){
        bool na_limpa=false;
        for(int k=0;k<limpa_n;k++) if(limpa_linhas[k]==y) na_limpa=true;
        for(int x=0;x<COLS;x++){
            int t=g_arena[y][x];
            if(!t) continue;
            uint32_t cor=Cfg_CorPeca(t-1);
            if(na_limpa) cor=((limpa_timer/3)%2==0)?0xFFFFFF:Shade(cor,60);
            Draw_Bloco(AX+x*TILE+sx,AY+y*TILE+sy,TILE,cor,false);
        }
    }

    if(!game_over&&!limpando){
        uint32_t cp=Cfg_CorPeca(g_tipo);

        if(Cfg.ghost){
            for(int y=0;y<4;y++)
                for(int x=0;x<4;x++){
                    if(!Cel_Peca(g_tipo,g_rot,x,y)) continue;
                    int ay=g_ghost_y+y;
                    if(ay<0||ay>=ROWS) continue;
                    Draw_Bloco(AX+(g_px+x)*TILE+sx,AY+ay*TILE+sy,TILE,cp,true);
                }
        }
        for(int y=0;y<4;y++)
            for(int x=0;x<4;x++){
                if(!Cel_Peca(g_tipo,g_rot,x,y)) continue;
                int ay=g_py+y;
                if(ay<0||ay>=ROWS) continue;
                uint32_t c=cp;
                if(no_chao&&lock_timer>Cfg_LockMs()/2&&(tick/4)%2==0)
                    c=Shade(cp,50);
                Draw_Bloco(AX+(g_px+x)*TILE+sx,AY+ay*TILE+sy,TILE,c,false);
            }
    }

    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        ArenaRect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    Render_Celebracao();

    if(flash>0){
        uint32_t fc=(flash%2)?0xFFFFFF:0x80C0FF;
        Borda(AX,AY,AW,AH,fc);
    }

    Borda(AX-2,AY-2,AW+4,AH+4,0x405878);
    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);

    /* HOLD */
    sys_draw_string(HOLD_X,HOLD_Y-18,"HOLD  (C)",0x8090A0,1);
    graphics_fill_rect(HOLD_X,HOLD_Y,4*20,4*20,0x0A1018);
    Borda(HOLD_X,HOLD_Y,4*20,4*20,g_hold_usado?0x404050:0x506890);
    if(g_hold>=0){
        uint32_t hc=g_hold_usado?Shade(Cfg_CorPeca(g_hold),-70):Cfg_CorPeca(g_hold);
        Draw_Mini_Cor(HOLD_X,HOLD_Y,g_hold,20,hc);
    }

    {
        int ly=HOLD_Y+4*20+24;
        sys_draw_string(HOLD_X,ly,"QUEDA",0x8090A0,1); ly+=13;
        char b[48];
        b[0]='\0'; num_cat(b,sizeof(b),queda_ms); s_cat(b,sizeof(b)," ms");
        sys_draw_string(HOLD_X,ly,b,0x90A0B0,1); ly+=18;

        sys_draw_string(HOLD_X,ly,"PROXIMA",0x8090A0,1); ly+=13;
        sys_draw_string(HOLD_X,ly,nome_peca[g_fila[0]],Cfg_CorPeca(g_fila[0]),1);
        ly+=20;

        b[0]='\0'; s_copy(b,sizeof(b),"PIT ");
        num_cat(b,sizeof(b),g_hz); s_cat(b,sizeof(b)," Hz");
        sys_draw_string(HOLD_X,ly,b,0x506070,1);
    }

    /* PROXIMAS */
    sys_draw_string(NEXT_X,NEXT_Y-18,"PROXIMAS",0x8090A0,1);
    {
        int ny=NEXT_Y;
        for(int i=0;i<N_FILA;i++){
            int sz=(i==0)?18:14;
            int box=4*sz;
            graphics_fill_rect(NEXT_X,ny,box+8,box+8,0x0A1018);
            Borda(NEXT_X,ny,box+8,box+8,(i==0)?0x506890:0x304050);
            Draw_Mini(NEXT_X+4,ny+4,g_fila[i],sz);
            sys_draw_string(NEXT_X+box+16,ny+box/2-4,
                            nome_peca[g_fila[i]],Cfg_CorPeca(g_fila[i]),1);
            ny+=box+14;
        }
    }
}

/* ============================================================================
   [13b] RENDER DO JOGO — cenario + mensagens + caixas + painel
============================================================================ */

static void Render_Game(void){
    Render_Cenario();

    if(msg_timer>0 && !tt_no_menu){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    int cx=AX+AW/2, cy=AY+AH/2;

    if(tt_no_menu){
        /* nada — o menu trata do seu proprio desenho */
    }
    else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x102040);
        Borda(cx-110,cy-30,220,60,0x4080D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    }
    else if(game_over){
        char b[80];

        if(Cfg.final_rico && linhas>=50){
            /* FINAL RICO — formato Top Gear, para partidas longas */
            int bx=cx-165, by=cy-100;
            int bw=330, bh=200;

            graphics_fill_rect(bx,by,bw,bh,0x181030);
            {
                int p=(tick/8)%2;
                Borda(bx,by,bw,bh,p?0xFFD700:0xFFA030);
                Borda(bx+2,by+2,bw-4,bh-4,p?0xFFA030:0xFFD700);
                Borda(bx-2,by-2,bw+4,bh+4,0x604010);
            }
            {
                const char* tit="FIM DE JOGO";
                int tw=(int)strlen(tit)*8*2;
                uint32_t tc=(tick/10)%2?0xFFE060:0xFFD000;
                sys_draw_string(cx-tw/2,by+16,tit,tc,2);
            }
            sys_draw_string(cx-88,by+44,"BOA PARTIDA!",0x80E0A0,1);

            int ly=by+70;
            b[0]='\0'; s_copy(b,sizeof(b),"PONTOS FINAIS: ");
            num_cat(b,sizeof(b),score);
            sys_draw_string(cx-80,ly,b,0xFFFFFF,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"RECORDE: ");
            num_cat(b,sizeof(b),hiscore);
            sys_draw_string(cx-64,ly,b,0xFFD700,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"LINHAS: ");
            num_cat(b,sizeof(b),linhas);
            s_cat(b,sizeof(b),"  NIVEL ");
            num_cat(b,sizeof(b),nivel);
            sys_draw_string(cx-80,ly,b,0x50D060,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"TETRIS: ");
            num_cat(b,sizeof(b),tetris_count);
            s_cat(b,sizeof(b),"  T-SPIN ");
            num_cat(b,sizeof(b),tspin_count);
            sys_draw_string(cx-80,ly,b,0x30D0E0,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"COMBO MAXIMO: x");
            num_cat(b,sizeof(b),combo_max);
            sys_draw_string(cx-80,ly,b,0xFF8000,1); ly+=22;

            if((tick/16)%2==0)
                sys_draw_string(cx-80,ly,"R para recomecar",0xFFFF00,1);
        }
        else {
            graphics_fill_rect(cx-125,cy-60,250,120,0x301010);
            Borda(cx-125,cy-60,250,120,0xA03030);
            sys_draw_string(cx-36,cy-44,"GAME OVER",0xFFFFFF,1);
            s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
            sys_draw_string(cx-60,cy-18,b,0xFFD700,1);
            s_copy(b,sizeof(b),"LINHAS: "); num_cat(b,sizeof(b),linhas);
            sys_draw_string(cx-52,cy-2,b,0x50D060,1);
            s_copy(b,sizeof(b),"NIVEL: "); num_cat(b,sizeof(b),nivel);
            sys_draw_string(cx-44,cy+14,b,0xFF9040,1);
            sys_draw_string(cx-64,cy+38,"R para recomecar",0xFFFF00,1);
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
   [14] MENUS
   
   TT_RUNTIME.H ja entrou no topo.
   TT_MENU.H entra AQUI porque usa Render_Cenario, Borda, Shade,
   Draw_Mini_Cor, s_copy, num_cat, Tocar, Msg e tt_no_menu.
============================================================================ */
#include "TT_MENU.H"

/* ============================================================================
   [15] IPC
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
   [16] COMANDOS DISCRETOS
============================================================================ */

static void Ir_Para_Menu(void){
    Audio_Stop();
    Cfg_Salvar();
    tela_actual=TELA_MENU;
    menu_sel=1;
    tt_no_menu=1;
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
    if(k==' '){
        if(game_over){ Audio_Stop(); Novo_Jogo(); return; }
        if(pausado){ pausado=false; Msg("CONTINUANDO"); return; }
        return;
    }
}

/* ============================================================================
   [17] MAIN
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

    Detectar_Hz();
    g_tick_anterior=get_system_ticks();

    Cfg_Carregar();
    Gerar_SFX();
    Gerar_Musica();
    hda_abrir();
    Carregar_Hiscore();

    /* Cena de fundo do menu: arena vazia, peca pronta, fila montada. */
    Novo_Jogo();
    esperando=true;
    tick=0;
    msg_timer=0;

    tela_actual=TELA_MENU;
    menu_sel=0;
    tt_no_menu=1;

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
                das_dir=0; soft_drop=false;
                kb_ant=0;
            }
        }

        int dt=Delta_Ms();
        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        /* ---------------- MENUS ---------------- */
        if(tela_actual!=TELA_JOGO){
            tt_no_menu=1;

            if(focado){
                Menu_Input(kb,kb_ant);
                kb_ant=kb;
            }

            if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
                Tratar_Fechamento_Software();
                break;
            }
            tt_no_menu=(tela_actual!=TELA_JOGO)?1:0;

            Audio_Tick();
            tick++;
            Update_Celebracao();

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

        tt_no_menu=0;

        /* ---------------- JOGO ----------------
           INPUT POR ESTADO FISICO: a ultima tecla pressionada ganha,
           o DAS cancela imediatamente ao soltar. */
        if(focado){
            bool esq = (kb & KB_LEFT)!=0;
            bool dir = (kb & KB_RIGHT)!=0;
            bool esq_nova = esq && !(kb_ant & KB_LEFT);
            bool dir_nova = dir && !(kb_ant & KB_RIGHT);

            soft_drop = (kb & KB_DOWN)!=0;

            if(!game_over && !esperando && !pausado && !limpando){
                if(esq_nova){
                    Mover(-1); das_dir=-1; das_timer=0; arr_timer=0;
                } else if(dir_nova){
                    Mover(1); das_dir=1; das_timer=0; arr_timer=0;
                }

                if(das_dir==-1 && !esq){
                    if(dir){ Mover(1); das_dir=1; das_timer=0; arr_timer=0; }
                    else das_dir=0;
                }
                if(das_dir==1 && !dir){
                    if(esq){ Mover(-1); das_dir=-1; das_timer=0; arr_timer=0; }
                    else das_dir=0;
                }

                if((kb & KB_UP) && !(kb_ant & KB_UP)) Girar(1);
                if((kb & KB_Q)  && !(kb_ant & KB_Q))  Girar(-1);

                if((kb & KB_SPACE) && !(kb_ant & KB_SPACE)) Hard_Drop();
                if((kb & KB_C) && !(kb_ant & KB_C)) Fazer_Hold();
            }

            if((kb & KB_ESC) && !(kb_ant & KB_ESC)){
                if(!game_over&&!esperando){
                    pausado=!pausado;
                    if(pausado) Audio_Stop(); else aud_iniciado=0;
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
                if(rx>=AX&&rx<AX+AW&&ry>=AY&&ry<AY+AH){
                    if(game_over){ Audio_Stop(); Novo_Jogo(); }
                    else if(!pausado&&!limpando) Girar(1);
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

        Update_Game(dt);
        Flush_Grafico_Janela();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
