/* ============================================================================
   SPACE INVADERS LBF v4.0 — sobre a base LBF-OS
   
   ARQUITECTURA EM TRES CAMADAS (igual ao Top Gear v5.4)
   ---------------------------------------------------------------------------
   SI_CONFIG.H   limites e valores base       (compilacao)
   SI_RUNTIME.H  configuracao viva + paleta   (execucao, sem desenho)
   SI_MENU.H     menu sobre o jogo            (execucao, com desenho)
   space.c       motor do jogo
   
   ORDEM DE INCLUDE
   ---------------------------------------------------------------------------
   1. headers do sistema
   2. SI_CONFIG.H + SI_RUNTIME.H      <- no topo
   3. ... codigo do jogo ...
   4. SI_MENU.H na seccao [18]        <- depois do Render_Cenario
   
   ---------------------------------------------------------------------------
   AUDIO — HDA nao-blocante, orcamento por tempo real
   ---------------------------------------------------------------------------
   Blocos de 40 ms produzidos a cada 45 ms reais = 89% do consumo.
   O ring esvazia devagar, latencia ~20 ms, eventos nitidos sem eco.
   Envio nunca dorme: se o ring recusa, descarta e retorna.
   Musica de fundo continua por sector, com baixo + arpejo.
   
   ---------------------------------------------------------------------------
   JOGABILIDADE — intacta da v3.0
   ---------------------------------------------------------------------------
   Input por estado fisico (uma syscall por frame).
   Colisao de tiros com varredura em passos de 6 px.
   Tiro continuo em cadencia ao segurar ESPACO.
   8 ondas com atmosfera propria, 4 tipos de alien, UFO,
   4 barreiras, 6 power-ups, combo com multiplicador.
   
   ---------------------------------------------------------------------------
   CONTROLES
     A/D ou setas    mover
     ESPACO / W      atirar (segure para cadencia)
     Mouse           arrastar na arena move a nave
     ESC             pause / voltar
     M               mute      R reiniciar
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

/* --- camada de configuracao: limites primeiro, estado vivo depois --- */
#include "SI_CONFIG.H"
#include "SI_RUNTIME.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);
extern int64_t sys_gui_get_prop(void* handle, int prop);

/* ============================================================================
   [1] CONSTANTES DE ARENA (derivadas da geometria do config)
============================================================================ */

#define APP_TITLE   CFG_NOME_JOGO " " CFG_VERSAO

#define AROWS       SI_AROWS
#define ACOLS       SI_ACOLS
#define AW          30
#define AH          22
#define CELL_W      42
#define CELL_H      32
#define GRID_X0     (GX + (GW - ACOLS * CELL_W) / 2)
#define GRID_Y0     (GY + 60)

#define NAVE_W      34
#define NAVE_H      16
#define NAVE_Y      (GY + GH - 46)

#define MAX_TIROS   SI_MAX_TIROS
#define MAX_BOMBAS  SI_MAX_BOMBAS
#define MAX_DROPS   SI_MAX_DROPS
#define MAX_PARTS   SI_MAX_PARTS
#define MAX_ESTRELAS SI_MAX_ESTRELAS

#define N_ONDAS     SI_N_ONDAS

#define N_BARREIRAS SI_N_BARREIRAS
#define BAR_CX      11
#define BAR_CY      6
#define BAR_BLK     5

#define HS_FILE     CFG_HS_FILE

#define M_PI_F      3.14159265358979f
#define PASSO_VAR   6.0f

#define MAX_ROCHAS   14
#define MAX_NEBUL    10
#define MAX_VENTO    80
#define MAX_METEOR   16
#define MAX_CRISTAL  70
#define MAX_COMETA   4

#define COUNT_FRAMES CFG_CONTAGEM_FRAMES

enum {
    SEC_ORBITA = 0, SEC_ASTEROIDES, SEC_NEBULOSA, SEC_BINARIO,
    SEC_TEMPESTADE, SEC_METEOROS, SEC_GELO, SEC_NUCLEO
};

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
   
   Os quatro primeiros sao exigidos pelo SI_MENU.H.
============================================================================ */

static void Novo_Jogo(void);
static void Iniciar_Contagem(void);
static void Tratar_Fechamento_Software(void);
static void Render_Cenario(void);
static void Render_Game(void);

static void Borda(int x,int y,int w,int h,uint32_t cor);
static uint32_t Shade(uint32_t c,int d);
static uint32_t Mistura(uint32_t a,uint32_t b,int pct);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Nova_Onda(int w);
static void Salvar_Hiscore(void);
static void Audio_Stop(void);
static void Atirar(void);

/* ============================================================================
   [3] SPRITES
============================================================================ */

static const char* spr_alien[4][2][8] = {
    {
        { "...#####...", "..#######..", ".#########.", "##.##.##.##",
          "###########", "..##...##..", ".##.###.##.", "##.......##" },
        { "...#####...", "..#######..", ".#########.", "##.##.##.##",
          "###########", ".###...###.", "##..#.#..##", "..##...##.." }
    },
    {
        { "..#.....#..", "...#...#...", "..#######..", ".##.###.##.",
          "###########", "#.#######.#", "#.#.....#.#", "...##.##..." },
        { "..#.....#..", "#..#...#..#", "#.#######.#", "###.###.###",
          "###########", ".#########.", "..#.....#..", ".#.......#." }
    },
    {
        { "....###....", ".#########.", "###########", "###..#..###",
          "###########", "...##.##...", "..##.#.##..", "##.......##" },
        { "....###....", ".#########.", "###########", "###..#..###",
          "###########", "..###.###..", ".##.....##.", "..##...##.." }
    },
    {
        { ".#.......#.", "..#.###.#..", ".#########.", "##.#####.##",
          "###########", "#.#.#.#.#.#", "..#######..", ".#..#.#..#." },
        { ".#.......#.", "#.#.###.#.#", ".#########.", "##.#####.##",
          "###########", ".#.#.#.#.#.", "..#######..", "#.#..#..#.#" }
    }
};

static const uint32_t cor_tipo[4] = { 0xFF4070, 0xFFA030, 0x40D0FF, 0xC060FF };
static const int pontos_tipo[4] = { 40, 30, 20, 60 };

static const char* spr_nave[8] = {
    "........#........",
    ".......###.......",
    ".......###.......",
    "..#############..",
    ".###############.",
    "#################",
    "#################",
    "##.###########.##"
};

static const char* spr_ufo[7] = {
    ".....######.....",
    "...##########...",
    "..############..",
    ".##.##.##.##.##.",
    "################",
    "..###..##..###..",
    "...#........#..."
};

/* ============================================================================
   [4] TIPOS
============================================================================ */

typedef struct { bool vivo; int tipo; bool especial; int hp; } Alien;
typedef struct { float x, y; bool ativo; int tipo; } Tiro;
typedef struct { float x, y, dy; bool ativo; int estilo; float zig; } Bomba;
typedef struct { float x, y; int tipo; bool ativo; } Drop;
typedef struct { float x, y, dx, dy; int vida; uint32_t cor; } Particula;
typedef struct { float x, y; int vel; uint32_t cor; int fase; } Estrela;

typedef struct { float x,y,vx,vy,rot,vr; int tam,tipo; } Rocha;
typedef struct { float x,y,w,h,vx; uint32_t cor; int tipo; } Nebulosa;
typedef struct { float x,y,vx,vy; int comp; uint32_t cor; } Vento;
typedef struct { float x,y,vx,vy; int comp,tam; } Meteoro;
typedef struct { float x,y,vy,vx; int tam,camada; } Cristal;
typedef struct { float x,y,vx,vy; int comp; uint32_t cor; } Cometa;

#define PU_DUPLO    0
#define PU_RAPIDO   1
#define PU_ESCUDO   2
#define PU_VIDA     3
#define PU_BONUS    4
#define PU_TRIPLO   5
#define N_PU        6

static const char* pu_nome[N_PU] = {
    "TIRO DUPLO", "TIRO RAPIDO", "ESCUDO", "VIDA +1", "BONUS", "TIRO TRIPLO"
};
static const char* pu_letra[N_PU] = { "D","R","S","V","B","T" };
static const uint32_t pu_cor[N_PU] = {
    0x40C060, 0xFFD040, 0x40A0E0, 0xFF4080, 0xFFD700, 0xC060FF
};

typedef struct {
    const char* nome;
    uint32_t fundo_topo, fundo_base;
    uint32_t estrela_cor;
    uint32_t barreira_cor;
    uint32_t solo_cor;
    int      tipo;
    float    mus_base;      /* fundamental da musica deste sector */
} Sector;

static const Sector g_sector[N_ONDAS] = {
    { "ORBITA TERRESTRE",       0x040810,0x0A1428,0x8090B0,0x30D0A0,0x206040, SEC_ORBITA,     110.0f },
    { "CINTURAO DE ASTEROIDES", 0x0A0808,0x1C1410,0x908070,0xC09050,0x604830, SEC_ASTEROIDES,  98.0f },
    { "NEBULOSA CARMESIM",      0x100408,0x2C0C18,0xC08090,0xE05070,0x702038, SEC_NEBULOSA,    87.3f },
    { "SISTEMA BINARIO",        0x080C18,0x182038,0xA0B0D0,0x50B0E0,0x284868, SEC_BINARIO,    130.8f },
    { "TEMPESTADE SOLAR",       0x140804,0x381808,0xFFC080,0xFFA030,0x804018, SEC_TEMPESTADE, 146.8f },
    { "CHUVA DE METEOROS",      0x08060C,0x1A1024,0xB0A0C0,0xD07040,0x603828, SEC_METEOROS,   123.5f },
    { "CAMPO DE GELO",          0x081018,0x1C3048,0xD0E8F8,0x60C8E8,0x28586C, SEC_GELO,       164.8f },
    { "NUCLEO GALACTICO",       0x0C0410,0x240C30,0xE0A0FF,0xC060FF,0x502070, SEC_NUCLEO,      73.4f }
};

/* ============================================================================
   [5] ESTADO
============================================================================ */

/* Estado de ecra lido pelo Render_Game.
   1 = menu/config activo, 0 = jogo normal. */
static int si_no_menu = 1;

static Alien g_aliens[AROWS][ACOLS];
static Tiro  g_tiros[MAX_TIROS];
static Bomba g_bombas[MAX_BOMBAS];
static Drop  g_drops[MAX_DROPS];
static Particula g_parts[MAX_PARTS];
static Estrela g_estrelas[MAX_ESTRELAS];
static int   g_barreira[N_BARREIRAS][BAR_CY][BAR_CX];
static int   g_bar_x[N_BARREIRAS];
static int   g_bar_y;

