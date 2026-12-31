/* ============================================================================
   ARKANOID LBF v4.0 — sobre a base LBF-OS
   
   ARQUITECTURA EM TRES CAMADAS (igual ao Top Gear e Space Invaders)
   ---------------------------------------------------------------------------
   AK_CONFIG.H   limites e valores base       (compilacao)
   AK_RUNTIME.H  configuracao viva + paleta   (execucao, sem desenho)
   AK_MENU.H     menu sobre o jogo            (execucao, com desenho)
   arkanoid.c    motor do jogo
   
   ORDEM DE INCLUDE
   ---------------------------------------------------------------------------
   1. headers do sistema
   2. AK_CONFIG.H + AK_RUNTIME.H      <- no topo
   3. ... codigo do jogo ...
   4. AK_MENU.H na seccao [19]        <- depois do Render_Cenario
   
   ---------------------------------------------------------------------------
   FINAL ESTILO TOP GEAR — SO NA FASE 8
   ---------------------------------------------------------------------------
   Ao completar a ultima fase: fogo de artificio continuo, chuva de
   confetes a rodar, moldura dourada pulsante, titulo grande "CAMPEAO!"
   e painel completo de estatisticas. As fases 1-7 mantem o ecra
   simples de "FASE CONCLUIDA".
   
   ---------------------------------------------------------------------------
   AUDIO — HDA nao-blocante, orcamento por tempo real
   ---------------------------------------------------------------------------
   Blocos de 40 ms produzidos a cada 45 ms reais = 89% do consumo.
   Musica de fundo continua por tema, com baixo + arpejo.
   
   ---------------------------------------------------------------------------
   JOGABILIDADE — intacta da v3.3
   ---------------------------------------------------------------------------
   Fase 8 redesenhada: blocos largos com corredores abertos, metal so
   em pilares isolados nas bordas. Anti-loop a 150 frames.
   Fisica com 4 sub-passos, angulo conforme ponto de impacto.
   8 power-ups, THRU com duracao, varredura de tiros e drops.
   
   CONTROLES
     A/D ou setas    mover raquete
     Mouse           arrastar na arena
     ESPACO          lancar / proxima fase / atirar
     F               atirar (laser)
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
#include "AK_CONFIG.H"
#include "AK_RUNTIME.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);
extern int64_t sys_gui_get_prop(void* handle, int prop);

/* ============================================================================
   [1] CONSTANTES DE ARENA
============================================================================ */

#define APP_TITLE   CFG_NOME_JOGO " " CFG_VERSAO

#define ROWS        AK_ROWS
#define COLS        AK_COLS
#define BW          46
#define BH          20
#define BPAD        2
#define GRID_X      (GX + (GW - COLS * BW) / 2)
#define GRID_Y      (GY + 50)

#define MAX_BALLS   AK_MAX_BALLS
#define MAX_DROPS   AK_MAX_DROPS
#define MAX_SHOTS   AK_MAX_SHOTS
#define MAX_PARTS   AK_MAX_PARTS
#define MAX_AMB     AK_MAX_AMB
#define N_FASES     AK_N_FASES

#define BALL_R      5
#define PADDLE_H    12
#define PADDLE_Y    (GY + GH - 40)

#define DROP_SZ     26
#define DROP_HALF   (DROP_SZ / 2)

#define HS_FILE     CFG_HS_FILE
#define M_PI_F      3.14159265358979f

#define PASSO_TIRO  5.0f
#define PASSO_DROP  3.0f

#define THRU_FRAMES CFG_THRU_FRAMES
#define LOOP_FRAMES CFG_LOOP_FRAMES

#define MAX_FOGO    170
#define MAX_CONFETE 90

enum {
    AMB_NADA=0, AMB_ESTRELAS, AMB_AREIA, AMB_CHUVA, AMB_NEVE,
    AMB_POEIRA, AMB_GAIVOTA, AMB_BRASA
};

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
   
   Os quatro primeiros sao exigidos pelo AK_MENU.H.
============================================================================ */

static void Novo_Jogo(void);
static void Lancar_Bola(void);
static void Tratar_Fechamento_Software(void);
static void Render_Cenario(void);
static void Render_Game(void);

static void Borda(int x,int y,int w,int h,uint32_t cor);
static uint32_t Cor_Shade(uint32_t c,int delta);
static uint32_t Mistura(uint32_t a,uint32_t b,int pct);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Nova_Fase(int f);
static void Salvar_Hiscore(void);
static void Audio_Stop(void);

/* ============================================================================
   [3] TIPOS E TEMAS
============================================================================ */

typedef struct {
    int hp, maxhp;
    uint32_t cor;
    int pontos;
} Bloco;

typedef struct {
    float x,y,dx,dy;
    bool ativa, atravessa;
    int sem_progresso;
} Bola;

typedef struct { float x,y; int tipo; bool ativo; } Drop;
typedef struct { float x,y; bool ativo; } Tiro;
typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
typedef struct { float x,y,vx,vy; int tam,fase; uint32_t cor; } Ambiental;
typedef struct { float x,y,dx,dy; int vida,maxvida; uint32_t cor; } Fogo;
typedef struct { float x,y,vy,vx; int fase,tam; uint32_t cor; } Confete;

#define PU_EXPAND   0
#define PU_SHRINK   1
#define PU_MULTI    2
#define PU_LASER    3
#define PU_SLOW     4
#define PU_VIDA     5
#define PU_BONUS    6
#define PU_THRU     7
#define N_PU        8

static const char* pu_nome[N_PU] = {
    "EXPANDIR","ENCOLHER","MULTIBOLA","LASER",
    "LENTIDAO","VIDA +1","BONUS","ATRAVESSAR"
};
static const char* pu_letra[N_PU] = { "E","S","M","L","W","V","B","T" };
static const uint32_t pu_cor[N_PU] = {
    0x40C060,0xE05050,0x5090E0,0xFFA030,
    0xB070E0,0xFF6090,0xFFD740,0x40E0D0
};

static int fase = 1;

typedef struct {
    const char* nome;
    uint32_t fundo_topo, fundo_base;
    uint32_t metal_cor;
    uint32_t paddle_cor;
    uint32_t bola_cor;
    uint32_t borda_arena;
    int      bloco_estilo;
    int      amb_tipo;
    uint32_t amb_cor;
    int      tint_blocos;
    float    mus_base;
} Tema;

static const Tema g_tema[N_FASES] = {
    { "ARCADE NEON",
      0x080C18,0x141C30,0xA8A8B8,0x4080D0,0xFFFFFF,0x506890,
      0,AMB_ESTRELAS,0x8090C0,0, 220.0f },
    { "DESERTO DOURADO",
      0x2A1808,0x503818,0xC0A060,0xD09040,0xFFF0C0,0x8C7050,
      1,AMB_AREIA,0xF0D898,10, 174.6f },
    { "CIDADE NOTURNA",
      0x04060C,0x101830,0x606C80,0x5068A0,0xD8E4FF,0x38405C,
      2,AMB_CHUVA,0x90A8D0,-10, 146.8f },
    { "PLANICIE DE GELO",
      0x101C2C,0x28405C,0xA0C8E0,0x70B0E0,0xFFFFFF,0x6C90B0,
      3,AMB_NEVE,0xFFFFFF,20, 261.6f },
    { "PASSEIO ALPINO",
      0x0E1620,0x203038,0x909CA8,0x708890,0xF0E8D0,0x60687C,
      4,AMB_POEIRA,0xB8A890,0, 196.0f },
    { "CANYON VERMELHO",
      0x200E08,0x481C10,0xB07050,0xC06840,0xFFE0A0,0x8C5838,
      5,AMB_POEIRA,0xE0A070,14, 164.8f },
    { "PRAIA DE CORAL",
      0x0C2430,0x18485C,0xE0C8B8,0x40B0C0,0xFFF8E0,0x5088A0,
      6,AMB_GAIVOTA,0xF8F8FF,8, 246.9f },
    { "NUCLEO VULCANICO",
      0x180618,0x3C1038,0xD4AF37,0xA040C0,0xFFD0FF,0x7040A0,
      7,AMB_BRASA,0xFF8040,-6, 130.8f }
};

static const Tema* Tema_Actual(void){
    int f=fase;
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;
    return &g_tema[f-1];
}

/* ============================================================================
   [4] ESTADO
============================================================================ */

/* Estado de ecra lido pelo Render_Game.
   1 = menu/config activo, 0 = jogo normal. */
static int ak_no_menu = 1;

static Bloco g_blocos[ROWS][COLS];
static Bola  g_bolas[MAX_BALLS];
static Drop  g_drops[MAX_DROPS];
static Tiro  g_tiros[MAX_SHOTS];
static Particula g_parts[MAX_PARTS];
static Ambiental g_amb[MAX_AMB];
static int g_n_amb=0;