static Rocha    g_rocha[MAX_ROCHAS];
static Nebulosa g_neb[MAX_NEBUL];
static Vento    g_vento[MAX_VENTO];
static Meteoro  g_met[MAX_METEOR];
static Cristal  g_cri[MAX_CRISTAL];
static Cometa   g_com[MAX_COMETA];
static int g_n_rocha=0,g_n_neb=0,g_n_vento=0,g_n_met=0,g_n_cri=0,g_n_com=0;
static int g_flash_cosmico=0, g_flash_cool=0;
static float g_ang_disco=0.0f;

static float nave_x, nave_alvo;
static bool  mouse_activo = false;

static int vidas, score, onda, hiscore;
static int combo, combo_max;
static int aliens_vivos, aliens_total;

static float grid_x, grid_y;
static int   grid_dir;
static int   march_timer, march_interval, march_frame;

static bool  ufo_ativo;
static float ufo_x;
static int   ufo_dir, ufo_timer, ufo_bonus;

static bool  escudo;
static int   escudo_hp;
static bool  tiro_duplo, tiro_triplo, tiro_rapido;
static int   poder_timer, tiro_cool;

static bool pausado=false, mudo=false;
static bool game_over=false, onda_limpa=false, invasao=false;

static int tick=0, msg_timer=0, shake=0, flash=0;
static char msg[64]="";

static int countdown=0, count_num=0, count_vai_timer=0;
static bool k_esq=false, k_dir=false, k_tiro=false;

static uint32_t rng_state = 987654321u;

/* ============================================================================
   [6] HELPERS
============================================================================ */

static void Borda(int x,int y,int w,int h,uint32_t cor){
    if(w<=0||h<=0) return;
    graphics_fill_rect(x,y,w,1,cor);
    graphics_fill_rect(x,y+h-1,w,1,cor);
    graphics_fill_rect(x,y,1,h,cor);
    graphics_fill_rect(x+w-1,y,1,h,cor);
}

static void s_copy(char* out,size_t n,const char* in){
    if(!out||n==0) return;
    if(!in) in="";
    strncpy(out,in,n-1);
    out[n-1]='\0';
}
static void s_cat(char* out,size_t n,const char* in){
    if(!out||n==0||!in) return;
    size_t u=strlen(out);
    if(u>=n-1) return;
    strncat(out,in,n-u-1);
    out[n-1]='\0';
}
static void num_cat(char* out,size_t n,int v){
    char b[16];
    itoa((uint64_t)(uint32_t)v,b,10);
    s_cat(out,n,b);
}
static void Msg(const char* m){ s_copy(msg,sizeof(msg),m); msg_timer=100; }

static uint32_t Shade(uint32_t c,int d){
    int r=(int)((c>>16)&0xFF)+d, g=(int)((c>>8)&0xFF)+d, b=(int)(c&0xFF)+d;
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

static void Draw_Sprite(const char** linhas,int nl,int nc,
                        int x,int y,int px,uint32_t cor){
    for(int r=0;r<nl;r++){
        const char* L=linhas[r];
        int c=0;
        while(c<nc){
            if(L[c]!='#'){ c++; continue; }
            int ini=c;
            while(c<nc && L[c]=='#') c++;
            graphics_fill_rect(x+ini*px,y+r*px,(c-ini)*px,px,cor);
        }
    }
}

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

static void ArenaRect(int x,int y,int w,int h,uint32_t cor){
    if(w<1)w=1; if(h<1)h=1;
    if(x<GX){ w-=(GX-x); x=GX; }
    if(y<GY){ h-=(GY-y); y=GY; }
    if(x+w>GX+GW) w=(GX+GW)-x;
    if(y+h>GY+GH) h=(GY+GH)-y;
    if(w>0&&h>0) graphics_fill_rect(x,y,w,h,cor);
}

static void Disco(int cx,int cy,int raio,uint32_t cor){
    if(raio<1) return;
    for(int yy=-raio;yy<=raio;yy++){
        int dy=yy<0?-yy:yy;
        int t=(dy*100)/raio;
        int hw=raio-(t*t*raio)/10000;
        if(hw<1) continue;
        ArenaRect(cx-hw,cy+yy,hw*2,1,cor);
    }
}

static void Anel(int cx,int cy,int raio,int esp,uint32_t cor){
    if(raio<2) return;
    for(int yy=-raio;yy<=raio;yy++){
        int dy=yy<0?-yy:yy;
        int t=(dy*100)/raio;
        int hw=raio-(t*t*raio)/10000;
        if(hw<1) continue;
        int ri=raio-esp;
        int hi=0;
        if(dy<ri){
            int ti=(dy*100)/ri;
            hi=ri-(ti*ti*ri)/10000;
        }
        if(hw>hi){
            ArenaRect(cx-hw,cy+yy,hw-hi,1,cor);
            ArenaRect(cx+hi,cy+yy,hw-hi,1,cor);
        } else {
            ArenaRect(cx-hw,cy+yy,hw*2,1,cor);
        }
    }
}

/* ============================================================================
   [7] AUDIO — HDA NAO-BLOCANTE + MUSICA POR SECTOR
   
   Cadencia identica a base do Top Gear: 40 ms produzidos a cada 45 ms
   reais, medidos por get_system_ticks(). Ring nunca enche nem esvazia.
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
    S_TIRO=0, S_TIRO_RAP, S_ALIEN_MORRE, S_ELITE_MORRE, S_BARREIRA,
    S_NAVE_HIT, S_UFO, S_UFO_MORRE, S_POWERUP, S_ONDA, S_GAMEOVER,
    S_ESCUDO, S_BOMBA, S_BIP,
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
            case S_TIRO: case S_TIRO_RAP: case S_BARREIRA:
            case S_ESCUDO: case S_BOMBA:
                n=6500; break;
            case S_ALIEN_MORRE: case S_ELITE_MORRE: case S_POWERUP:
            case S_UFO_MORRE: case S_UFO: case S_BIP:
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
                case S_TIRO:
                    freq=1400.0f-1000.0f*t;
                    if(freq<90.0f) freq=90.0f;
                    val=(msin(acc)*0.75f+msin(acc*2.5f)*0.25f)*13000.0f*env*env;
                    break;
                case S_TIRO_RAP:
                    freq=1900.0f-1400.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*3.0f)*0.4f)*11000.0f*env*env;
                    break;
                case S_ALIEN_MORRE:
                    freq=1300.0f-900.0f*t;
                    val=(msin(acc)*0.6f+(frand()-0.5f)*0.4f)*14000.0f*env;
                    break;
                case S_ELITE_MORRE:
                    freq=900.0f-600.0f*t;
                    val=(msin(acc)*0.5f+msin(acc*1.5f)*0.3f+(frand()-0.5f)*0.2f)
                        *15000.0f*env;
                    break;
                case S_BARREIRA:
                    freq=240.0f-150.0f*t;
                    val=(msin(acc)*0.6f+(frand()-0.5f)*0.4f)*11000.0f*env*env;
                    break;
                case S_ESCUDO:
                    freq=700.0f+300.0f*msin(t*30.0f);
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*11000.0f*env;
                    break;
                case S_BOMBA:
                    freq=380.0f+200.0f*msin(t*22.0f);
                    val=(msin(acc)*0.8f+msin(acc*1.5f)*0.2f)*9000.0f*env*env;
                    break;
                case S_NAVE_HIT:
                    freq=480.0f-440.0f*t;
                    if(freq<30.0f) freq=30.0f;
                    val=(msin(acc)*0.7f+(frand()-0.5f)*0.3f)*17000.0f*env;
                    break;
                case S_UFO:
                    freq=620.0f+180.0f*msin(t*55.0f);
                    val=msin(acc)*9000.0f*(0.6f+0.4f*msin(t*12.0f));
                    break;
                case S_UFO_MORRE:
                    freq=1600.0f-1200.0f*t;
                    val=(msin(acc)*0.5f+msin(acc*1.41f)*0.3f+(frand()-0.5f)*0.2f)
                        *15000.0f*env;
                    break;
                case S_POWERUP:
                    freq=520.0f+950.0f*t;
                    val=msin(acc)*14000.0f*(1.0f-t*0.55f);
                    break;
                case S_ONDA:{
                    int d=(int)(t*5.0f);
                    float mult[]={1.0f,1.25f,1.5f,2.0f,2.5f};
                    freq=420.0f*mult[d>4?4:d];
                    float loc=(t*5.0f)-(float)d;
                    val=msin(acc)*15000.0f*(1.0f-loc*0.45f);
                    break;}
                case S_BIP:
                    freq=880.0f;
                    val=msin(acc)*14000.0f*(1.0f-t*0.7f);
                    if(t<0.02f) val*=t/0.02f;
                    break;
                default:{
                    int d=(int)(t*4.0f);
                    float mult[]={1.0f,0.82f,0.66f,0.5f};
                    freq=380.0f*mult[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*16000.0f*(1.0f-loc*0.4f);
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

/* Musica: baixo pulsante + arpejo menor, 8 notas por sector.
   Pre-gerada uma vez por onda — custo zero em runtime. */
static void Gerar_Musica(int w){
    if(w<1) w=1; if(w>N_ONDAS) w=N_ONDAS;
    const Sector* S=&g_sector[w-1];

    static const float grau[8]={ 1.0f,1.189f,1.335f,1.498f,
                                 1.782f,2.0f,1.782f,1.498f };
    static const int seq[8][8]={
        {0,2,4,2,5,4,2,0}, {0,3,2,4,3,2,1,0},
        {0,1,3,1,4,3,1,0}, {0,4,2,5,4,2,4,0},
        {0,2,5,4,5,2,4,0}, {0,3,4,3,5,4,3,0},
        {0,4,5,4,2,4,5,0}, {0,1,2,3,4,3,2,1}
    };

    float f0=S->mus_base;
    const float sr=48000.0f;
    const int nota_frames=MUS_FRAMES/8;
    float ab=0,am=0,ah=0;

    for(int i=0;i<MUS_FRAMES;i++){
        int idx=i/nota_frames; if(idx>7) idx=7;
        int g=seq[(w-1)&7][idx];
        float fm=f0*grau[g]*2.0f;
        float tn=(float)(i-idx*nota_frames)/(float)nota_frames;

        float env_n;
        if(tn<0.06f)      env_n=tn/0.06f;
        else if(tn<0.18f) env_n=1.0f-(tn-0.06f)/0.12f*0.30f;
        else if(tn<0.72f) env_n=0.70f;
        else              env_n=0.70f*(1.0f-(tn-0.72f)/0.28f);
        if(env_n<0.0f) env_n=0.0f;

        float tg=(float)i/(float)MUS_FRAMES;
        float env_g=1.0f;
        if(tg<0.004f)      env_g=tg/0.004f;
        else if(tg>0.996f) env_g=(1.0f-tg)/0.004f;

        float baixo=msin(ab)*0.66f+msin(ab*2.0f)*0.18f;
        float arp=msin(am)*0.52f+msin(ah)*0.16f;

        /* pulso ritmico a cada 1/16 */
        float pulso=0.0f;
        { float fase=tg*16.0f; float loc=fase-(float)(int)fase;
          if(loc<0.07f) pulso=(1.0f-loc/0.07f)*0.26f; }

        float v=(baixo*0.34f+arp*env_n*0.44f+pulso*(frand()-0.5f))*env_g;
        int16_t sv=(int16_t)(v*6200.0f);
        g_musica[i*2]=sv;
        g_musica[i*2+1]=(int16_t)((int32_t)sv*92/100);

        ab+=(2.0f*M_PI_F*f0)/sr;          if(ab>2.0f*M_PI_F)ab-=2.0f*M_PI_F;
        am+=(2.0f*M_PI_F*fm)/sr;          if(am>2.0f*M_PI_F)am-=2.0f*M_PI_F;
        ah+=(2.0f*M_PI_F*(fm*1.498f))/sr; if(ah>2.0f*M_PI_F)ah-=2.0f*M_PI_F;
    }
    mus_pos=0; mus_pronta=true;
}

static float Vol_Do_Evento(int id){
    switch(id){
        case S_TIRO: case S_TIRO_RAP:  return Cfg.vol_tiro     /100.0f;
        case S_ALIEN_MORRE:
        case S_ELITE_MORRE:
        case S_BARREIRA:               return Cfg.vol_explosao /100.0f;
        case S_BOMBA:                  return Cfg.vol_bomba    /100.0f;
        case S_POWERUP: case S_ESCUDO: return Cfg.vol_powerup  /100.0f;
        case S_UFO: case S_UFO_MORRE:  return Cfg.vol_ufo      /100.0f;
        case S_NAVE_HIT:               return Cfg.vol_nave_hit /100.0f;
        case S_ONDA: case S_GAMEOVER:  return Cfg.vol_onda     /100.0f;
        case S_BIP:                    return CFG_VOL_BIP      /100.0f;
        default:                       return 0.80f;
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
    if(prio==0) ev_cool=3;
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
    if(onda_limpa)  mus_vol*=0.55f;
    if(countdown>0) mus_vol*=0.45f;
    if(si_no_menu)  mus_vol*=0.60f;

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
   [9] ATMOSFERA
============================================================================ */

static void Init_Estrelas(void){
    const Sector* S=&g_sector[(onda>=1&&onda<=N_ONDAS)?onda-1:0];
    for(int i=0;i<MAX_ESTRELAS;i++){
        g_estrelas[i].x=GX+frand()*GW;
        g_estrelas[i].y=GY+frand()*GH;
        g_estrelas[i].vel=1+rand_int(3);
        g_estrelas[i].cor=Shade(S->estrela_cor,(int)(frand()*60.0f)-20);
        g_estrelas[i].fase=rand_int(200);
    }
}

static void Init_Atmosfera(int w){
    if(w<1) w=1; if(w>N_ONDAS) w=N_ONDAS;
    const Sector* S=&g_sector[w-1];

    g_n_rocha=0; g_n_neb=0; g_n_vento=0; g_n_met=0; g_n_cri=0; g_n_com=0;
    g_flash_cosmico=0; g_flash_cool=160+rand_int(240);
    g_ang_disco=0.0f;

    if(!Cfg.atmosfera) return;

    switch(S->tipo){

    case SEC_ASTEROIDES:
        g_n_rocha=MAX_ROCHAS;
        for(int i=0;i<g_n_rocha;i++){
            g_rocha[i].x=GX+frand()*GW;
            g_rocha[i].y=GY+frand()*GH;
            g_rocha[i].vx=(frand()-0.5f)*0.5f;
            g_rocha[i].vy=0.15f+frand()*0.45f;
            g_rocha[i].rot=frand()*2.0f*M_PI_F;
            g_rocha[i].vr=(frand()-0.5f)*0.03f;
            g_rocha[i].tam=4+rand_int(11);
            g_rocha[i].tipo=rand_int(3);
        }
        break;

    case SEC_NEBULOSA:
        g_n_neb=MAX_NEBUL;
        for(int i=0;i<g_n_neb;i++){
            g_neb[i].x=GX+frand()*GW-60.0f;
            g_neb[i].y=GY+frand()*(GH-120);
            g_neb[i].w=90.0f+frand()*140.0f;
            g_neb[i].h=40.0f+frand()*70.0f;
            g_neb[i].vx=(frand()-0.5f)*0.20f;
            g_neb[i].tipo=rand_int(3);
            uint32_t base=(i%3==0)?0xC03050:(i%3==1)?0x802060:0xE05040;
            g_neb[i].cor=Mistura(base,S->fundo_base,55+rand_int(25));
        }
        break;

    case SEC_TEMPESTADE:
        g_n_vento=MAX_VENTO;
        for(int i=0;i<g_n_vento;i++){
            g_vento[i].x=GX+frand()*GW;
            g_vento[i].y=GY+frand()*GH;
            g_vento[i].vx=-2.0f-frand()*4.0f;
            g_vento[i].vy=0.6f+frand()*1.6f;
            g_vento[i].comp=5+rand_int(12);
            g_vento[i].cor=(i%4==0)?0xFFE0A0:(i%4==1)?0xFFA040:
                           (i%4==2)?0xFF7020:0xFFC870;
        }
        break;

    case SEC_METEOROS:
        g_n_met=MAX_METEOR;
        for(int i=0;i<g_n_met;i++){
            g_met[i].x=GX+frand()*(GW+200)-100.0f;
            g_met[i].y=GY+frand()*GH-GH*0.3f;
            g_met[i].vx=-1.4f-frand()*2.2f;
            g_met[i].vy=3.0f+frand()*4.0f;
            g_met[i].comp=10+rand_int(22);
            g_met[i].tam=2+rand_int(3);
        }
        break;

    case SEC_GELO:
        g_n_cri=MAX_CRISTAL;
        for(int i=0;i<g_n_cri;i++){
            int cam=i%3;
            g_cri[i].camada=cam;
            g_cri[i].x=GX+frand()*GW;
            g_cri[i].y=GY+frand()*GH;
            g_cri[i].vy=0.35f+(float)cam*0.55f+frand()*0.3f;
            g_cri[i].vx=(frand()-0.5f)*0.4f;
            g_cri[i].tam=1+cam;
        }
        g_n_com=MAX_COMETA;
        for(int i=0;i<g_n_com;i++){
            g_com[i].x=GX+frand()*GW;
            g_com[i].y=GY+frand()*(GH*0.6f);
            g_com[i].vx=(frand()<0.5f?-1.0f:1.0f)*(0.7f+frand()*1.1f);
            g_com[i].vy=0.25f+frand()*0.5f;
            g_com[i].comp=24+rand_int(30);
            g_com[i].cor=(i%2==0)?0xA0E8FF:0xD0F0FF;
        }
        break;

    case SEC_ORBITA:
        g_n_com=2;
        for(int i=0;i<g_n_com;i++){
            g_com[i].x=GX+frand()*GW;
            g_com[i].y=GY+40+frand()*(GH*0.4f);
            g_com[i].vx=(frand()<0.5f?-1.0f:1.0f)*(0.5f+frand()*0.7f);
            g_com[i].vy=0.15f+frand()*0.3f;
            g_com[i].comp=18+rand_int(20);
            g_com[i].cor=0xFFFFFF;
        }
        break;

    default: break;
    }
}

static void Update_Atmosfera(void){
    const Sector* S=&g_sector[(onda>=1&&onda<=N_ONDAS)?onda-1:0];

    if(Cfg.estrelas){
        for(int i=0;i<MAX_ESTRELAS;i++){
            g_estrelas[i].y+=(float)g_estrelas[i].vel*0.30f;
            g_estrelas[i].fase++;
            if(g_estrelas[i].fase>=200) g_estrelas[i].fase=0;
            if(g_estrelas[i].y>GY+GH){
                g_estrelas[i].y=GY;
                g_estrelas[i].x=GX+frand()*GW;
            }
        }
    }

    if(!Cfg.atmosfera) return;

    for(int i=0;i<g_n_rocha;i++){
        g_rocha[i].x+=g_rocha[i].vx;
        g_rocha[i].y+=g_rocha[i].vy;
        g_rocha[i].rot+=g_rocha[i].vr;
        if(g_rocha[i].rot>2.0f*M_PI_F) g_rocha[i].rot-=2.0f*M_PI_F;
        if(g_rocha[i].rot<0) g_rocha[i].rot+=2.0f*M_PI_F;
        float m=(float)g_rocha[i].tam+8.0f;
        if(g_rocha[i].y>GY+GH+m){
            g_rocha[i].y=GY-m;
            g_rocha[i].x=GX+frand()*GW;
        }
        if(g_rocha[i].x<GX-m) g_rocha[i].x=GX+GW+m;
        if(g_rocha[i].x>GX+GW+m) g_rocha[i].x=GX-m;
    }

    for(int i=0;i<g_n_neb;i++){
        g_neb[i].x+=g_neb[i].vx;
        if(g_neb[i].x<GX-g_neb[i].w-40.0f) g_neb[i].x=GX+GW+20.0f;
        if(g_neb[i].x>GX+GW+40.0f) g_neb[i].x=GX-g_neb[i].w-20.0f;
    }

    for(int i=0;i<g_n_vento;i++){
        g_vento[i].x+=g_vento[i].vx;
        g_vento[i].y+=g_vento[i].vy;
        if(g_vento[i].x<GX-30.0f||g_vento[i].y>GY+GH+10.0f){
            g_vento[i].x=GX+GW+frand()*80.0f;
            g_vento[i].y=GY+frand()*GH*0.8f;
        }
    }

    for(int i=0;i<g_n_met;i++){
        g_met[i].x+=g_met[i].vx;
        g_met[i].y+=g_met[i].vy;
        if(g_met[i].y>GY+GH+40.0f||g_met[i].x<GX-80.0f){
            g_met[i].x=GX+frand()*(GW+220)-40.0f;
            g_met[i].y=GY-30.0f-frand()*80.0f;
        }
    }

    for(int i=0;i<g_n_cri;i++){
        g_cri[i].y+=g_cri[i].vy;
        g_cri[i].x+=g_cri[i].vx;
        if(g_cri[i].y>GY+GH){ g_cri[i].y=GY-3.0f; g_cri[i].x=GX+frand()*GW; }
        if(g_cri[i].x<GX-4.0f) g_cri[i].x=GX+GW+2.0f;
        if(g_cri[i].x>GX+GW+4.0f) g_cri[i].x=GX-2.0f;
    }

    for(int i=0;i<g_n_com;i++){
        g_com[i].x+=g_com[i].vx;
        g_com[i].y+=g_com[i].vy;
        if(g_com[i].x<GX-90.0f) g_com[i].x=GX+GW+60.0f;
        if(g_com[i].x>GX+GW+90.0f) g_com[i].x=GX-60.0f;
        if(g_com[i].y>GY+GH*0.75f){ g_com[i].y=GY+20.0f; g_com[i].x=GX+frand()*GW; }
    }

    if(S->tipo==SEC_NUCLEO){
        g_ang_disco+=0.020f;
        if(g_ang_disco>2.0f*M_PI_F) g_ang_disco-=2.0f*M_PI_F;
        if(g_flash_cosmico>0) g_flash_cosmico--;
        if(g_flash_cool>0) g_flash_cool--;
        else { g_flash_cosmico=3+rand_int(4); g_flash_cool=200+rand_int(320); }
    }
}

/* ============================================================================
   [10] ONDAS
============================================================================ */

static const char* g_onda[N_ONDAS][AROWS] = {
    { "***********","###########","###########","###########","###########",
      NULL,NULL },
    { "###########","*#########*",".#########.","..#######..","...#####...",
      "....###....",NULL },
    { "*.........*",".*.......*.","..*.....*..","...#...#...","....#.#....",
      ".....#.....",NULL },
    { "E.E.E.E.E.E","#.#.#.#.#.#","#.#.#.#.#.#","*.*.*.*.*.*","#.#.#.#.#.#",
      "E.E.E.E.E.E",NULL },
    { ".....E.....","....###....","...#####...","..#######..",".#########.",
      "*#########*",".#########." },
    { "E#E#E#E#E#E","#*#*#*#*#*#","E#E#E#E#E#E","#*#*#*#*#*#","E#E#E#E#E#E",
      "#*#*#*#*#*#","E#E#E#E#E#E" },
    { "EEEEEEEEEEE","E.........E","E.#######.E","E.#*****#.E","E.#######.E",
      "E.........E","EEEEEEEEEEE" },
    { "EEEEEEEEEEE","*E*E*E*E*E*","EEEEEEEEEEE","#*#*#*#*#*#","EEEEEEEEEEE",
      "*E*E*E*E*E*","EEEEEEEEEEE" }
};

static void Montar_Onda(int w){
    if(w<1) w=1;
    if(w>N_ONDAS) w=N_ONDAS;
    const char** lay=g_onda[w-1];

    aliens_vivos=0;
    for(int r=0;r<AROWS;r++){
        const char* L=lay[r]?lay[r]:"...........";
        for(int c=0;c<ACOLS;c++){
            Alien* a=&g_aliens[r][c];
            char ch=L[c];
            if(!ch) ch='.';
            a->vivo=false; a->especial=false; a->hp=1; a->tipo=0;
            if(ch=='.') continue;
            a->vivo=true;
            if(ch=='E'){ a->tipo=3; a->hp=2; }
            else if(ch=='*'){
                a->tipo=(r<2)?0:(r<4?1:2);
                a->especial=true;
            } else a->tipo=(r<2)?0:(r<4?1:2);
            aliens_vivos++;
        }
    }
    aliens_total=aliens_vivos;

    grid_x=GRID_X0;
    grid_y=GRID_Y0;
    grid_dir=1;
    march_timer=0; march_frame=0;

    int base=34-(w-1)*2;
    if(base<12) base=12;
    march_interval=(int)((float)base*Cfg_DifMarcha());
    if(march_interval<8) march_interval=8;
}

static void Init_Barreiras(void){
    int largura=BAR_CX*BAR_BLK;
    int espaco=(GW-N_BARREIRAS*largura)/(N_BARREIRAS+1);
    g_bar_y=NAVE_Y-90;

    int hp_cheio=(int)(4.0f*Cfg_DifBarreira());
    if(hp_cheio<2) hp_cheio=2;
    if(hp_cheio>6) hp_cheio=6;

    for(int b=0;b<N_BARREIRAS;b++){
        g_bar_x[b]=GX+espaco+b*(largura+espaco);
        for(int r=0;r<BAR_CY;r++){
            for(int c=0;c<BAR_CX;c++){
                int hp=hp_cheio;
                if(r==0&&(c<2||c>BAR_CX-3)) hp=0;
                if(r==1&&(c==0||c==BAR_CX-1)) hp=0;
                if(r>=BAR_CY-2&&c>=3&&c<=BAR_CX-4) hp=0;
                g_barreira[b][r][c]=hp;
            }
        }
    }
}

/* ============================================================================
   [11] ENTIDADES
============================================================================ */

static void Limpar_Entidades(void){
    for(int i=0;i<MAX_TIROS;i++)  g_tiros[i].ativo=false;
    for(int i=0;i<MAX_BOMBAS;i++) g_bombas[i].ativo=false;
    for(int i=0;i<MAX_DROPS;i++)  g_drops[i].ativo=false;
    for(int i=0;i<MAX_PARTS;i++)  g_parts[i].vida=0;
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    if(!Cfg.particulas) return;
    for(int k=0;k<n;k++){
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*3.0f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd;
            g_parts[i].vida=12+rand_int(12);
            g_parts[i].cor=cor;
            break;
        }
    }
}

static void Nova_Onda(int w){
    onda=w;
    Montar_Onda(w);
    Limpar_Entidades();
    Init_Barreiras();
    Init_Estrelas();
    Init_Atmosfera(w);
    Gerar_Musica(w);
    aud_iniciado=0;

    nave_x=GX+GW*0.5f-NAVE_W*0.5f;
    nave_alvo=nave_x;
    mouse_activo=false;
    escudo=false; escudo_hp=0;
    tiro_duplo=false; tiro_triplo=false; tiro_rapido=false;
    poder_timer=0; tiro_cool=0; combo=0;
    ufo_ativo=false; ufo_timer=300+rand_int(300);
    onda_limpa=false; invasao=false;

    countdown=0; count_num=0; count_vai_timer=0;

    char m[64];
    s_copy(m,sizeof(m),"ONDA ");
    num_cat(m,sizeof(m),onda);
    Msg(m);
}

static void Iniciar_Contagem(void){
    countdown=COUNT_FRAMES;
    count_num=3;
    count_vai_timer=0;
    Tocar(S_BIP,2);
}

static void Novo_Jogo(void){
    vidas=Cfg.vidas_ini;
    score=0; combo=0; combo_max=0;
    game_over=false; pausado=false; shake=0; flash=0;
    k_esq=k_dir=k_tiro=false;
    Nova_Onda(Cfg.onda_ini);
    Msg("DEFENDA A TERRA!");
}

static void Perder_Vida(void){
    vidas--;
    combo=0; shake=12; flash=10;
    escudo=false;
    tiro_duplo=false; tiro_triplo=false; tiro_rapido=false;
    poder_timer=0;

    Spawn_Parts(nave_x+NAVE_W*0.5f,NAVE_Y+NAVE_H*0.5f,Cfg_CorNave(),20);

    if(vidas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
    } else {
        Tocar(S_NAVE_HIT,2);
        for(int i=0;i<MAX_BOMBAS;i++) g_bombas[i].ativo=false;
        Msg("NAVE DESTRUIDA");
    }
}

static void Spawn_Drop(float x,float y){
    for(int i=0;i<MAX_DROPS;i++){
        if(g_drops[i].ativo) continue;
        g_drops[i].ativo=true;
        g_drops[i].x=x; g_drops[i].y=y;
        float r=frand();
        int t;
        if(r<0.22f)      t=PU_DUPLO;
        else if(r<0.40f) t=PU_RAPIDO;
        else if(r<0.60f) t=PU_ESCUDO;
        else if(r<0.74f) t=PU_TRIPLO;
        else if(r<0.90f) t=PU_BONUS;
        else             t=PU_VIDA;
        g_drops[i].tipo=t;
        return;
    }
}

static void Aplicar_Powerup(int t){
    Msg(pu_nome[t]);
    switch(t){
        case PU_DUPLO:
            tiro_duplo=true; tiro_triplo=false; poder_timer=900;
            Tocar(S_POWERUP,1); break;
        case PU_RAPIDO:
            tiro_rapido=true; poder_timer=900;
            Tocar(S_POWERUP,1); break;
        case PU_ESCUDO:
            escudo=true; escudo_hp=3;
            Tocar(S_ESCUDO,1); break;
        case PU_VIDA:
            vidas++; if(vidas>CFG_VIDAS_MAX) vidas=CFG_VIDAS_MAX;
            Tocar(S_POWERUP,2); break;
        case PU_BONUS:
            score+=750;
            Tocar(S_POWERUP,1); break;
        case PU_TRIPLO:
            tiro_triplo=true; tiro_duplo=false; poder_timer=700;
            Tocar(S_POWERUP,1); break;
    }
}

static void Atirar(void){
    if(tiro_cool>0) return;
    if(countdown>0) return;
    int quer=tiro_triplo?3:(tiro_duplo?2:1);
    int feitos=0;

    for(int i=0;i<MAX_TIROS&&feitos<quer;i++){
        if(g_tiros[i].ativo) continue;
        g_tiros[i].ativo=true;
        g_tiros[i].tipo=tiro_rapido?1:0;
        float cx=nave_x+NAVE_W*0.5f;
        if(quer==1)      g_tiros[i].x=cx;
        else if(quer==2) g_tiros[i].x=cx+(feitos==0?-9.0f:9.0f);
        else             g_tiros[i].x=cx+(float)(feitos-1)*11.0f;
        g_tiros[i].y=NAVE_Y-6;
        feitos++;
    }
    if(feitos){
        int cd=tiro_rapido ? (Cfg.cadencia/2) : Cfg.cadencia;
        if(cd<3) cd=3;
        tiro_cool=cd;
        Tocar(tiro_rapido?S_TIRO_RAP:S_TIRO,0);
    }
}

/* ============================================================================
   [12] COLISOES
============================================================================ */

static bool Bater_Barreira(float x,float y,bool descendo){
    for(int b=0;b<N_BARREIRAS;b++){
        int bx=g_bar_x[b];
        if(x<bx||x>=bx+BAR_CX*BAR_BLK) continue;
        if(y<g_bar_y||y>=g_bar_y+BAR_CY*BAR_BLK) continue;
        int c=(int)((x-bx)/BAR_BLK);
        int r=(int)((y-g_bar_y)/BAR_BLK);
        if(r<0||r>=BAR_CY||c<0||c>=BAR_CX) continue;
        if(g_barreira[b][r][c]<=0) continue;

        g_barreira[b][r][c]--;
        if(descendo&&frand()<0.35f){
            if(c>0&&g_barreira[b][r][c-1]>0) g_barreira[b][r][c-1]--;
            if(c<BAR_CX-1&&g_barreira[b][r][c+1]>0) g_barreira[b][r][c+1]--;
        }
        Spawn_Parts(x,y,0x40C0C0,3);
        Tocar(S_BARREIRA,0);
        return true;
    }
    return false;
}

static void Matar_Alien(int r,int c){
    Alien* a=&g_aliens[r][c];
    float ax=grid_x+c*CELL_W+AW*0.5f;
    float ay=grid_y+r*CELL_H+AH*0.5f;

    a->hp--;
    if(a->hp>0){
        Tocar(S_BARREIRA,0);
        Spawn_Parts(ax,ay,cor_tipo[a->tipo],3);
        score+=10;
        return;
    }

    a->vivo=false;
    aliens_vivos--;
    combo++;
    if(combo>combo_max) combo_max=combo;
    int mult=1+combo/6; if(mult>4) mult=4;
    score+=pontos_tipo[a->tipo]*(1+(onda-1)/2)*mult;

    Spawn_Parts(ax,ay,cor_tipo[a->tipo],a->tipo==3?12:8);
    Tocar(a->tipo==3?S_ELITE_MORRE:S_ALIEN_MORRE,1);
    if(a->especial) Spawn_Drop(ax,ay);

    if(aliens_total>0){
        float frac=(float)aliens_vivos/(float)aliens_total;
        int base=34-(onda-1)*2; if(base<12) base=12;
        base=(int)((float)base*Cfg_DifMarcha());
        march_interval=3+(int)((float)(base-3)*frac);
        if(march_interval<3) march_interval=3;
    }
}

static bool Ponto_Atinge(float x,float y){
    if(ufo_ativo){
        float uy=GY+22;
        if(x>=ufo_x&&x<=ufo_x+32&&y>=uy&&y<=uy+14){
            ufo_ativo=false;
            score+=ufo_bonus;
            Spawn_Parts(ufo_x+16,uy+7,0xFF60FF,16);
            Tocar(S_UFO_MORRE,1);
            char m[48];
            s_copy(m,sizeof(m),"UFO +"); num_cat(m,sizeof(m),ufo_bonus);
            Msg(m);
            return true;
        }
    }

    int c0=(int)((x-grid_x)/CELL_W);
    int r0=(int)((y-grid_y)/CELL_H);
    for(int dr=0;dr<=1;dr++){
        for(int dc=-1;dc<=1;dc++){
            int r=r0+dr,c=c0+dc;
            if(r<0||r>=AROWS||c<0||c>=ACOLS) continue;
            if(!g_aliens[r][c].vivo) continue;
            float ax=grid_x+c*CELL_W;
            float ay=grid_y+r*CELL_H;
            if(x>=ax&&x<=ax+AW&&y>=ay&&y<=ay+AH){
                Matar_Alien(r,c);
                return true;
            }
        }
    }
    return false;
}

static void Colisao_Tiros(void){
    for(int i=0;i<MAX_TIROS;i++){
        Tiro* t=&g_tiros[i];
        if(!t->ativo) continue;

        float passo=t->tipo?15.0f:10.0f;
        float y_ini=t->y;
        float y_fim=t->y-passo;

        float dist=y_ini-y_fim;
        int n_passos=(int)(dist/PASSO_VAR)+1;
        bool consumido=false;

        for(int s=1;s<=n_passos&&!consumido;s++){
            float yy=y_ini-(dist*(float)s/(float)n_passos);
            if(yy<GY){ combo=0; consumido=true; break; }
            if(Bater_Barreira(t->x,yy,false)){ consumido=true; break; }
            if(Ponto_Atinge(t->x,yy)){ consumido=true; break; }
        }

        if(consumido){ t->ativo=false; continue; }
        t->y=y_fim;
        if(t->y<GY){ t->ativo=false; combo=0; }
    }
}

static void Colisao_Bombas(void){
    for(int i=0;i<MAX_BOMBAS;i++){
        Bomba* b=&g_bombas[i];
        if(!b->ativo) continue;
        b->y+=b->dy;
        if(b->estilo==1){ b->zig+=0.25f; b->x+=msin(b->zig)*1.6f; }
        if(b->y>GY+GH){ b->ativo=false; continue; }
        if(Bater_Barreira(b->x,b->y,true)){ b->ativo=false; continue; }

        if(b->x>=nave_x&&b->x<=nave_x+NAVE_W&&
           b->y>=NAVE_Y&&b->y<=NAVE_Y+NAVE_H){
            b->ativo=false;
            if(escudo&&escudo_hp>0){
                escudo_hp--;
                Tocar(S_ESCUDO,1);
                Spawn_Parts(b->x,b->y,0x40A0E0,6);
                if(escudo_hp<=0){ escudo=false; Msg("ESCUDO CAIU"); }
            } else Perder_Vida();
        }
    }
}

static void Update_Drops(void){
    for(int i=0;i<MAX_DROPS;i++){
        Drop* d=&g_drops[i];
        if(!d->ativo) continue;
        d->y+=2.4f;
        if(d->y>GY+GH){ d->ativo=false; continue; }
        if(d->y+10>=NAVE_Y&&d->y<=NAVE_Y+NAVE_H&&
           d->x+9>=nave_x&&d->x-9<=nave_x+NAVE_W){
            d->ativo=false;
            Aplicar_Powerup(d->tipo);
        }
    }
}

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.14f; p->dx*=0.98f;
        p->vida--;
    }
}