static Fogo    g_fogo[MAX_FOGO];
static Confete g_conf[MAX_CONFETE];
static bool celebrando=false;
static int  celeb_timer=0, prox_fogo=0;

static float paddle_x, paddle_w, paddle_alvo;
static bool  mouse_activo=false;

static int vidas=3, score=0, hiscore=0;
static int combo=0, combo_max=0;
static int blocos_restantes=0;

static bool laser=false, thru_ativo=false;
static int  laser_cool=0, thru_timer=0;
static float vel_base=8.4f;

static bool pausado=false, mudo=false;
static bool game_over=false, fase_pronta=false;
static bool fase_limpa=false, bola_presa=true;

static int tick=0, msg_timer=0, shake=0, flash=0;
static char msg[64]="";

static bool k_esq=false, k_dir=false, k_tiro=false, k_lanca=false;

static uint32_t rng_state=12345;

/* ============================================================================
   [5] HELPERS MATEMATICOS
============================================================================ */

static float msin(float x){
    while(x> M_PI_F) x-=2.0f*M_PI_F;
    while(x<-M_PI_F) x+=2.0f*M_PI_F;
    float x2=x*x,x3=x*x2,x5=x3*x2,x7=x5*x2;
    return x-x3/6.0f+x5/120.0f-x7/5040.0f;
}
static float mcos(float x){ return msin(x+M_PI_F*0.5f); }

static float frand(void){
    rng_state=rng_state*1103515245u+12345u;
    return (float)((rng_state>>16)&0x7FFF)/32767.0f;
}
static int rand_int(int n){
    if(n<=0) return 0;
    return (int)(frand()*(float)n)%n;
}

static float fmin(float a,float b){ return a<b?a:b; }
static float fmax(float a,float b){ return a>b?a:b; }
static float fabsf_(float a){ return a<0?-a:a; }

static int Div_Int(int num,int den,int fallback){
    if(den==0) return fallback;
    return num/den;
}

/* ============================================================================
   [6] HELPERS DE TEXTO E GRAFICOS
============================================================================ */

static void s_copy(char* out,size_t n,const char* in){
    if(!out||n==0) return;
    if(!in) in="";
    strncpy(out,in,n-1);
    out[n-1]='\0';
}
static void s_cat(char* out,size_t n,const char* in){
    if(!out||n==0||!in) return;
    size_t used=strlen(out);
    if(used>=n-1) return;
    strncat(out,in,n-used-1);
    out[n-1]='\0';
}
static void num_cat(char* out,size_t n,int v){
    char b[16];
    itoa((uint64_t)(uint32_t)v,b,10);
    s_cat(out,n,b);
}
static void Msg(const char* m){ s_copy(msg,sizeof(msg),m); msg_timer=90; }