/* ============================================================================
   [13] MARCHA / UFO / NAVE
============================================================================ */

static void Alien_Atirar(void){
    int max_b=3+onda; if(max_b>MAX_BOMBAS) max_b=MAX_BOMBAS;
    int ativas=0;
    for(int i=0;i<MAX_BOMBAS;i++) if(g_bombas[i].ativo) ativas++;
    if(ativas>=max_b) return;

    int tent=4;
    while(tent-->0){
        int c=rand_int(ACOLS);
        int rm=-1;
        for(int r=AROWS-1;r>=0;r--) if(g_aliens[r][c].vivo){ rm=r; break; }
        if(rm<0) continue;
        for(int i=0;i<MAX_BOMBAS;i++){
            if(g_bombas[i].ativo) continue;
            g_bombas[i].ativo=true;
            g_bombas[i].x=grid_x+c*CELL_W+AW*0.5f;
            g_bombas[i].y=grid_y+rm*CELL_H+AH;
            g_bombas[i].dy=3.4f+(float)onda*0.28f;
            if(g_bombas[i].dy>7.5f) g_bombas[i].dy=7.5f;
            g_bombas[i].estilo=(frand()<0.35f)?1:0;
            g_bombas[i].zig=0;
            Tocar(S_BOMBA,0);
            break;
        }
        return;
    }
}

static void Marchar(void){
    march_timer++;
    if(march_timer<march_interval) return;
    march_timer=0;
    march_frame^=1;

    int c_min=ACOLS,c_max=-1,r_max=-1;
    for(int r=0;r<AROWS;r++)
        for(int c=0;c<ACOLS;c++){
            if(!g_aliens[r][c].vivo) continue;
            if(c<c_min) c_min=c;
            if(c>c_max) c_max=c;
            if(r>r_max) r_max=r;
        }
    if(c_max<0) return;

    float esq=grid_x+c_min*CELL_W;
    float dir=grid_x+c_max*CELL_W+AW;
    float passo=7.0f;

    bool bateu=(grid_dir>0&&dir+passo>=GX+GW-8)||
               (grid_dir<0&&esq-passo<=GX+8);

    if(bateu){
        grid_dir=-grid_dir;
        grid_y+=16.0f;
        if(grid_y+r_max*CELL_H+AH>=NAVE_Y-6){
            invasao=true; game_over=true;
            Tocar(S_GAMEOVER,2);
            if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
            Msg("INVASAO CONSUMADA!");
        }
        for(int c=0;c<ACOLS;c++)
            for(int r=AROWS-1;r>=0;r--){
                if(!g_aliens[r][c].vivo) continue;
                float ax=grid_x+c*CELL_W+AW*0.5f;
                float ay=grid_y+r*CELL_H+AH;
                for(int k=0;k<3;k++) Bater_Barreira(ax+(k-1)*8,ay,true);
                break;
            }
    } else {
        grid_x+=grid_dir*passo;
    }

    int chance=22+onda*6;
    if(aliens_vivos<6) chance+=25;
    chance=(int)((float)chance*Cfg_DifBomba()*(float)Cfg.agressao/100.0f);
    if(chance>95) chance=95;
    if(rand_int(100)<chance) Alien_Atirar();
}

static void Update_UFO(void){
    if(!ufo_ativo){
        ufo_timer--;
        if(ufo_timer<=0&&aliens_vivos>3){
            ufo_ativo=true;
            ufo_dir=(frand()<0.5f)?1:-1;
            ufo_x=(ufo_dir>0)?(float)(GX+2):(float)(GX+GW-34);
            ufo_bonus=100+rand_int(6)*50;
            Tocar(S_UFO,1);
        }
        return;
    }
    ufo_x+=ufo_dir*2.6f;
    if(ufo_x<GX||ufo_x+32>GX+GW){
        ufo_ativo=false;
        ufo_timer=420+rand_int(420);
        return;
    }
    if(tick%34==0&&ufo_x>nave_x-50&&ufo_x<nave_x+50){
        for(int i=0;i<MAX_BOMBAS;i++){
            if(g_bombas[i].ativo) continue;
            g_bombas[i].ativo=true;
            g_bombas[i].x=ufo_x+16;
            g_bombas[i].y=GY+36;
            g_bombas[i].dy=6.0f;
            g_bombas[i].estilo=2;
            g_bombas[i].zig=0;
            Tocar(S_BOMBA,0);
            break;
        }
    }
}