static uint32_t Cor_Shade(uint32_t c,int delta){
    int r=(int)((c>>16)&0xFF)+delta;
    int g=(int)((c>>8)&0xFF)+delta;
    int b=(int)(c&0xFF)+delta;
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

/* ============================================================================
   [7] AUDIO — HDA NAO-BLOCANTE + MUSICA POR TEMA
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
    S_PADDLE=0, S_BLOCO, S_BLOCO_DURO, S_PAREDE, S_METAL,
    S_PERDE, S_POWERUP, S_FASE, S_LASER, S_GAMEOVER, S_BONUS, S_VIDA,
    S_FOGO, S_CAMPEAO,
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
            case S_PADDLE: case S_BLOCO: case S_PAREDE:
            case S_BLOCO_DURO: case S_METAL: case S_LASER:
                n=6500; break;
            case S_POWERUP: case S_BONUS: case S_VIDA: case S_FOGO:
                n=9000; break;
            case S_CAMPEAO: n=14000; break;
            default: n=14000; break;
        }
        if(n<4) n=4;
        if(n>SFX_MAX) n=SFX_MAX;
        sfx_frames[s]=(uint32_t)n;

        float acc=0.0f;
        for(int i=0;i<n;i++){
            float t=(float)i/(float)n;
            float env=1.0f-t;
            float freq,val;

            switch(s){
                case S_PADDLE:
                    freq=520.0f+180.0f*t;
                    env=(1.0f-t)*(1.0f-t);
                    val=msin(acc)*13000.0f*env;
                    break;
                case S_BLOCO:
                    freq=1100.0f-350.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*15000.0f*env;
                    break;
                case S_BLOCO_DURO:
                    freq=700.0f-150.0f*t;
                    val=(msin(acc)*0.6f+(frand()-0.5f)*0.4f)*13000.0f*env;
                    break;
                case S_PAREDE:
                    freq=260.0f;
                    env=(1.0f-t)*(1.0f-t);
                    val=msin(acc)*11000.0f*env;
                    break;
                case S_METAL:
                    freq=1800.0f+400.0f*msin(t*40.0f);
                    val=(msin(acc)*0.5f+msin(acc*1.41f)*0.5f)*12000.0f*env;
                    break;
                case S_LASER:
                    freq=2200.0f-1600.0f*t;
                    val=(msin(acc)*0.5f+(frand()-0.5f)*0.5f)*12000.0f*env;
                    break;
                case S_POWERUP:
                    freq=500.0f+900.0f*t;
                    val=msin(acc)*15000.0f*(1.0f-t*0.6f);
                    break;
                case S_BONUS:
                    freq=800.0f+600.0f*msin(t*25.0f);
                    val=msin(acc)*14000.0f*env;
                    break;
                case S_VIDA:
                    freq=600.0f+400.0f*t+200.0f*msin(t*18.0f);
                    val=(msin(acc)+msin(acc*1.5f)*0.4f)*12000.0f*env;
                    break;
                case S_FOGO:
                    if(t<0.10f){
                        freq=900.0f;
                        val=(frand()-0.5f)*16000.0f*(1.0f-t/0.10f);
                    } else {
                        freq=1500.0f-1100.0f*t;
                        val=(msin(acc)*0.4f+(frand()-0.5f)*0.6f)
                            *11000.0f*env*env;
                    }
                    break;
                case S_CAMPEAO:{
                    int d=(int)(t*7.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f,4.0f};
                    freq=440.0f*m[d>6?6:d];
                    float loc=(t*7.0f)-(float)d;
                    val=(msin(acc)*0.55f+msin(acc*2.0f)*0.30f
                        +msin(acc*3.0f)*0.15f)
                        *15000.0f*(1.0f-loc*0.35f)*(1.0f-t*0.25f);
                    break;}
                case S_PERDE:
                    freq=420.0f-340.0f*t;
                    if(freq<60.0f) freq=60.0f;
                    val=(msin(acc)*0.8f+(frand()-0.5f)*0.2f)*17000.0f*env;
                    break;
                case S_FASE:{
                    int d=(int)(t*6.0f);
                    float mult[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=440.0f*mult[d>5?5:d];
                    float loc=(t*6.0f)-(float)d;
                    val=msin(acc)*16000.0f*(1.0f-loc*0.5f);
                    break;}
                default:{
                    int d=(int)(t*4.0f);
                    float mult[]={1.0f,0.8f,0.65f,0.5f};
                    freq=400.0f*mult[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)
                        *17000.0f*(1.0f-loc*0.4f);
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

static void Gerar_Musica(int f){
    if(f<1) f=1; if(f>N_FASES) f=N_FASES;
    const Tema* T=&g_tema[f-1];

    static const float grau[8]={ 1.0f,1.189f,1.335f,1.498f,
                                 1.782f,2.0f,1.782f,1.498f };
    static const int seq[8][8]={
        {0,2,4,5,4,2,3,1}, {0,3,2,4,5,4,2,0},
        {0,1,3,4,6,4,3,1}, {0,4,3,2,4,5,3,0},
        {0,2,3,5,6,5,3,2}, {0,3,4,2,5,3,4,1},
        {0,2,5,4,3,5,2,0}, {0,4,6,5,4,3,2,1}
    };

    float f0=T->mus_base;
    const float sr=48000.0f;
    const int nota_frames=MUS_FRAMES/8;
    float ab=0,am=0,ah=0;

    for(int i=0;i<MUS_FRAMES;i++){
        int idx=i/nota_frames; if(idx>7) idx=7;
        int g=seq[(f-1)&7][idx];
        float fm=f0*grau[g];
        float tn=(float)(i-idx*nota_frames)/(float)nota_frames;

        float env_n;
        if(tn<0.08f)      env_n=tn/0.08f;
        else if(tn<0.20f) env_n=1.0f-(tn-0.08f)/0.12f*0.25f;
        else if(tn<0.75f) env_n=0.75f;
        else              env_n=0.75f*(1.0f-(tn-0.75f)/0.25f);
        if(env_n<0.0f) env_n=0.0f;

        float tg=(float)i/(float)MUS_FRAMES;
        float env_g=1.0f;
        if(tg<0.004f)      env_g=tg/0.004f;
        else if(tg>0.996f) env_g=(1.0f-tg)/0.004f;

        float baixo=msin(ab)*0.62f+msin(ab*3.0f)*0.20f;
        float mel=msin(am)*0.58f+msin(ah)*0.18f;

        float pulso=0.0f;
        { float fase_p=tg*32.0f; float loc=fase_p-(float)(int)fase_p;
          if(loc<0.06f) pulso=(1.0f-loc/0.06f)*0.22f; }

        float v=(baixo*0.30f+mel*env_n*0.52f+pulso*(frand()-0.5f))*env_g;
        int16_t sv=(int16_t)(v*6800.0f);
        g_musica[i*2]=sv;
        g_musica[i*2+1]=(int16_t)((int32_t)sv*92/100);

        ab+=(2.0f*M_PI_F*(f0*0.5f))/sr; if(ab>2.0f*M_PI_F)ab-=2.0f*M_PI_F;
        am+=(2.0f*M_PI_F*fm)/sr;        if(am>2.0f*M_PI_F)am-=2.0f*M_PI_F;
        ah+=(2.0f*M_PI_F*(fm*1.498f))/sr; if(ah>2.0f*M_PI_F)ah-=2.0f*M_PI_F;
    }
    mus_pos=0; mus_pronta=true;
}

static float Vol_Do_Evento(int id){
    switch(id){
        case S_PADDLE: case S_PAREDE:   return Cfg.vol_paddle  /100.0f;
        case S_BLOCO: case S_BLOCO_DURO:return Cfg.vol_bloco   /100.0f;
        case S_METAL:                   return Cfg.vol_metal   /100.0f;
        case S_POWERUP: case S_BONUS:
        case S_VIDA:                    return Cfg.vol_powerup /100.0f;
        case S_LASER:                   return Cfg.vol_laser   /100.0f;
        case S_PERDE: case S_GAMEOVER:  return Cfg.vol_perde   /100.0f;
        case S_FASE: case S_CAMPEAO:    return Cfg.vol_fase    /100.0f;
        case S_FOGO:                    return Cfg.vol_fogo    /100.0f;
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
    if(ak_no_menu)  mus_vol*=0.60f;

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
    char buf[32]; buf[0]='\0';
    num_cat(buf,sizeof(buf),hiscore);
    s_cat(buf,sizeof(buf),"\n");
    sys_fat_write(HS_FILE,buf,(uint32_t)strlen(buf));
}

/* ============================================================================
   [9] AMBIENTE
============================================================================ */

static void Init_Ambiente(void){
    const Tema* T=Tema_Actual();
    g_n_amb=0;
    if(!Cfg.ambiente||T->amb_tipo==AMB_NADA) return;

    int n;
    switch(T->amb_tipo){
        case AMB_ESTRELAS: n=40; break;
        case AMB_AREIA:    n=40; break;
        case AMB_CHUVA:    n=MAX_AMB; break;
        case AMB_NEVE:     n=48; break;
        case AMB_POEIRA:   n=30; break;
        case AMB_GAIVOTA:  n=5;  break;
        case AMB_BRASA:    n=34; break;
        default:           n=18; break;
    }
    if(n>MAX_AMB) n=MAX_AMB;
    g_n_amb=n;

    for(int i=0;i<n;i++){
        g_amb[i].x=GX+frand()*GW;
        g_amb[i].y=GY+frand()*GH;
        g_amb[i].fase=rand_int(240);
        g_amb[i].cor=T->amb_cor;

        switch(T->amb_tipo){
            case AMB_ESTRELAS:
                g_amb[i].vx=0; g_amb[i].vy=0;
                g_amb[i].tam=1+rand_int(2);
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
                g_amb[i].y=GY+8+frand()*70.0f;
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
    const Tema* T=Tema_Actual();
    if(!Cfg.ambiente||T->amb_tipo==AMB_NADA) return;

    for(int i=0;i<g_n_amb;i++){
        Ambiental* a=&g_amb[i];
        a->fase++;
        if(a->fase>=240) a->fase=0;

        switch(T->amb_tipo){
            case AMB_ESTRELAS: break;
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
                a->x+=a->vx+msin((float)a->fase*0.03f)*0.30f;
                a->y+=a->vy;
                if(a->y>GY+GH){ a->y=GY-3.0f; a->x=GX+frand()*GW; }
                break;
            case AMB_GAIVOTA:
                a->x+=a->vx;
                a->y+=msin((float)a->fase*0.02f)*0.18f;
                if(a->x<GX-30.0f) a->x=GX+GW+20.0f;
                if(a->x>GX+GW+30.0f) a->x=GX-20.0f;
                if(a->y<GY+6.0f) a->y=GY+6.0f;
                if(a->y>GY+90.0f) a->y=GY+90.0f;
                break;
            case AMB_BRASA:
                a->x+=a->vx+msin((float)a->fase*0.06f)*0.28f;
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
            case AMB_ESTRELAS:{
                int b=(int)(msin((float)a->fase*2.0f*M_PI_F/240.0f)*30.0f);
                uint32_t ec=Cor_Shade(a->cor,b);
                ArenaRect(px,py,a->tam,a->tam,ec);
                break;}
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
   [10] COMEMORACAO FINAL — estilo Top Gear
   
   Fogo de artificio continuo + confetes a rodar.
   Accionado APENAS ao completar a fase 8.
============================================================================ */

static void Explodir_Fogo(float cx,float cy){
    static const uint32_t cores[8]={
        0xFF4060,0xFFD040,0x40E080,0x40A0FF,
        0xE060FF,0xFF8030,0x60FFE0,0xFFFF80
    };
    uint32_t cor=cores[rand_int(8)];
    int n=18+rand_int(12);

    for(int k=0;k<n;k++){
        for(int i=0;i<MAX_FOGO;i++){
            if(g_fogo[i].vida>0) continue;
            float ang=(float)k*(2.0f*M_PI_F/(float)n)+frand()*0.2f;
            float spd=1.6f+frand()*2.8f;
            g_fogo[i].x=cx; g_fogo[i].y=cy;
            g_fogo[i].dx=mcos(ang)*spd;
            g_fogo[i].dy=msin(ang)*spd;
            g_fogo[i].maxvida=34+rand_int(22);
            g_fogo[i].vida=g_fogo[i].maxvida;
            g_fogo[i].cor=(k%4==0)?0xFFFFFF:cor;
            break;
        }
    }
    Tocar(S_FOGO,1);
}

static void Iniciar_Celebracao(void){
    celebrando=true;
    celeb_timer=0;
    prox_fogo=0;
    for(int i=0;i<MAX_FOGO;i++) g_fogo[i].vida=0;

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

    /* salva tripla de abertura, como no Top Gear */
    Explodir_Fogo(GX+GW*0.5f, GY+GH*0.32f);
    Explodir_Fogo(GX+GW*0.25f,GY+GH*0.42f);
    Explodir_Fogo(GX+GW*0.75f,GY+GH*0.42f);
    Tocar(S_CAMPEAO,2);
}

static void Parar_Celebracao(void){
    celebrando=false;
    for(int i=0;i<MAX_FOGO;i++) g_fogo[i].vida=0;
}

static void Update_Celebracao(void){
    if(!celebrando) return;
    celeb_timer++;

    prox_fogo--;
    if(prox_fogo<=0){
        float fx=GX+60.0f+frand()*(GW-120.0f);
        float fy=GY+50.0f+frand()*(GH*0.55f);
        Explodir_Fogo(fx,fy);
        /* explosoes duplas occasionais, mais densas que antes */
        if(rand_int(100)<45)
            Explodir_Fogo(GX+60.0f+frand()*(GW-120.0f),
                          GY+50.0f+frand()*(GH*0.55f));
        prox_fogo=18+rand_int(16);
    }

    for(int i=0;i<MAX_FOGO;i++){
        Fogo* f=&g_fogo[i];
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
        int giro=Div_Int(c->fase,10,0)%4;
        int w=(giro%2==0)?c->tam:c->tam+2;
        int h=(giro%2==0)?c->tam+2:c->tam;
        ArenaRect((int)c->x,(int)c->y,w,h,c->cor);
    }

    for(int i=0;i<MAX_FOGO;i++){
        Fogo* f=&g_fogo[i];
        if(f->vida<=0) continue;
        int px=(int)f->x, py=(int)f->y;
        float frac=(float)f->vida/(float)(f->maxvida>0?f->maxvida:1);
        int sz=(frac>0.6f)?3:((frac>0.3f)?2:1);
        uint32_t cor=f->cor;
        if(frac<0.35f) cor=Cor_Shade(cor,-70);
        ArenaRect(px,py,sz,sz,cor);
        if(frac>0.5f)
            ArenaRect(px-(int)(f->dx*1.5f),py-(int)(f->dy*1.5f),
                      1,1,Cor_Shade(cor,-50));
    }
}

/* ============================================================================
   [11] FASES
============================================================================ */

static const char* g_layout[N_FASES][ROWS] = {
    { ".............",".............","1111111111111","2222222222222",
      "aaaaaaaaaaaaa","bbbbbbbbbbbbb","ccccccccccccc",".............",NULL },

    { ".............","......3......",".....222.....","....11111....",
      "...aaaaaaa...","..bbbbbbbbb..",".ccccccccccc.","ddddddddddddd",
      ".............",NULL },

    { ".............","#...........#","#.222222222.#","#.2.......2.#",
      "#.2.aaaaa.2.#","#.2.a...a.2.#","#.2.aaaaa.2.#","#.2.......2.#",
      "#.222222222.#","#...........#",".............",NULL },

    { ".............","1.2.1.2.1.2.1",".2.1.2.1.2.1.","a.b.a.b.a.b.a",
      ".b.a.b.a.b.a.","2.3.2.3.2.3.2",".3.2.3.2.3.2.","c.d.c.d.c.d.c",
      ".d.c.d.c.d.c.",".............",NULL },

    { ".............","......#......",".....3a3.....","....3bbb3....",
      "...3ccccc3...","..3ddddddd3..","...3eeeee3...","....3fff3....",
      ".....3g3.....","......#......",".............",NULL },

    { ".............","###.###.###.#",".............",".333.333.333.",
      ".............","##.##.##.##.#",".............",".222.222.222.",
      ".............","aaa.aaa.aaa.a",".............",".bbb.bbb.bbb.",
      ".............",NULL },

    { ".............","..3.......3..","...3.....3...","..222222222..",
      ".22.22222.22.","2222222222222","2.222222222.2","2.2.......2.2",
      "...aa...aa...",".............",NULL },

    /* 8 FORTALEZA — blocos largos, corredores abertos,
       metal so em pilares isolados nas bordas */
    { ".............",
      "#...........#",
      "#.333333333.#",
      "#.333333333.#",
      "#...........#",
      "..222222222..",
      "..222222222..",
      ".............",
      "#.aaaaaaaaa.#",
      "#.bbbbbbbbb.#",
      "#...........#",
      "..ccccccccc..",
      ".............",NULL }
};

static uint32_t Cor_Letra(char c){
    switch(c){
        case 'a': return 0xE04040;
        case 'b': return 0xE0A020;
        case 'c': return 0x40C040;
        case 'd': return 0x4080E0;
        case 'e': return 0xA040D0;
        case 'f': return 0x20C0C0;
        case 'g': return 0xE060A0;
        default:  return 0xC0C0C0;
    }
}

static void Montar_Fase(int f){
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;
    const char** lay=g_layout[f-1];
    const Tema* T=&g_tema[f-1];
    blocos_restantes=0;

    for(int r=0;r<ROWS;r++){
        const char* linha=(lay[r]!=NULL)?lay[r]:".............";
        for(int c=0;c<COLS;c++){
            Bloco* b=&g_blocos[r][c];
            char ch=linha[c];
            if(!ch) ch='.';
            b->hp=0; b->maxhp=0; b->cor=0; b->pontos=0;
            if(ch=='.') continue;
            if(ch=='#'){
                b->hp=-1; b->maxhp=-1;
                b->cor=T->metal_cor;
                continue;
            }
            if(ch>='1'&&ch<='3'){
                b->hp=ch-'0'; b->maxhp=b->hp;
                uint32_t base=(b->hp==3)?0x8090B0:(b->hp==2)?0xC07030:0x40A060;
                b->cor=Cor_Shade(base,T->tint_blocos);
                b->pontos=50*b->hp;
            } else {
                b->hp=1; b->maxhp=1;
                b->cor=Cor_Shade(Cor_Letra(ch),T->tint_blocos);
                b->pontos=60;
            }
            blocos_restantes++;
        }
    }

    for(int r=0;r<ROWS;r++){
        int metal=0;
        for(int c=0;c<COLS;c++) if(g_blocos[r][c].hp<0) metal++;
        if(metal>=COLS){
            g_blocos[r][3].hp=0;
            g_blocos[r][9].hp=0;
        }
    }
}

/* ============================================================================
   [12] ENTIDADES
============================================================================ */

static void Limpar_Entidades(void){
    for(int i=0;i<MAX_BALLS;i++){
        g_bolas[i].ativa=false;
        g_bolas[i].sem_progresso=0;
    }
    for(int i=0;i<MAX_DROPS;i++) g_drops[i].ativo=false;
    for(int i=0;i<MAX_SHOTS;i++) g_tiros[i].ativo=false;
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;
}

static void Spawn_Particulas(float cx,float cy,uint32_t cor,int n){
    if(!Cfg.particulas) return;
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*3.0f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.0f;
            g_parts[i].vida=14+(int)(frand()*12.0f);
            g_parts[i].cor=cor;
            break;
        }
}

static void Reset_Bola_Presa(void){
    for(int i=0;i<MAX_BALLS;i++){
        g_bolas[i].ativa=false;
        g_bolas[i].sem_progresso=0;
    }
    g_bolas[0].ativa=true;
    g_bolas[0].x=paddle_x+paddle_w*0.5f;
    g_bolas[0].y=PADDLE_Y-BALL_R-1;
    g_bolas[0].dx=0; g_bolas[0].dy=0;
    g_bolas[0].atravessa=thru_ativo;
    g_bolas[0].sem_progresso=0;
    bola_presa=true;
    fase_pronta=true;
}

static void Lancar_Bola(void){
    if(!bola_presa) return;
    bola_presa=false;
    fase_pronta=false;
    float ang=(-0.5f+frand())*0.8f;
    g_bolas[0].dx=msin(ang)*vel_base;
    g_bolas[0].dy=-mcos(ang)*vel_base;
    g_bolas[0].sem_progresso=0;
    Tocar(S_PADDLE,0);
}

static void Nova_Fase(int f){
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;
    fase=f;
    Montar_Fase(f);
    Limpar_Entidades();
    Init_Ambiente();
    Gerar_Musica(f);
    aud_iniciado=0;

    Parar_Celebracao();

    paddle_w=(float)Cfg.paddle_w*Cfg_DifPaddle();
    if(paddle_w<46) paddle_w=46;
    if(paddle_w>200) paddle_w=200;
    paddle_x=GX+GW*0.5f-paddle_w*0.5f;
    paddle_alvo=paddle_x;
    mouse_activo=false;

    laser=false; thru_ativo=false;
    thru_timer=0; laser_cool=0; combo=0;

    vel_base=Cfg_VelBolaBase()*Cfg_DifBola()+(float)(f-1)*0.6f;
    if(vel_base>14.0f) vel_base=14.0f;

    fase_limpa=false;
    Reset_Bola_Presa();

    char m[80];
    s_copy(m,sizeof(m),"FASE ");
    num_cat(m,sizeof(m),fase);
    s_cat(m,sizeof(m)," ");
    s_cat(m,sizeof(m),g_tema[f-1].nome);
    Msg(m);
}

static void Novo_Jogo(void){
    vidas=Cfg.vidas_ini;
    score=0; combo=0; combo_max=0;
    game_over=false; pausado=false;
    shake=0; flash=0;
    k_esq=k_dir=k_tiro=k_lanca=false;
    Nova_Fase(Cfg.fase_ini);
    Msg("BOA SORTE!");
}

static void Perder_Vida(void){
    vidas--;
    combo=0; shake=12; flash=10;
    laser=false; thru_ativo=false; thru_timer=0;
    paddle_w=(float)Cfg.paddle_w*Cfg_DifPaddle();
    if(paddle_w<46) paddle_w=46;

    if(vidas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){
            hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!");
        }
    } else {
        Tocar(S_PERDE,2);
        Limpar_Entidades();
        Reset_Bola_Presa();
        Msg("VIDA PERDIDA");
    }
}

static void Spawn_Drop(float x,float y){
    float chance=0.22f*Cfg_DifDrop();
    if(frand()>chance) return;

    for(int i=0;i<MAX_DROPS;i++){
        if(g_drops[i].ativo) continue;
        g_drops[i].ativo=true;
        g_drops[i].x=x; g_drops[i].y=y;
        float r=frand();
        int t;
        if(r<0.18f)      t=PU_EXPAND;
        else if(r<0.34f) t=PU_MULTI;
        else if(r<0.50f) t=PU_LASER;
        else if(r<0.62f) t=PU_SLOW;
        else if(r<0.76f) t=PU_THRU;
        else if(r<0.86f) t=PU_SHRINK;
        else if(r<0.95f) t=PU_BONUS;
        else             t=PU_VIDA;
        g_drops[i].tipo=t;
        return;
    }
}

static void Aplicar_Powerup(int t){
    if(t<0||t>=N_PU) return;
    char m[80];
    s_copy(m,sizeof(m),pu_nome[t]);

    switch(t){
        case PU_EXPAND:
            paddle_w+=26;
            if(paddle_w>200) paddle_w=200;
            Tocar(S_POWERUP,1);
            break;
        case PU_SHRINK:
            paddle_w-=22;
            if(paddle_w<46) paddle_w=46;
            Tocar(S_BLOCO_DURO,1);
            break;
        case PU_MULTI:{
            int criadas=0;
            for(int i=0;i<MAX_BALLS&&criadas<3;i++){
                if(!g_bolas[i].ativa) continue;
                if(bola_presa&&i==0) continue;
                for(int j=0;j<MAX_BALLS;j++){
                    if(g_bolas[j].ativa) continue;
                    g_bolas[j]=g_bolas[i];
                    float ang=(frand()-0.5f)*1.2f;
                    float dx=g_bolas[i].dx, dy=g_bolas[i].dy;
                    g_bolas[j].dx=dx*mcos(ang)-dy*msin(ang);
                    g_bolas[j].dy=dx*msin(ang)+dy*mcos(ang);
                    g_bolas[j].sem_progresso=0;
                    criadas++;
                    break;
                }
            }
            Tocar(S_POWERUP,1);
            break;}
        case PU_LASER:
            laser=true;
            Tocar(S_POWERUP,1);
            break;
        case PU_SLOW:
            for(int i=0;i<MAX_BALLS;i++){
                if(!g_bolas[i].ativa) continue;
                g_bolas[i].dx*=0.72f;
                g_bolas[i].dy*=0.72f;
            }
            Tocar(S_POWERUP,1);
            break;
        case PU_VIDA:
            vidas++;
            if(vidas>CFG_VIDAS_MAX) vidas=CFG_VIDAS_MAX;
            Tocar(S_VIDA,2);
            break;
        case PU_BONUS:
            score+=500;
            Tocar(S_BONUS,1);
            break;
        case PU_THRU:
            thru_ativo=true;
            thru_timer=THRU_FRAMES;
            for(int i=0;i<MAX_BALLS;i++)
                if(g_bolas[i].ativa) g_bolas[i].atravessa=true;
            Tocar(S_POWERUP,1);
            break;
    }
    Msg(m);
}

static void Atirar(void){
    if(!laser||laser_cool>0) return;
    int feitos=0;
    for(int i=0;i<MAX_SHOTS&&feitos<2;i++){
        if(g_tiros[i].ativo) continue;
        g_tiros[i].ativo=true;
        g_tiros[i].x=paddle_x+(feitos==0?6:paddle_w-6);
        g_tiros[i].y=PADDLE_Y-4;
        feitos++;
    }
    if(feitos){ laser_cool=12; Tocar(S_LASER,0); }
}

/* ============================================================================
   [13] COLISAO E FISICA
============================================================================ */

static bool Bater_Bloco(int r,int c,float bx,float by){
    Bloco* b=&g_blocos[r][c];
    if(b->hp==0) return false;

    float cx=GRID_X+c*BW+BW*0.5f;
    float cy=GRID_Y+r*BH+BH*0.5f;

    if(b->hp<0){
        Tocar(S_METAL,0);
        Spawn_Particulas(bx,by,0xFFFFFF,3);
        return false;
    }

    b->hp--;
    if(b->hp>0){
        b->cor=Cor_Shade(b->cor,-28);
        Tocar(S_BLOCO_DURO,0);
        Spawn_Particulas(bx,by,b->cor,4);
        score+=10;
        return false;
    }

    Spawn_Particulas(cx,cy,b->cor,9);
    b->hp=0;
    blocos_restantes--;

    combo++;
    if(combo>combo_max) combo_max=combo;
    int mult=1+Div_Int(combo,4,0);
    if(mult>5) mult=5;
    score+=b->pontos*mult;

    Tocar(S_BLOCO,0);
    Spawn_Drop(cx,cy);
    return true;
}

static void Colisao_Blocos(Bola* b){
    int r0=(int)((b->y-BALL_R-GRID_Y)/BH)-1;
    int r1=(int)((b->y+BALL_R-GRID_Y)/BH)+1;
    int c0=(int)((b->x-BALL_R-GRID_X)/BW)-1;
    int c1=(int)((b->x+BALL_R-GRID_X)/BW)+1;
    if(r0<0)r0=0; if(r1>=ROWS)r1=ROWS-1;
    if(c0<0)c0=0; if(c1>=COLS)c1=COLS-1;

    for(int r=r0;r<=r1;r++)
        for(int c=c0;c<=c1;c++){
            if(g_blocos[r][c].hp==0) continue;

            float bx=GRID_X+c*BW+BPAD;
            float by=GRID_Y+r*BH+BPAD;
            float bw=BW-BPAD*2;
            float bh=BH-BPAD*2;

            if(b->x+BALL_R<=bx||b->x-BALL_R>=bx+bw) continue;
            if(b->y+BALL_R<=by||b->y-BALL_R>=by+bh) continue;

            bool destruiu=Bater_Bloco(r,c,b->x,b->y);
            if(destruiu) b->sem_progresso=0;
            if(b->atravessa&&destruiu) continue;

            float ox=fmin(b->x+BALL_R,bx+bw)-fmax(b->x-BALL_R,bx);
            float oy=fmin(b->y+BALL_R,by+bh)-fmax(b->y-BALL_R,by);

            if(ox<oy){ b->dx=-b->dx; b->x+=(b->dx>0)?ox:-ox; }
            else     { b->dy=-b->dy; b->y+=(b->dy>0)?oy:-oy; }
            return;
        }
}

static void Desviar_Bola(Bola* b){
    float ang=(frand()-0.5f)*1.0f;
    float dx=b->dx, dy=b->dy;
    float nx=dx*mcos(ang)-dy*msin(ang);
    float ny=dx*msin(ang)+dy*mcos(ang);

    float mag=fabsf_(dx)+fabsf_(dy);
    if(mag<1.0f) mag=vel_base;

    if(fabsf_(ny)<mag*0.35f){
        ny=(ny>=0.0f?1.0f:-1.0f)*mag*0.45f;
        float resto=mag-fabsf_(ny);
        nx=(nx>=0.0f?1.0f:-1.0f)*resto;
    }

    b->dx=nx; b->dy=ny;
    b->sem_progresso=0;
}

static void Update_Bolas(void){
    int ativas=0;

    for(int i=0;i<MAX_BALLS;i++){
        Bola* b=&g_bolas[i];
        if(!b->ativa) continue;

        if(bola_presa&&i==0){
            b->x=paddle_x+paddle_w*0.5f;
            b->y=PADDLE_Y-BALL_R-1;
            b->sem_progresso=0;
            ativas++;
            continue;
        }

        b->sem_progresso++;
        if(b->sem_progresso>LOOP_FRAMES){
            Desviar_Bola(b);
            Spawn_Particulas(b->x,b->y,0xFFE080,4);
        }

        int passos=4;
        float pdx=b->dx/(float)passos;
        float pdy=b->dy/(float)passos;

        for(int s=0;s<passos;s++){
            b->x+=pdx; b->y+=pdy;

            if(b->x-BALL_R<=GX){
                b->x=GX+BALL_R;
                b->dx=fabsf_(b->dx); pdx=fabsf_(pdx);
                Tocar(S_PAREDE,0);
            } else if(b->x+BALL_R>=GX+GW){
                b->x=GX+GW-BALL_R;
                b->dx=-fabsf_(b->dx); pdx=-fabsf_(pdx);
                Tocar(S_PAREDE,0);
            }
            if(b->y-BALL_R<=GY){
                b->y=GY+BALL_R;
                b->dy=fabsf_(b->dy); pdy=fabsf_(pdy);
                Tocar(S_PAREDE,0);
            }

            if(b->dy>0 &&
               b->y+BALL_R>=PADDLE_Y && b->y-BALL_R<=PADDLE_Y+PADDLE_H &&
               b->x>=paddle_x-BALL_R && b->x<=paddle_x+paddle_w+BALL_R){

                b->y=PADDLE_Y-BALL_R;
                float hit=(b->x-(paddle_x+paddle_w*0.5f))/(paddle_w*0.5f);
                if(hit<-1.0f)hit=-1.0f;
                if(hit> 1.0f)hit= 1.0f;

                float ang=hit*1.05f;
                float spd=vel_base;
                float atual=fabsf_(b->dx)+fabsf_(b->dy);
                if(atual<vel_base*1.6f) spd=atual*0.52f+0.25f;
                if(spd<vel_base) spd=vel_base;
                if(spd>15.0f) spd=15.0f;

                b->dx=msin(ang)*spd;
                b->dy=-mcos(ang)*spd;
                pdx=b->dx/(float)passos;
                pdy=b->dy/(float)passos;

                combo=0;
                b->sem_progresso=0;
                Tocar(S_PADDLE,0);
            }

            Colisao_Blocos(b);
        }

        if(!b->ativa) continue;
        if(b->y-BALL_R>GY+GH){ b->ativa=false; continue; }
        ativas++;
    }

    if(ativas==0&&!game_over&&!fase_limpa) Perder_Vida();
}

static void Update_Drops(void){
    for(int i=0;i<MAX_DROPS;i++){
        Drop* d=&g_drops[i];
        if(!d->ativo) continue;

        float y_ini=d->y;
        float y_fim=d->y+2.6f;
        float dist=y_fim-y_ini;
        int np=(int)(dist/PASSO_DROP)+1;
        if(np<1)np=1;
        bool apanhado=false;

        for(int s=1;s<=np&&!apanhado;s++){
            float yy=y_ini+dist*(float)s/(float)np;
            if(yy+DROP_HALF>=PADDLE_Y && yy-DROP_HALF<=PADDLE_Y+PADDLE_H &&
               d->x+DROP_HALF>=paddle_x && d->x-DROP_HALF<=paddle_x+paddle_w){
                d->ativo=false;
                Aplicar_Powerup(d->tipo);
                apanhado=true;
            }
        }
        if(apanhado) continue;

        d->y=y_fim;
        if(d->y-DROP_HALF>GY+GH) d->ativo=false;
    }
}

static void Update_Tiros(void){
    if(laser_cool>0) laser_cool--;

    for(int i=0;i<MAX_SHOTS;i++){
        Tiro* t=&g_tiros[i];
        if(!t->ativo) continue;

        float y_ini=t->y;
        float y_fim=t->y-9.0f;
        float dist=y_ini-y_fim;
        int np=(int)(dist/PASSO_TIRO)+1;
        if(np<1)np=1;
        bool consumido=false;

        for(int s=1;s<=np&&!consumido;s++){
            float yy=y_ini-dist*(float)s/(float)np;
            if(yy<GY){ consumido=true; break; }

            int c=(int)((t->x-GRID_X)/BW);
            int r=(int)((yy-GRID_Y)/BH);
            if(r<0||r>=ROWS||c<0||c>=COLS) continue;
            if(g_blocos[r][c].hp==0) continue;

            Bater_Bloco(r,c,t->x,yy);
            consumido=true;
        }

        if(consumido){ t->ativo=false; continue; }
        t->y=y_fim;
        if(t->y<GY) t->ativo=false;
    }
}

static void Update_Particulas(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.22f;
        p->vida--;
    }
}

static void Update_Paddle(void){
    float vel=Cfg_VelPaddle();

    if(k_esq||k_dir){
        if(k_esq) paddle_x-=vel;
        if(k_dir) paddle_x+=vel;
        paddle_alvo=paddle_x+paddle_w*0.5f;
    } else if(mouse_activo){
        float alvo=paddle_alvo-paddle_w*0.5f;
        float dif=alvo-paddle_x;
        if(dif>vel)dif=vel;
        if(dif<-vel)dif=-vel;
        paddle_x+=dif;
    }

    if(paddle_x<GX+2) paddle_x=GX+2;
    if(paddle_x+paddle_w>GX+GW-2) paddle_x=GX+GW-2-paddle_w;
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;

    Update_Particulas();
    Update_Ambiente();
    Update_Celebracao();

    if(pausado||game_over||fase_limpa) return;

    if(thru_ativo){
        thru_timer--;
        if(thru_timer<=0){
            thru_ativo=false;
            for(int i=0;i<MAX_BALLS;i++) g_bolas[i].atravessa=false;
            Msg("ATRAVESSAR EXPIROU");
        }
    }

    Update_Paddle();

    if(k_lanca&&bola_presa) Lancar_Bola();
    if(k_tiro) Atirar();

    Update_Bolas();
    Update_Drops();
    Update_Tiros();

    if(blocos_restantes<=0&&!fase_limpa){
        fase_limpa=true;
        score+=1000+vidas*200;
        Tocar(S_FASE,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }

        /* FINAL RICO — so na ultima fase */
        if(fase>=N_FASES && Cfg.final_rico){
            Iniciar_Celebracao();
            Msg("CAMPEAO DO ARKANOID!");
        } else {
            Msg("FASE CONCLUIDA!");
        }
    }
}

/* ============================================================================
   [14] RENDER — BLOCOS POR TEMA
============================================================================ */

static void Draw_Bloco(int x,int y,int w,int h,uint32_t cor,int hp,int maxhp,
                       int estilo)
{
    switch(estilo){

    case 0:
        graphics_fill_rect(x,y,w,h,cor);
        graphics_fill_rect(x,y,w,2,Cor_Shade(cor,60));
        graphics_fill_rect(x,y,2,h,Cor_Shade(cor,38));
        graphics_fill_rect(x,y+h-2,w,2,Cor_Shade(cor,-58));
        graphics_fill_rect(x+w-2,y,2,h,Cor_Shade(cor,-38));
        graphics_fill_rect(x+4,y+4,w-8,h-8,Cor_Shade(cor,-22));
        graphics_fill_rect(x+5,y+5,w-10,2,Cor_Shade(cor,30));
        break;

    case 1:
        graphics_fill_rect(x,y,w,h,cor);
        for(int k=0;k<3;k++){
            int yy=y+2+k*5;
            if(yy+3>y+h-2) break;
            graphics_fill_rect(x+2,yy,w-4,3,Cor_Shade(cor,(k%2)?14:-14));
        }
        graphics_fill_rect(x,y,w,2,Cor_Shade(cor,50));
        graphics_fill_rect(x,y+h-2,w,2,Cor_Shade(cor,-50));
        graphics_fill_rect(x+8,y+6,5,1,Cor_Shade(cor,-32));
        break;

    case 2:
        graphics_fill_rect(x,y,w,h,cor);
        graphics_fill_rect(x,y,w,2,Cor_Shade(cor,45));
        graphics_fill_rect(x,y+h-2,w,2,Cor_Shade(cor,-48));
        graphics_fill_rect(x+w/2-1,y+2,1,h-4,Cor_Shade(cor,-35));
        {
            int aceso=Div_Int(tick,20,0)%3;
            for(int k=0;k<3;k++){
                int wx=x+5+k*13;
                if(wx+7>x+w-3) break;
                uint32_t jc=(k==aceso)?0xFFE080:Cor_Shade(cor,-40);
                graphics_fill_rect(wx,y+5,7,5,jc);
                graphics_fill_rect(wx,y+12,7,3,Cor_Shade(cor,-30));
            }
        }
        break;

    case 3:
        graphics_fill_rect(x,y,w,h,cor);
        for(int k=0;k<w;k+=5)
            graphics_fill_rect(x+k,y+2+(k%7),3,3,
                               Mistura(Cor_Shade(cor,55),cor,
                                       Div_Int(k*100,(w>0?w:1),0)));
        graphics_fill_rect(x,y,w,2,Cor_Shade(cor,65));
        graphics_fill_rect(x,y,2,h,Mistura(Cor_Shade(cor,45),cor,30));
        graphics_fill_rect(x,y+h-2,w,2,Cor_Shade(cor,-42));
        graphics_fill_rect(x+6,y+4,7,1,0xFFFFFF);
        graphics_fill_rect(x+w-16,y+h-6,6,1,Cor_Shade(cor,75));
        break;

    case 4:
        graphics_fill_rect(x,y,w,h,cor);
        graphics_fill_rect(x,y,w,2,Cor_Shade(cor,45));
        graphics_fill_rect(x,y+h-2,w,2,Cor_Shade(cor,-48));
        graphics_fill_rect(x+4,y+5,14,1,Cor_Shade(cor,28));
        graphics_fill_rect(x+17,y+6,1,6,Cor_Shade(cor,28));
        graphics_fill_rect(x+12,y+11,16,1,Cor_Shade(cor,-28));
        graphics_fill_rect(x+8,y+8,2,2,Cor_Shade(cor,38));
        graphics_fill_rect(x+w-12,y+4,2,2,Cor_Shade(cor,-28));
        break;

    case 5:
        graphics_fill_rect(x,y,w,h,cor);
        for(int k=0;k<4;k++){
            int yy=y+2+k*4;
            if(yy+2>y+h-2) break;
            graphics_fill_rect(x+2,yy,w-4,2,Cor_Shade(cor,(k%2)?18:-16));
        }
        graphics_fill_rect(x,y,w,2,Cor_Shade(cor,55));
        graphics_fill_rect(x,y+h-2,w,2,Cor_Shade(cor,-52));
        graphics_fill_rect(x+14,y+2,1,h-4,Cor_Shade(cor,-32));
        graphics_fill_rect(x+w-14,y+4,1,h-8,Cor_Shade(cor,-24));
        break;

    case 6:
        graphics_fill_rect(x,y,w,h,cor);
        graphics_fill_rect(x,y,w,2,Cor_Shade(cor,52));
        graphics_fill_rect(x,y+h-2,w,2,Cor_Shade(cor,-42));
        graphics_fill_rect(x+5,y+5,6,5,Cor_Shade(cor,-22));
        graphics_fill_rect(x+6,y+4,4,7,Cor_Shade(cor,-22));
        graphics_fill_rect(x+w-16,y+8,7,5,Cor_Shade(cor,24));
        graphics_fill_rect(x+w-15,y+7,5,7,Cor_Shade(cor,24));
        graphics_fill_rect(x+w/2-3,y+4,6,2,0xF8F0E8);
        graphics_fill_rect(x+w/2-2,y+3,4,4,0xF8F0E8);
        break;

    default:
        graphics_fill_rect(x,y,w,h,cor);
        graphics_fill_rect(x,y,w,2,Cor_Shade(cor,50));
        graphics_fill_rect(x,y+h-2,w,2,Cor_Shade(cor,-48));
        {
            int pulso=Div_Int(tick,14,0)%3;
            uint32_t vc=(pulso==0)?0xC050A0:(pulso==1)?0xE070C0:0x904078;
            graphics_fill_rect(x+6,y+3,1,h-6,vc);
            graphics_fill_rect(x+7,y+h/2,w-20,1,vc);
            graphics_fill_rect(x+w-12,y+5,1,h-9,vc);
            graphics_fill_rect(x+w/2,y+3,6,1,Cor_Shade(vc,-30));
        }
        graphics_fill_rect(x+3,y+3,6,1,Cor_Shade(cor,75));
        break;
    }

    if(maxhp>1&&hp<maxhp){
        uint32_t esc=Cor_Shade(cor,-75);
        int n=maxhp-hp;
        for(int k=0;k<n&&k<2;k++){
            int lx=x+10+k*16;
            if(lx+5>x+w-3) break;
            graphics_fill_rect(lx,y+4,2,h-8,esc);
            graphics_fill_rect(lx+3,y+6,2,h-12,esc);
        }
    }
    if(maxhp<0){
        graphics_fill_rect(x+4,y+4,w-8,2,Cor_Shade(cor,75));
        graphics_fill_rect(x+4,y+h-6,w-8,1,Cor_Shade(cor,-45));
        graphics_fill_rect(x+3,y+h/2-1,3,3,Cor_Shade(cor,-50));
        graphics_fill_rect(x+w-6,y+h/2-1,3,3,Cor_Shade(cor,-50));
    }
}

static void Draw_Drop(int cx,int cy,int tipo){
    if(tipo<0||tipo>=N_PU) return;
    uint32_t cor=pu_cor[tipo];
    int x=cx-DROP_HALF;
    int y=cy-DROP_HALF;

    graphics_fill_rect(x,y,DROP_SZ,DROP_SZ,cor);
    graphics_fill_rect(x,y,DROP_SZ,3,Cor_Shade(cor,70));
    graphics_fill_rect(x,y,3,DROP_SZ,Cor_Shade(cor,40));
    graphics_fill_rect(x,y+DROP_SZ-3,DROP_SZ,3,Cor_Shade(cor,-60));
    graphics_fill_rect(x+DROP_SZ-3,y,3,DROP_SZ,Cor_Shade(cor,-40));

    int pulso=Div_Int(tick,8,0)%2;
    Borda(x-1,y-1,DROP_SZ+2,DROP_SZ+2,
          pulso?Cor_Shade(cor,90):Cor_Shade(cor,-45));

    graphics_fill_rect(x+7,y+7,DROP_SZ-14,DROP_SZ-14,Cor_Shade(cor,55));
    sys_draw_string(x+9,y+9,pu_letra[tipo],0x101018,1);
}

/* ============================================================================
   [15] PAINEL
============================================================================ */

static void Render_Painel(void){
    const Tema* T=Tema_Actual();

    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"ARKANOID",0xFFD700,1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,0x607090,1);
    graphics_fill_rect(PX+PW-34,y-1,22,10,Cfg_CorPaddle());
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

    sys_draw_string(PX+12,y,"FASE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),fase);
    s_cat(b,sizeof(b)," / "); num_cat(b,sizeof(b),N_FASES);
    s_cat(b,sizeof(b),"  "); s_cat(b,sizeof(b),Cfg_DifNome());
    sys_draw_string(PX+12,y,b,0x00E0FF,1); y+=16;

    sys_draw_string(PX+12,y,"VIDAS",0x8090A0,1); y+=12;
    for(int i=0;i<vidas&&i<CFG_VIDAS_MAX;i++)
        graphics_fill_rect(PX+12+i*14,y,10,8,Cfg_CorPaddle());
    y+=16;

    sys_draw_string(PX+12,y,"COMBO",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),combo);
    if(combo>=4){
        int mult=1+Div_Int(combo,4,0); if(mult>5)mult=5;
        s_cat(b,sizeof(b),"  x"); num_cat(b,sizeof(b),mult);
    }
    sys_draw_string(PX+12,y,b,combo>=4?0xFF8000:0xC0C0C0,1); y+=16;

    sys_draw_string(PX+12,y,"TIJOLOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),blocos_restantes);
    sys_draw_string(PX+12,y,b,0xC0C0C0,1); y+=16;

    sys_draw_string(PX+12,y,"ATIVOS",0x8090A0,1); y+=13;
    int ny=y;
    if(laser){ sys_draw_string(PX+12,ny,"LASER",0xFFA030,1); ny+=11; }
    if(thru_ativo){
        sys_draw_string(PX+12,ny,"ATRAVESSA",0x40E0D0,1); ny+=11;
        graphics_fill_rect(PX+12,ny,PW-24,4,0x203040);
        int w=Div_Int((PW-24)*thru_timer,THRU_FRAMES,0);
        if(w>PW-24)w=PW-24;
        if(w<0)w=0;
        graphics_fill_rect(PX+12,ny,w,4,0x40E0D0);
        ny+=8;
    }
    if(ny==y){ sys_draw_string(PX+12,ny,"(nenhum)",0x506070,1); ny+=11; }
    y=ny+10;

    sys_draw_string(PX+12,y,"POWER-UPS",0x8090A0,1); y+=13;
    for(int i=0;i<N_PU;i++){
        graphics_fill_rect(PX+12,y,11,10,pu_cor[i]);
        Borda(PX+12,y,11,10,Cor_Shade(pu_cor[i],60));
        sys_draw_string(PX+14,y+1,pu_letra[i],0x101018,1);
        sys_draw_string(PX+28,y+1,pu_nome[i],0x90A0B0,1);
        y+=11;
    }

    y+=8;
    sys_draw_string(PX+12,y,"A/D mover  ESP lanca",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"F tiro  ESC pause",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"M som  R restart",0x607080,1); y+=13;
    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
}

/* ============================================================================
   [16] RENDER DO CENARIO
   
   Fundo, blocos, particulas, drops, tiros, raquete, bolas, ambiente,
   comemoracao, moldura. NAO desenha caixas de estado nem painel.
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
        int fh=Div_Int(GH,10,56);
        int fy=GY+i*fh;
        if(i==9) fh=GH-9*Div_Int(GH,10,56);
        graphics_fill_rect(GX,fy,GW,fh,
                           Mistura(T->fundo_topo,T->fundo_base,Div_Int(i*100,9,0)));
    }

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            Bloco* b=&g_blocos[r][c];
            if(b->hp==0) continue;
            Draw_Bloco(GRID_X+c*BW+BPAD+sx,GRID_Y+r*BH+BPAD+sy,
                       BW-BPAD*2,BH-BPAD*2,b->cor,b->hp,b->maxhp,
                       T->bloco_estilo);
        }

    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=(p->vida>10)?3:2;
        ArenaRect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    for(int i=0;i<MAX_DROPS;i++){
        Drop* d=&g_drops[i];
        if(!d->ativo) continue;
        Draw_Drop((int)d->x+sx,(int)d->y+sy,d->tipo);
    }

    for(int i=0;i<MAX_SHOTS;i++){
        Tiro* t=&g_tiros[i];
        if(!t->ativo) continue;
        graphics_fill_rect((int)t->x-1+sx,(int)t->y+sy,3,10,0xFFE040);
        graphics_fill_rect((int)t->x+sx,(int)t->y+2+sy,1,6,0xFFFFFF);
    }

    /* raquete — cor escolhida no menu */
    int px=(int)paddle_x+sx, py=PADDLE_Y+sy;
    int pw=(int)paddle_w;
    uint32_t base=laser?0xFFA030:Cfg_CorPaddle();
    graphics_fill_rect(px,py,pw,PADDLE_H,base);
    graphics_fill_rect(px,py,pw,3,Cor_Shade(base,70));
    graphics_fill_rect(px,py+PADDLE_H-3,pw,3,Cor_Shade(base,-60));
    graphics_fill_rect(px+2,py+3,4,PADDLE_H-6,0xE0E0E0);
    graphics_fill_rect(px+pw-6,py+3,4,PADDLE_H-6,0xE0E0E0);
    if(laser){
        graphics_fill_rect(px+4,py-4,4,4,0xFFE040);
        graphics_fill_rect(px+pw-8,py-4,4,4,0xFFE040);
    }

    for(int i=0;i<MAX_BALLS;i++){
        Bola* b=&g_bolas[i];
        if(!b->ativa) continue;
        int bx=(int)b->x-BALL_R+sx, by=(int)b->y-BALL_R+sy;
        uint32_t cb=b->atravessa?0x00FFD0:T->bola_cor;
        graphics_fill_rect(bx+1,by,BALL_R*2-2,BALL_R*2,cb);
        graphics_fill_rect(bx,by+1,BALL_R*2,BALL_R*2-2,cb);
        graphics_fill_rect(bx+2,by+2,3,3,0xFFFFFF);
    }

    Render_Ambiente();
    Render_Celebracao();

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
        Borda(GX+1,GY+1,GW-2,GH-2,fc);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,T->borda_arena);
    Borda(GX-1,GY-1,GW+2,GH+2,Cor_Shade(T->borda_arena,-40));
}

/* ============================================================================
   [17] RENDER DO JOGO — cenario + mensagens + caixas + painel
   
   O FINAL DA FASE 8 usa o mesmo formato do Top Gear: caixa grande,
   moldura dourada pulsante, titulo escala 3, cinco estatisticas.
============================================================================ */

static void Render_Game(void){
    Render_Cenario();

    if(msg_timer>0&&!ak_no_menu){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    int cx=GX+GW/2, cy=GY+GH/2;

    /* as caixas so aparecem fora do menu */
    if(ak_no_menu){
        /* nada — o menu trata do seu proprio desenho */
    }
    else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x102040);
        Borda(cx-110,cy-30,220,60,0x4080D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    }
    else if(game_over){
        graphics_fill_rect(cx-150,cy-50,300,100,0x301010);
        Borda(cx-150,cy-50,300,100,0xA03030);
        sys_draw_string(cx-36,cy-34,"GAME OVER",0xFFFFFF,1);
        char b[64];
        b[0]='\0';
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-10,b,0xFFD700,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"COMBO MAX: "); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(cx-68,cy+6,b,0xC0C0C0,1);
        sys_draw_string(cx-104,cy+28,"ESPACO ou R para recomecar",0xFFFF00,1);
    }
    else if(fase_limpa){
        char b[80];

        if(fase>=N_FASES && Cfg.final_rico){
            /* ======================================================
               FINAL ESTILO TOP GEAR — so na fase 8
            ====================================================== */
            int bx=cx-185, by=cy-100;
            int bw=370, bh=200;

            graphics_fill_rect(bx,by,bw,bh,0x181030);
            {
                int p=Div_Int(tick,8,0)%2;
                Borda(bx,by,bw,bh,p?0xFFD700:0xFFA030);
                Borda(bx+2,by+2,bw-4,bh-4,p?0xFFA030:0xFFD700);
                Borda(bx-2,by-2,bw+4,bh+4,0x604010);
            }
            {
                const char* tit="CAMPEAO!";
                int tw=(int)strlen(tit)*8*3;
                uint32_t tc=(Div_Int(tick,10,0)%2)?0xFFE060:0xFFD000;
                sys_draw_string(cx-tw/2,by+14,tit,tc,3);
            }
            sys_draw_string(cx-104,by+48,"MUNDIAL DE ARKANOID",0xFFD020,1);
            sys_draw_string(cx-108,by+64,"As 8 fases conquistadas!",0x80E0A0,1);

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

            if(Div_Int(tick,16,0)%2==0)
                sys_draw_string(cx-100,ly,"ESPACO para jogar de novo",0xFFFF00,1);
        }
        else {
            /* fases 1-7: ecra simples, como antes */
            graphics_fill_rect(cx-165,cy-56,330,112,0x103010);
            Borda(cx-165,cy-56,330,112,0x30A030);
            sys_draw_string(cx-56,cy-40,"FASE CONCLUIDA",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"BONUS: "); num_cat(b,sizeof(b),1000+vidas*200);
            sys_draw_string(cx-52,cy-14,b,0xFFD700,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"PROXIMO: ");
            if(fase<N_FASES) s_cat(b,sizeof(b),g_tema[fase].nome);
            sys_draw_string(cx-120,cy+4,b,0x60C0E0,1);
            sys_draw_string(cx-104,cy+30,"ESPACO para a proxima fase",0xFFFF00,1);
        }
    }
    else if(fase_pronta){
        sys_draw_string(cx-88,PADDLE_Y-40,
                        "ESPACO para lancar a bola",0x90C0FF,1);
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
   [18] IPC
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
   [19] MENUS
   
   AK_RUNTIME.H ja entrou no topo.
   AK_MENU.H entra AQUI porque usa Render_Cenario, Borda, Cor_Shade,
   s_copy, num_cat e ak_no_menu.
============================================================================ */
#include "AK_MENU.H"

/* ============================================================================
   [20] COMANDOS DISCRETOS
============================================================================ */

static void Ir_Para_Menu(void){
    Audio_Stop();
    Cfg_Salvar();
    tela_actual=TELA_MENU;
    menu_sel=1;
    ak_no_menu=1;
}

static void Tratar_Tecla(unsigned char k){
    if(k==0) return;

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
    if(k=='m'||k=='M'){
        mudo=!mudo;
        if(mudo) Audio_Stop(); else aud_iniciado=0;
        Msg(mudo?"SOM DESLIGADO":"SOM LIGADO");
        return;
    }
    if(k=='r'||k=='R'){ Audio_Stop(); Novo_Jogo(); return; }
}

/* ============================================================================
   [21] MAIN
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

    /* Cena de fundo do menu: fase inicial montada, bola presa. */
    Novo_Jogo();
    tick=0;
    msg_timer=0;

    tela_actual=TELA_MENU;
    menu_sel=0;
    ak_no_menu=1;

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
                k_esq=k_dir=k_tiro=k_lanca=false;
                mouse_activo=false;
                kb_ant=0;
            }
        }

        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        /* ---------------- MENUS ---------------- */
        if(tela_actual!=TELA_JOGO){
            ak_no_menu=1;

            if(focado){
                Menu_Input(kb,kb_ant);
                kb_ant=kb;
            }

            if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
                Tratar_Fechamento_Software();
                break;
            }
            ak_no_menu=(tela_actual!=TELA_JOGO)?1:0;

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

        ak_no_menu=0;

        /* ---------------- JOGO ---------------- */
        if(focado){
            k_esq   =(kb&KB_LEFT)!=0;
            k_dir   =(kb&KB_RIGHT)!=0;
            k_lanca =(kb&KB_SPACE)!=0;
            k_tiro  =(kb&KB_F)!=0||(kb&KB_SPACE)!=0;

            if((kb&KB_ESC)&&!(kb_ant&KB_ESC)){
                if(!game_over&&!fase_limpa){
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

                if(rx>=GX&&rx<GX+GW&&ry>=GY&&ry<GY+GH){
                    if(game_over){ Audio_Stop(); Novo_Jogo(); }
                    else if(fase_limpa){
                        Audio_Stop();
                        if(fase>=N_FASES) Novo_Jogo();
                        else Nova_Fase(fase+1);
                    }
                    else if(!pausado){
                        paddle_alvo=(float)rx;
                        mouse_activo=true;
                        if(bola_presa) Lancar_Bola();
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
            mouse_activo=false;
        }

        Update_Game();
        Flush_Grafico_Janela();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