static void Update_Nave(void){
    float vel=Cfg_VelNave();

    if(k_esq||k_dir){
        if(k_esq) nave_x-=vel;
        if(k_dir) nave_x+=vel;
        nave_alvo=nave_x+NAVE_W*0.5f;
    } else if(mouse_activo){
        float alvo=nave_alvo-NAVE_W*0.5f;
        if(alvo<GX+4) alvo=GX+4;
        if(alvo>GX+GW-4-NAVE_W) alvo=GX+GW-4-NAVE_W;
        float dif=alvo-nave_x;
        if(dif>vel) dif=vel;
        if(dif<-vel) dif=-vel;
        nave_x+=dif;
    }

    if(nave_x<GX+4) nave_x=GX+4;
    if(nave_x+NAVE_W>GX+GW-4) nave_x=GX+GW-4-NAVE_W;
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    if(count_vai_timer>0) count_vai_timer--;

    Update_Atmosfera();
    Update_Parts();

    if(pausado||game_over||onda_limpa) return;

    if(countdown>0){
        countdown--;
        if(countdown==0){
            count_num--;
            if(count_num>0){ countdown=COUNT_FRAMES; Tocar(S_BIP,2); }
            else { count_vai_timer=36; Tocar(S_ONDA,2); Msg("DEFENDER!"); }
        }
        return;
    }

    if(tiro_cool>0) tiro_cool--;
    if(poder_timer>0){
        poder_timer--;
        if(poder_timer==0){
            tiro_duplo=false; tiro_triplo=false; tiro_rapido=false;
            Msg("PODER EXPIROU");
        }
    }

    Update_Nave();
    if(k_tiro) Atirar();

    Colisao_Tiros();
    Colisao_Bombas();
    Update_Drops();
    Marchar();
    Update_UFO();

    if(aliens_vivos<=0&&!onda_limpa){
        onda_limpa=true;
        score+=800+vidas*250+onda*100;
        Tocar(S_ONDA,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
        Msg("ONDA REPELIDA!");
    }
}

/* ============================================================================
   [14] RENDER — FUNDO POR SECTOR
============================================================================ */

static void Draw_Planeta(int cx,int cy,int raio,
                         uint32_t oceano,uint32_t terra,uint32_t atmos){
    for(int k=3;k>=1;k--){
        int rr=raio+k*4;
        uint32_t ac=Mistura(atmos,0x000000,55+k*10);
        Anel(cx,cy,rr,3,ac);
    }
    Disco(cx,cy,raio,oceano);
    for(int k=0;k<7;k++){
        float ang=(float)k*0.9f+0.4f;
        int dx=(int)(mcos(ang)*(float)raio*0.55f);
        int dy=(int)(msin(ang)*(float)raio*0.50f);
        int w=raio/3+(k%3)*3;
        int h=raio/4+(k%2)*4;
        for(int yy=0;yy<h;yy++){
            int py=cy+dy+yy-h/2;
            int ddy=py-cy; if(ddy<0)ddy=-ddy;
            if(ddy>=raio) continue;
            int t=(ddy*100)/raio;
            int hw=raio-(t*t*raio)/10000;
            int xa=cx+dx-w/2, xb=xa+w;
            if(xa<cx-hw)xa=cx-hw;
            if(xb>cx+hw)xb=cx+hw;
            if(xb>xa) ArenaRect(xa,py,xb-xa,1,(k%2)?terra:Shade(terra,-18));
        }
    }
    for(int yy=-raio;yy<=raio;yy++){
        int dy=yy<0?-yy:yy;
        int t=(dy*100)/raio;
        int hw=raio-(t*t*raio)/10000;
        if(hw<2) continue;
        int xa=cx+hw/3;
        ArenaRect(xa,cy+yy,hw-hw/3,1,Mistura(oceano,0x000000,45));
    }
    Disco(cx-raio/3,cy-raio/3,raio/7,Mistura(oceano,0xFFFFFF,35));
}

static void Draw_Estrela_Sol(int cx,int cy,int raio,
                             uint32_t nucleo,uint32_t halo,int raios){
    for(int k=4;k>=1;k--){
        int rr=raio+k*raio/3;
        int pct=14+(4-k)*11;
        Disco(cx,cy,rr,Mistura(halo,0x000000,72-pct/2));
    }
    Disco(cx,cy,raio,nucleo);
    Disco(cx-raio/4,cy-raio/4,raio/3,Mistura(nucleo,0xFFFFFF,45));
    if(raios){
        int pulse=(tick/8)%3;
        for(int k=0;k<10;k++){
            float ang=(float)k*M_PI_F*0.2f+(float)tick*0.003f;
            int dist=raio+10+pulse*4;
            int px=cx+(int)(mcos(ang)*(float)dist);
            int py=cy+(int)(msin(ang)*(float)dist);
            ArenaRect(px-1,py-1,3,3,Mistura(nucleo,halo,35));
        }
    }
}

static void Draw_Rocha(int cx,int cy,int tam,float rot,int tipo){
    uint32_t base=(tipo==0)?0x6C5844:(tipo==1)?0x7A6858:0x584838;
    for(int k=0;k<5;k++){
        float a=rot+(float)k*1.256f;
        int rx=cx+(int)(mcos(a)*(float)tam*0.35f);
        int ry=cy+(int)(msin(a)*(float)tam*0.35f);
        int w=tam-(k%3)*2; if(w<2)w=2;
        int h=tam-((k+1)%3)*2; if(h<2)h=2;
        ArenaRect(rx-w/2,ry-h/2,w,h,Shade(base,-k*7));
    }
    Disco(cx,cy,tam/2,base);
    ArenaRect(cx-tam/5,cy-tam/6,tam/4,tam/5,Shade(base,-40));
    ArenaRect(cx-tam/3,cy-tam/3,tam/4,2,Shade(base,40));
}

static void Draw_Aurora(int y_base,uint32_t cor,int fase){
    for(int x=0;x<GW;x+=4){
        float t=(float)x*0.020f+(float)fase*0.030f;
        int dy=(int)(msin(t)*14.0f)+(int)(msin(t*2.3f)*6.0f);
        int yy=y_base+dy;
        int alt=10+(int)(msin(t*1.7f)*5.0f);
        if(alt<3)alt=3;
        for(int k=0;k<alt;k++){
            uint32_t cc=Mistura(cor,0x000000,25+k*6);
            ArenaRect(GX+x,yy+k,4,1,cc);
        }
    }
}

static void Render_Fundo(void){
    const Sector* S=&g_sector[(onda>=1&&onda<=N_ONDAS)?onda-1:0];

    for(int i=0;i<10;i++){
        int fh=GH/10;
        int fy=GY+i*fh;
        if(i==9) fh=GH-9*(GH/10);
        graphics_fill_rect(GX,fy,GW,fh,
                           Mistura(S->fundo_topo,S->fundo_base,i*100/9));
    }

    if(Cfg.atmosfera){
        switch(S->tipo){

        case SEC_ORBITA:
            Draw_Planeta(GX+90,GY+GH-40,96,0x1C4C8C,0x2C7C40,0x60A8E8);
            break;

        case SEC_BINARIO:
            Draw_Estrela_Sol(GX+GW-110,GY+80,26,0xBFE4FF,0x4090E0,1);
            Draw_Estrela_Sol(GX+110,GY+140,20,0xFFDCA0,0xE07020,1);
            break;

        case SEC_NEBULOSA:
            for(int i=0;i<g_n_neb;i++){
                int bx=(int)g_neb[i].x, by=(int)g_neb[i].y;
                int w=(int)g_neb[i].w, h=(int)g_neb[i].h;
                for(int k=0;k<3;k++){
                    int ox=bx+k*w/4, oy=by+(k%2)*h/5;
                    int ww=w*2/3, hh=h*3/4;
                    uint32_t cc=Mistura(g_neb[i].cor,S->fundo_base,20+k*15);
                    for(int yy=0;yy<hh;yy++){
                        int t=(yy*100)/(hh>0?hh:1);
                        int red=(t*t)/100;
                        int xa=ox+red*ww/8, xb=ox+ww-red*ww/8;
                        if(xb>xa) ArenaRect(xa,oy+yy,xb-xa,1,cc);
                    }
                }
            }
            break;

        case SEC_TEMPESTADE:
            Draw_Estrela_Sol(GX-30,GY+GH/2,70,0xFFF0C0,0xFF8020,1);
            Draw_Aurora(GY+120,0xFF9040,tick);
            Draw_Aurora(GY+200,0xFFC060,tick+40);
            break;

        case SEC_GELO:
            Draw_Planeta(GX+GW-100,GY+GH-60,84,0x9CC4DC,0xE8F4FF,0xA0D8F0);
            break;

        case SEC_NUCLEO:{
            int cx=GX+GW/2, cy=GY+GH/2-30;
            for(int k=7;k>=1;k--){
                int rr=40+k*13;
                uint32_t dc=(k%3==0)?0xFF9040:(k%3==1)?0xC060FF:0xFFD080;
                dc=Mistura(dc,S->fundo_base,30+k*6);
                for(int a=0;a<64;a++){
                    float ang=(float)a*(2.0f*M_PI_F/64.0f)
                              +g_ang_disco*(float)(k%2?1:-1);
                    int px=cx+(int)(mcos(ang)*(float)rr);
                    int py=cy+(int)(msin(ang)*(float)rr*0.34f);
                    ArenaRect(px-2,py-1,5,3,dc);
                }
            }
            Disco(cx,cy,34,0x000000);
            Anel(cx,cy,37,3,0xFFB060);
            Anel(cx,cy,40,2,0xC070FF);
            for(int k=0;k<50;k++){
                int w=6-k/9; if(w<1)w=1;
                uint32_t jc=Mistura(0xC0A0FF,S->fundo_base,k*2);
                ArenaRect(cx-w/2,cy-40-k*3,w,3,jc);
                ArenaRect(cx-w/2,cy+40+k*3,w,3,jc);
            }
            if(g_flash_cosmico>0){
                uint32_t fc=(g_flash_cosmico%2)?0x6040A0:0x9070D0;
                graphics_fill_rect(GX,GY,GW,GH/3,Mistura(S->fundo_topo,fc,50));
            }
            break;}

        default: break;
        }
    }

    if(Cfg.estrelas){
        for(int i=0;i<MAX_ESTRELAS;i++){
            int f=g_estrelas[i].fase;
            int b=(int)(msin((float)f*2.0f*M_PI_F/200.0f)*30.0f);
            uint32_t ec=Shade(g_estrelas[i].cor,b);
            int sz=g_estrelas[i].vel>=3?2:1;
            int px=(int)g_estrelas[i].x, py=(int)g_estrelas[i].y;
            ArenaRect(px,py,sz,sz,ec);
            if(g_estrelas[i].vel>=3&&b>18){
                uint32_t fr=Shade(ec,-40);
                ArenaRect(px-1,py,1,1,fr);
                ArenaRect(px+2,py,1,1,fr);
                ArenaRect(px,py-1,1,1,fr);
                ArenaRect(px,py+2,1,1,fr);
            }
        }
    }

    if(!Cfg.atmosfera) return;

    for(int i=0;i<g_n_rocha;i++)
        Draw_Rocha((int)g_rocha[i].x,(int)g_rocha[i].y,
                   g_rocha[i].tam,g_rocha[i].rot,g_rocha[i].tipo);

    for(int i=0;i<g_n_com;i++){
        int hx=(int)g_com[i].x, hy=(int)g_com[i].y;
        int comp=g_com[i].comp;
        float nx=g_com[i].vx, ny=g_com[i].vy;
        float len=(nx<0?-nx:nx)+(ny<0?-ny:ny);
        if(len<0.01f)len=1.0f;
        for(int k=0;k<comp;k++){
            int px=hx-(int)(nx/len*(float)k*2.2f);
            int py=hy-(int)(ny/len*(float)k*2.2f);
            uint32_t cc=Mistura(g_com[i].cor,S->fundo_base,(k*100)/comp);
            int w=(k<comp/4)?2:1;
            ArenaRect(px,py,w,w,cc);
        }
        Disco(hx,hy,2,g_com[i].cor);
        ArenaRect(hx-1,hy-1,2,2,0xFFFFFF);
    }

    for(int i=0;i<g_n_vento;i++){
        int px=(int)g_vento[i].x, py=(int)g_vento[i].y;
        int comp=g_vento[i].comp;
        for(int k=0;k<comp;k++){
            int sx=px+k, sy=py-k/3;
            uint32_t cc=Mistura(g_vento[i].cor,S->fundo_base,(k*80)/comp);
            ArenaRect(sx,sy,1,1,cc);
        }
    }

    for(int i=0;i<g_n_met;i++){
        int hx=(int)g_met[i].x, hy=(int)g_met[i].y;
        int comp=g_met[i].comp, tam=g_met[i].tam;
        for(int k=0;k<comp;k++){
            int px=hx+(int)((float)k*0.42f);
            int py=hy-(int)((float)k*1.0f);
            uint32_t cc;
            if(k<comp/5)      cc=0xFFE0A0;
            else if(k<comp/2) cc=0xFF9040;
            else              cc=Mistura(0xC04020,S->fundo_base,(k*100)/comp);
            int w=(k<comp/3)?tam:1;
            ArenaRect(px,py,w,w,cc);
        }
        Disco(hx,hy,tam,0xFFF0D0);
    }
}

static void Render_Cristais(void){
    const Sector* S=&g_sector[(onda>=1&&onda<=N_ONDAS)?onda-1:0];
    if(!Cfg.atmosfera||S->tipo!=SEC_GELO) return;
    for(int i=0;i<g_n_cri;i++){
        int px=(int)g_cri[i].x, py=(int)g_cri[i].y;
        int t=g_cri[i].tam;
        uint32_t fc=(g_cri[i].camada==0)?0x9CC0D8:
                    (g_cri[i].camada==1)?0xD0E8F8:0xFFFFFF;
        ArenaRect(px,py,t,t,fc);
        if(t>=3){
            ArenaRect(px-1,py+1,1,1,fc);
            ArenaRect(px+t,py+1,1,1,fc);
            ArenaRect(px+1,py-1,1,1,fc);
            ArenaRect(px+1,py+t,1,1,fc);
        }
    }
}

/* ============================================================================
   [15] CONTAGEM REGRESSIVA
============================================================================ */

static void Render_Countdown(void){
    int cx=GX+GW/2, cy=GY+GH/2-40;

    if(countdown>0&&count_num>0){
        int fase=COUNT_FRAMES-countdown;
        int escala=(fase<8)?4:3;

        int bw=150,bh=110;
        graphics_fill_rect(cx-bw/2,cy-bh/2,bw,bh,0x08101C);
        Borda(cx-bw/2,cy-bh/2,bw,bh,0x40FF80);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x186030);

        for(int k=0;k<3;k++){
            int lx=cx-34+k*34, ly=cy-bh/2+12;
            bool acesa=(k>=count_num-1);
            graphics_fill_rect(lx-7,ly-7,14,14,acesa?0x40FF60:0x183018);
            Borda(lx-8,ly-8,16,16,0x204020);
        }

        char nb[8]; nb[0]='\0'; num_cat(nb,sizeof(nb),count_num);
        int tw=(int)strlen(nb)*8*escala;
        int th=8*escala;
        sys_draw_string(cx-tw/2,cy-th/2+14,nb,
                        (count_num==1)?0xFFE040:0xFFFFFF,escala);
        sys_draw_string(cx-52,cy+bh/2-18,"PREPARADO...",0x8090A0,1);
    }
    else if(count_vai_timer>0){
        int bw=210,bh=76;
        graphics_fill_rect(cx-bw/2,cy-bh/2,bw,bh,0x083010);
        Borda(cx-bw/2,cy-bh/2,bw,bh,0x40E060);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x208030);
        sys_draw_string(cx-80,cy-16,"DEFENDER!",0x60FF80,4);
    }
}

/* ============================================================================
   [16] PAINEL
============================================================================ */

static void Render_Painel(void){
    const Sector* S=&g_sector[(onda>=1&&onda<=N_ONDAS)?onda-1:0];

    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"SPACE INVADERS",0x40FF80,1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,0x607090,1);
    graphics_fill_rect(PX+PW-34,y-1,22,10,Cfg_CorNave());
    Borda(PX+PW-35,y-2,24,12,0x506878);
    y+=18;

    sys_draw_string(PX+12,y,"SECTOR",0x8090A0,1); y+=11;
    sys_draw_string(PX+12,y,S->nome,0x60C0E0,1); y+=16;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"ONDA",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),onda);
    s_cat(b,sizeof(b)," / "); num_cat(b,sizeof(b),N_ONDAS);
    s_cat(b,sizeof(b),"  "); s_cat(b,sizeof(b),Cfg_DifNome());
    sys_draw_string(PX+12,y,b,0x40D0FF,1); y+=16;

    sys_draw_string(PX+12,y,"NAVES",0x8090A0,1); y+=13;
    for(int i=0;i<vidas&&i<CFG_VIDAS_MAX;i++){
        int nx=PX+12+i*15;
        graphics_fill_rect(nx+5,y,3,3,Cfg_CorNave());
        graphics_fill_rect(nx,y+3,13,4,Cfg_CorNave());
    }
    y+=16;

    sys_draw_string(PX+12,y,"COMBO",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),combo);
    if(combo>=6){
        int m=1+combo/6; if(m>4)m=4;
        s_cat(b,sizeof(b),"  x"); num_cat(b,sizeof(b),m);
    }
    sys_draw_string(PX+12,y,b,combo>=6?0xFF8000:0xC0C0C0,1); y+=16;

    sys_draw_string(PX+12,y,"ALIENS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),aliens_vivos);
    s_cat(b,sizeof(b)," / "); num_cat(b,sizeof(b),aliens_total);
    sys_draw_string(PX+12,y,b,0xC0C0C0,1); y+=14;

    graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
    if(aliens_total>0){
        int w=(PW-24)*(aliens_total-aliens_vivos)/aliens_total;
        graphics_fill_rect(PX+12,y,w,6,0x40FF80);
    }
    y+=16;

    sys_draw_string(PX+12,y,"ARMAMENTO",0x8090A0,1); y+=13;
    if(tiro_triplo)     { sys_draw_string(PX+12,y,"TRIPLO",0xC060FF,1); y+=11; }
    else if(tiro_duplo) { sys_draw_string(PX+12,y,"DUPLO",0x40C060,1); y+=11; }
    else                { sys_draw_string(PX+12,y,"SIMPLES",0x607080,1); y+=11; }
    if(tiro_rapido)     { sys_draw_string(PX+12,y,"RAPIDO",0xFFD040,1); y+=11; }
    if(escudo){
        b[0]='\0'; s_copy(b,sizeof(b),"ESCUDO "); num_cat(b,sizeof(b),escudo_hp);
        sys_draw_string(PX+12,y,b,0x40A0E0,1); y+=11;
    }
    if(poder_timer>0){
        graphics_fill_rect(PX+12,y,PW-24,4,0x203040);
        graphics_fill_rect(PX+12,y,(PW-24)*poder_timer/900,4,0xFFD040);
        y+=9;
    }
    y+=6;

    sys_draw_string(PX+12,y,"VALORES",0x8090A0,1); y+=13;
    for(int t=0;t<4;t++){
        Draw_Sprite(spr_alien[t][0],8,11,PX+12,y,1,cor_tipo[t]);
        b[0]='\0'; num_cat(b,sizeof(b),pontos_tipo[t]*(1+(onda-1)/2));
        s_cat(b,sizeof(b)," pts");
        sys_draw_string(PX+30,y+1,b,0x90A0B0,1);
        y+=11;
    }
    Draw_Sprite(spr_ufo,7,16,PX+12,y,1,0xFF60FF);
    sys_draw_string(PX+34,y+1,"? pts",0xFF60FF,1);
    y+=15;

    sys_draw_string(PX+12,y,"POWER-UPS",0x8090A0,1); y+=13;
    for(int i=0;i<N_PU;i++){
        graphics_fill_rect(PX+12,y,10,9,pu_cor[i]);
        sys_draw_string(PX+14,y+1,pu_letra[i],0x000000,1);
        sys_draw_string(PX+28,y+1,pu_nome[i],0x90A0B0,1);
        y+=11;
    }
    y+=6;

    sys_draw_string(PX+12,y,"A/D mover  ESP atira",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC pause  M som  R reset",0x607080,1); y+=13;
    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
}

/* ============================================================================
   [17] RENDER DO CENARIO
   
   Primeira metade: fundo, solo, barreiras, aliens, UFO, tiros, bombas,
   drops, particulas, nave, cristais, moldura.
   
   NAO desenha caixas de estado nem painel — isso e do Render_Game().
   O menu chama esta funcao para ter o jogo sem os relatorios.
============================================================================ */

static void Render_Cenario(void){
    const Sector* S=&g_sector[(onda>=1&&onda<=N_ONDAS)?onda-1:0];

    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    Render_Fundo();

    graphics_fill_rect(GX,NAVE_Y+NAVE_H+8,GW,2,S->solo_cor);

    /* barreiras */
    for(int b=0;b<N_BARREIRAS;b++)
        for(int r=0;r<BAR_CY;r++)
            for(int c=0;c<BAR_CX;c++){
                int hp=g_barreira[b][r][c];
                if(hp<=0) continue;
                uint32_t base=S->barreira_cor;
                uint32_t cor=(hp>=4)?base:(hp==3)?Shade(base,-24):
                             (hp==2)?Shade(base,-48):Shade(base,-72);
                int bx=g_bar_x[b]+c*BAR_BLK+sx;
                int by=g_bar_y+r*BAR_BLK+sy;
                graphics_fill_rect(bx,by,BAR_BLK,BAR_BLK,cor);
                if(hp<=2){
                    graphics_fill_rect(bx+1,by+1,1,1,S->fundo_topo);
                    if(hp==1) graphics_fill_rect(bx+3,by+3,1,1,S->fundo_topo);
                }
            }

    /* aliens */
    for(int r=0;r<AROWS;r++)
        for(int c=0;c<ACOLS;c++){
            Alien* a=&g_aliens[r][c];
            if(!a->vivo) continue;
            int ax=(int)(grid_x+c*CELL_W)+sx;
            int ay=(int)(grid_y+r*CELL_H)+sy;
            uint32_t cor=cor_tipo[a->tipo];
            if(a->tipo==3&&a->hp==1) cor=Shade(cor,-50);
            if(a->especial&&(tick/12)%2==0) cor=Shade(cor,60);
            Draw_Sprite(spr_alien[a->tipo][march_frame],8,11,ax,ay,3,cor);
        }

    if(ufo_ativo){
        uint32_t uc=((tick/6)%2==0)?0xFF60FF:0xFFA0FF;
        Draw_Sprite(spr_ufo,7,16,(int)ufo_x+sx,GY+22+sy,2,uc);
    }

    for(int i=0;i<MAX_TIROS;i++){
        Tiro* t=&g_tiros[i];
        if(!t->ativo) continue;
        uint32_t cor=t->tipo?0xFFE040:0x60FFA0;
        graphics_fill_rect((int)t->x-1+sx,(int)t->y+sy,3,10,cor);
        graphics_fill_rect((int)t->x+sx,(int)t->y+2+sy,1,6,0xFFFFFF);
    }

    for(int i=0;i<MAX_BOMBAS;i++){
        Bomba* b=&g_bombas[i];
        if(!b->ativo) continue;
        int bx=(int)b->x+sx, by=(int)b->y+sy;
        if(b->estilo==2){
            graphics_fill_rect(bx-3,by,7,7,0xFF60FF);
            graphics_fill_rect(bx-1,by+7,3,3,0xFFA0FF);
        } else if(b->estilo==1){
            int z=((tick/4)%2)?1:-1;
            graphics_fill_rect(bx-1+z,by,3,4,0xFF4040);
            graphics_fill_rect(bx-1-z,by+4,3,4,0xFF8040);
        } else {
            graphics_fill_rect(bx-1,by,3,8,0xFF4040);
        }
    }

    for(int i=0;i<MAX_DROPS;i++){
        Drop* d=&g_drops[i];
        if(!d->ativo) continue;
        int dx=(int)d->x-9+sx, dy=(int)d->y-5+sy;
        graphics_fill_rect(dx,dy,18,11,pu_cor[d->tipo]);
        graphics_fill_rect(dx,dy,18,2,Shade(pu_cor[d->tipo],60));
        Borda(dx,dy,18,11,0x000000);
        sys_draw_string(dx+6,dy+2,pu_letra[d->tipo],0x000000,1);
    }

    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        int qx=(int)p->x+sx, qy=(int)p->y+sy;
        if(qx<GX||qx>=GX+GW||qy<GY||qy>=GY+GH) continue;
        graphics_fill_rect(qx,qy,sz,sz,p->cor);
    }

    /* nave — cor escolhida no menu */
    if(!game_over||(tick/8)%2==0){
        uint32_t nc=tiro_triplo?0xC060FF:(tiro_duplo?0x40C060:Cfg_CorNave());
        Draw_Sprite(spr_nave,8,17,(int)nave_x+sx,NAVE_Y+sy,2,nc);
        if((tick/3)%2==0)
            graphics_fill_rect((int)nave_x+14+sx,NAVE_Y+16+sy,6,3,0xFF8020);

        if(escudo){
            uint32_t ec=(escudo_hp>=3)?0x40A0E0:
                        (escudo_hp==2)?0x3080B0:0x206080;
            int nx=(int)nave_x+sx;
            Borda(nx-5,NAVE_Y-6+sy,NAVE_W+10,NAVE_H+12,ec);
            Borda(nx-6,NAVE_Y-7+sy,NAVE_W+12,NAVE_H+14,Shade(ec,-30));
        }
    }

    Render_Cristais();

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
        Borda(GX+1,GY+1,GW-2,GH-2,fc);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);
}

/* ============================================================================
   [18] RENDER DO JOGO — cenario + mensagens + caixas + painel
============================================================================ */

static void Render_Game(void){
    Render_Cenario();

    if(msg_timer>0&&countdown==0&&count_vai_timer==0&&!si_no_menu){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    /* as caixas so aparecem fora do menu */
    if(si_no_menu){
        /* nada — o menu trata do seu proprio desenho */
    }
    else if(pausado){
        graphics_fill_rect(GX+GW/2-110,GY+GH/2-30,220,60,0x102040);
        Borda(GX+GW/2-110,GY+GH/2-30,220,60,0x4080D0);
        sys_draw_string(GX+GW/2-28,GY+GH/2-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(GX+GW/2-72,GY+GH/2+6,"ESC para continuar",0xFFD700,1);
    }
    else if(game_over){
        graphics_fill_rect(GX+GW/2-160,GY+GH/2-55,320,110,0x301010);
        Borda(GX+GW/2-160,GY+GH/2-55,320,110,0xA03030);
        const char* tit=invasao?"TERRA INVADIDA":"GAME OVER";
        sys_draw_string(GX+GW/2-(int)strlen(tit)*4,GY+GH/2-40,tit,0xFFFFFF,1);
        char b[64];
        b[0]='\0';
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(GX+GW/2-60,GY+GH/2-14,b,0xFFD700,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"COMBO MAX: "); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(GX+GW/2-68,GY+GH/2+2,b,0xC0C0C0,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"ONDA: "); num_cat(b,sizeof(b),onda);
        sys_draw_string(GX+GW/2-36,GY+GH/2+18,b,0x40D0FF,1);
        sys_draw_string(GX+GW/2-108,GY+GH/2+38,
                        "ESPACO ou R para recomecar",0xFFFF00,1);
    }
    else if(onda_limpa){
        graphics_fill_rect(GX+GW/2-175,GY+GH/2-62,350,124,0x103010);
        Borda(GX+GW/2-175,GY+GH/2-62,350,124,0x30A030);
        char b[64];
        if(onda>=N_ONDAS){
            sys_draw_string(GX+GW/2-56,GY+GH/2-46,"TERRA SALVA!",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"TOTAL: "); num_cat(b,sizeof(b),score);
            sys_draw_string(GX+GW/2-56,GY+GH/2-18,b,0xFFD700,1);
            sys_draw_string(GX+GW/2-100,GY+GH/2+30,
                            "ESPACO para jogar de novo",0xFFFF00,1);
        } else {
            sys_draw_string(GX+GW/2-56,GY+GH/2-46,"ONDA REPELIDA",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"BONUS: ");
            num_cat(b,sizeof(b),800+vidas*250+onda*100);
            sys_draw_string(GX+GW/2-56,GY+GH/2-18,b,0xFFD700,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"PROXIMO: ");
            if(onda<N_ONDAS) s_cat(b,sizeof(b),g_sector[onda].nome);
            sys_draw_string(GX+GW/2-140,GY+GH/2+4,b,0x60C0E0,1);
            sys_draw_string(GX+GW/2-108,GY+GH/2+34,
                            "ESPACO para a proxima onda",0xFFFF00,1);
        }
    }

    if(!pausado&&!game_over&&!onda_limpa&&!si_no_menu)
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
   [19] MENUS
   
   SI_RUNTIME.H ja entrou no topo.
   SI_MENU.H entra AQUI porque usa Render_Cenario, Borda, Shade,
   Draw_Sprite, s_copy, num_cat e si_no_menu.
============================================================================ */
#include "SI_MENU.H"

/* ============================================================================
   [20] IPC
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
   [21] COMANDOS DE UM DISPARO
============================================================================ */

static void Ir_Para_Menu(void){
    Audio_Stop();
    Cfg_Salvar();
    tela_actual=TELA_MENU;
    menu_sel=1;
    si_no_menu=1;
}

static void Tratar_Tecla(unsigned char k){
    if(k==0) return;

    if(k==' '){
        if(game_over){ Audio_Stop(); Novo_Jogo(); Iniciar_Contagem(); return; }
        if(onda_limpa){
            Audio_Stop();
            if(onda>=N_ONDAS) Novo_Jogo(); else Nova_Onda(onda+1);
            Iniciar_Contagem();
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
    if(k=='r'||k=='R'){
        Audio_Stop(); Novo_Jogo(); Iniciar_Contagem(); return;
    }
}

/* ============================================================================
   [22] MAIN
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

    /* Cena de fundo do menu: onda inicial montada, nave parada.
       Novo_Jogo() ja monta grelha, barreiras, estrelas e atmosfera. */
    Novo_Jogo();
    tick=0;
    msg_timer=0;

    tela_actual=TELA_MENU;
    menu_sel=0;
    si_no_menu=1;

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
                k_esq=k_dir=k_tiro=false;
                mouse_activo=false;
                kb_ant=0;
            }
        }

        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        /* ---------------- MENUS ---------------- */
        if(tela_actual!=TELA_JOGO){
            si_no_menu=1;

            if(focado){
                Menu_Input(kb,kb_ant);
                kb_ant=kb;
            }

            if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
                Tratar_Fechamento_Software();
                break;
            }
            si_no_menu=(tela_actual!=TELA_JOGO)?1:0;

            /* o audio continua a correr no menu, com musica suave */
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

        si_no_menu=0;

        /* ---------------- JOGO ---------------- */
        if(focado){
            k_esq  =(kb&KB_LEFT)!=0;
            k_dir  =(kb&KB_RIGHT)!=0;
            k_tiro =((kb&KB_SPACE)!=0||(kb&KB_UP)!=0)&&countdown==0;

            if((kb&KB_ESC)&&!(kb_ant&KB_ESC)){
                if(!game_over&&!onda_limpa){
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
                    if(game_over){
                        Audio_Stop(); Novo_Jogo(); Iniciar_Contagem();
                    }
                    else if(onda_limpa){
                        Audio_Stop();
                        if(onda>=N_ONDAS) Novo_Jogo(); else Nova_Onda(onda+1);
                        Iniciar_Contagem();
                    }
                    else if(!pausado&&countdown==0){
                        nave_alvo=(float)rx;
                        mouse_activo=true;
                        Atirar();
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
