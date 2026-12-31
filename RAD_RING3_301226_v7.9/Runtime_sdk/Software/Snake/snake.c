/* ============================================================================
   SNAKE LBF v3.0 — NOVA BASE DOS JOGOS LBF-OS
   Cobra procedural com 8 fases + INTEL HDA
   
   ARQUITECTURA EM TRES CAMADAS
   ---------------------------------------------------------------------------
   SN_CONFIG.H   limites e valores base       (compilacao)
   SN_RUNTIME.H  configuracao viva + paleta   (execucao, sem desenho)
   SN_MENU.H     menu sobre o jogo            (execucao, com desenho)
   snake.c       motor do jogo + musica
   
   ORDEM DE INCLUDE
   ---------------------------------------------------------------------------
   1. headers do sistema
   2. SN_CONFIG.H + SN_RUNTIME.H      <- no topo
   3. ... codigo do jogo ...
   4. SN_MENU.H na seccao [14]        <- depois do Render_Cenario
   
   ---------------------------------------------------------------------------
   AUDIO — HDA nao-blocante, orcamento por tempo real
   ---------------------------------------------------------------------------
   Blocos de 40 ms produzidos a cada 45 ms reais = 89% do consumo.
   
   ---------------------------------------------------------------------------
   MUSICA — tema tradicional estilo Snake
   ---------------------------------------------------------------------------
   Marchinha russa saltitante, o caracteristico tema do genero.
   32 compassos, melodia em staccato + baixo caminhante + bateria.
   Vive na seccao [5b], dentro deste ficheiro.
   
   ---------------------------------------------------------------------------
   JOGABILIDADE — intacta da v2.3
   ---------------------------------------------------------------------------
   Input por estado fisico com deteccao de borda.
   Escudo recua g_corpo E g_prev (sem corrupcao na interpolacao).
   Init_Cobra antes de Spawn_Comida.
   Spawn com fallback por varredura.
   Timers congelam na pausa.
   Fila de direccoes valida contra reversao em cadeia.
   
   CONTROLES
     WASD / setas    direcao
     Mouse           clique na arena guia a cobra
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

/* --- camada de configuracao: limites primeiro, estado vivo depois --- */
#include "SN_CONFIG.H"
#include "SN_RUNTIME.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

/* ============================================================================
   [1] CONSTANTES DERIVADAS
============================================================================ */

#define APP_TITLE   CFG_NOME_JOGO " " CFG_VERSAO

#define MAX_CORPO   SN_MAX_CORPO
#define MAX_PARTS   SN_MAX_PARTS
#define N_FASES     SN_N_FASES

#define HS_FILE     CFG_HS_FILE
#define M_PI_F      3.14159265358979f

#define PASSO_PISO_ABS  CFG_PASSO_PISO
#define PODER_FRAMES    CFG_PODER_FRAMES

#define MAX_FOGO_ART    170
#define MAX_CONFETE     90

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
============================================================================ */

static void Novo_Jogo(void);
static void Nova_Fase(int f);
static void Tratar_Fechamento_Software(void);
static void Render_Cenario(void);
static void Render_Game(void);
static void Render_Painel(void);

static uint32_t Shade(uint32_t c,int d);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Salvar_Hiscore(void);
static void Audio_Stop(void);
static void Enfileirar_Dir(int dx,int dy);
static void Spawn_Comida(void);
static void Gerar_Musica(int f);

/* ============================================================================
   [3] TIPOS E TABELAS
============================================================================ */

typedef struct { int x,y; } Cel;
typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
typedef struct { float x,y,dx,dy; int vida,maxvida; uint32_t cor; } FogoArt;
typedef struct { float x,y,vy,vx; int fase,tam; uint32_t cor; } Confete;

#define C_NORMAL    0
#define C_DOURADA   1
#define C_RAPIDA    2
#define C_LENTA     3
#define N_COMIDA    4

static const uint32_t cor_comida[N_COMIDA] = {
    0xE04050, 0xFFD700, 0x40C0FF, 0xA060E0
};
static const char* nome_comida[N_COMIDA] = {
    "NORMAL","DOURADA","RAPIDA","LENTA"
};
static const int pts_comida[N_COMIDA] = { 10,50,20,15 };

#define P_ESCUDO    0
#define P_IMA       1
#define P_DOBRO     2
#define P_WRAP      3
#define N_PODER     4

static const char* nome_poder[N_PODER] = {
    "ESCUDO","IMA","PONTOS x2","ATRAVESSAR"
};
static const uint32_t cor_poder[N_PODER] = {
    0x40A0E0, 0xFF8040, 0xFFD700, 0x40E0A0
};
static const char* letra_poder[N_PODER] = { "E","I","X","W" };

/* ============================================================================
   [4] ESTADO
============================================================================ */

static int sn_no_menu = 1;

static Cel g_corpo[MAX_CORPO];
static Cel g_prev[MAX_CORPO];
static int g_len;
static int g_dir_x,g_dir_y;

static int g_fila_dx[2],g_fila_dy[2];
static int g_fila_n;

static bool g_obs[ROWS][COLS];
static int  g_n_obs;

static Cel  g_comida;
static int  g_tipo_comida;
static int  g_comida_timer;
static bool g_especial;

static Cel  g_poder_cel;
static int  g_poder_tipo;
static bool g_poder_no_chao;
static int  g_poder_spawn_timer;

static Particula g_parts[MAX_PARTS];

static FogoArt g_fart[MAX_FOGO_ART];
static Confete g_conf[MAX_CONFETE];
static bool celebrando=false;
static int  celeb_timer=0, prox_fogo=0;

static int vidas,score,fase,hiscore;
static int combo,combo_max,combo_timer;
static int coletas,meta;
static int poder[N_PODER];
static int poder_dur;               /* duracao efectiva, com dificuldade */

static float passo_frames;
static int   passo_alvo;
static int   g_frame_cont;
static float g_interp=0.0f;

static int tick,msg_timer,shake,flash;
static char msg[64];

static bool pausado=false,mudo=false;
static bool game_over=false,fase_limpa=false;
static bool esperando=true;

static uint32_t rng_state=20240601u;

/* ============================================================================
   [4b] HELPERS
============================================================================ */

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
    int r=(int)((c>>16)&0xFF)+d, g=(int)((c>>8)&0xFF)+d, b=(int)(c&0xFF)+d;
    if(r<0)r=0; if(r>255)r=255;
    if(g<0)g=0; if(g>255)g=255;
    if(b<0)b=0; if(b>255)b=255;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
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

static void Atualizar_Passo_Alvo(void){
    passo_alvo=(int)(passo_frames+0.5f);
    if(passo_alvo<PASSO_PISO_ABS) passo_alvo=PASSO_PISO_ABS;
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    if(!Cfg.particulas) return;
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=0.8f+frand()*2.8f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd;
            g_parts[i].vida=10+rand_int(12);
            g_parts[i].cor=cor;
            break;
        }
}

/* ============================================================================
   [5] AUDIO — HDA NAO-BLOCANTE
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
    S_COME=0,S_DOURADA,S_ESPECIAL,S_MORTE,S_FASE,
    S_GAMEOVER,S_PODER,S_ESCUDO,S_COMBO,S_INICIO,
    S_FOGO_ART,S_CAMPEAO,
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
            case S_ESCUDO:
                n=6500; break;
            case S_COME: case S_DOURADA: case S_ESPECIAL:
            case S_PODER: case S_COMBO: case S_FOGO_ART:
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
                case S_COME:
                    freq=600.0f+700.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.3f+msin(acc*2.5f)*0.1f)
                        *15000.0f*env;
                    break;
                case S_DOURADA:{
                    int d=(int)(t*4.0f);
                    float mult[]={1.0f,1.25f,1.5f,2.0f};
                    freq=700.0f*mult[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)
                        *15000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_ESPECIAL:
                    freq=1100.0f+500.0f*msin(t*30.0f);
                    val=(msin(acc)*0.6f+msin(acc*3.0f)*0.4f)*13000.0f*env;
                    break;
                case S_MORTE:
                    freq=460.0f-420.0f*t;
                    if(freq<35.0f) freq=35.0f;
                    val=(msin(acc)*0.7f+(frand()-0.5f)*0.3f)*18000.0f*env;
                    break;
                case S_FASE:{
                    int d=(int)(t*6.0f);
                    float mult[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=420.0f*mult[d>5?5:d];
                    float loc=(t*6.0f)-(float)d;
                    val=msin(acc)*15000.0f*(1.0f-loc*0.45f);
                    break;}
                case S_GAMEOVER:{
                    int d=(int)(t*4.0f);
                    float mult[]={1.0f,0.8f,0.63f,0.5f};
                    freq=380.0f*mult[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)
                        *16000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_PODER:
                    freq=500.0f+900.0f*t;
                    val=msin(acc)*14000.0f*(1.0f-t*0.55f);
                    break;
                case S_ESCUDO:
                    freq=750.0f+250.0f*msin(t*28.0f);
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*12000.0f*env;
                    break;
                case S_COMBO:
                    freq=800.0f+400.0f*msin(t*22.0f);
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
                    float mult[]={1.0f,1.5f,2.0f};
                    freq=440.0f*mult[d>2?2:d];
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
   [5b] MUSICA — TEMA TRADICIONAL ESTILO SNAKE
   
   Vive AQUI, dentro do ficheiro do jogo, como nos outros jogos da base.
   
   Marchinha russa saltitante em modo menor — o caracteristico tema
   do genero Snake. Melodia em staccato com movimento descendente,
   baixo caminhante em oitavas, harmonia no contratempo e bateria leve.
   
   Estrutura: 32 compassos de 4 tempos, 8 colcheias cada = 256 posicoes.
   A 144 BPM dao ~27 segundos, em loop continuo.
   
     Compassos  0..15  SECCAO A — o tema principal
     Compassos 16..31  SECCAO B — a resposta ascendente
   
   Oito transposicoes, uma por fase.
============================================================================ */

#define MUS_BPM         144
#define MUS_PASSOS_COMP 8
#define MUS_COMPASSOS   32
#define MUS_TOTAL       (MUS_PASSOS_COMP * MUS_COMPASSOS)

/* Escala cromatica a partir de MI (modo menor):
   0=mi 2=fa# 3=sol 5=la 7=si 8=do 10=re 12=mi
   14=fa# 15=sol 17=la 19=si 20=do 22=re 24=mi
   -1 = silencio (staccato) */

static const int8_t mus_mel[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    /* --- SECCAO A: o tema saltitante --- */
    /* c01 */ {  7, 7,-1, 3,  5, 5,-1, 3 },
    /* c02 */ {  2, 2,-1, 0,  2, 2,-1,-1 },
    /* c03 */ {  0, 0,-1,-3,  0, 0,-1, 3 },
    /* c04 */ {  5, 5,-1, 3,  2, 2,-1,-1 },
    /* c05 */ {  7, 7,-1, 3,  5, 5,-1, 3 },
    /* c06 */ {  2, 2,-1, 0,  2, 2,-1,-1 },
    /* c07 */ {  0, 0,-1,-3,  0, 0,-1, 3 },
    /* c08 */ {  5, 5,-1, 3,  2, 2,-1,-1 },
    /* c09 */ {  8, 8,-1, 7,  5, 5,-1, 3 },
    /* c10 */ {  5, 5,-1, 3,  2, 2,-1, 0 },
    /* c11 */ { -3,-3,-1, 0,  2, 2,-1, 3 },
    /* c12 */ {  5, 5,-1, 3,  2, 2,-1,-1 },
    /* c13 */ {  8, 8,-1, 7,  5, 5,-1, 3 },
    /* c14 */ {  5, 5,-1, 3,  2, 2,-1, 0 },
    /* c15 */ { -3,-3,-1, 0,  2, 2,-1, 3 },
    /* c16 */ {  7, 7,-1,-1, -1,-1,-1,-1 },
    /* --- SECCAO B: a resposta ascendente --- */
    /* c17 */ { 12,12,-1,10,  8, 8,-1, 7 },
    /* c18 */ {  5, 5,-1, 3,  5, 5,-1,-1 },
    /* c19 */ { 10,10,-1, 8,  7, 7,-1, 5 },
    /* c20 */ {  3, 3,-1, 2,  3, 3,-1,-1 },
    /* c21 */ { 12,12,-1,10,  8, 8,-1, 7 },
    /* c22 */ {  5, 5,-1, 3,  5, 5,-1,-1 },
    /* c23 */ { 10,10,-1,12, 15,15,-1,12 },
    /* c24 */ { 10,10,-1, 8,  7, 7,-1,-1 },
    /* c25 */ {  7, 7,-1, 3,  5, 5,-1, 3 },
    /* c26 */ {  2, 2,-1, 0,  2, 2,-1,-1 },
    /* c27 */ {  0, 0,-1,-3,  0, 0,-1, 3 },
    /* c28 */ {  5, 5,-1, 3,  2, 2,-1,-1 },
    /* c29 */ {  8, 8,-1, 7,  5, 5,-1, 3 },
    /* c30 */ {  5, 5,-1, 3,  2, 2,-1, 0 },
    /* c31 */ { -3,-3,-1, 0,  2, 2,-1, 3 },
    /* c32 */ {  7, 7, 7, 7,  0,-1,-1,-1 }
};

/* Baixo caminhante: oitavas alternadas */
static const int8_t mus_baixo[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    {  0,-1,-12,-1,  7,-1, -5,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -3,-1,-15,-1,  4,-1, -8,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    {  0,-1,-12,-1,  7,-1, -5,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -3,-1,-15,-1,  4,-1, -8,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    {  8,-1, -4,-1,  3,-1, -9,-1 },
    {  5,-1, -7,-1,  0,-1,-12,-1 },
    { -3,-1,-15,-1,  2,-1,-10,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    {  8,-1, -4,-1,  3,-1, -9,-1 },
    {  5,-1, -7,-1,  0,-1,-12,-1 },
    { -3,-1,-15,-1,  2,-1,-10,-1 },
    {  0,-1,-12,-1,  0,-1,  7,-1 },
    {  0,-1,-12,-1,  0,-1,-12,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -2,-1,-14,-1, -2,-1,-14,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    {  0,-1,-12,-1,  0,-1,-12,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -2,-1,-14,-1,  3,-1, -9,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    {  0,-1,-12,-1,  7,-1, -5,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -3,-1,-15,-1,  4,-1, -8,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    {  8,-1, -4,-1,  3,-1, -9,-1 },
    {  5,-1, -7,-1,  0,-1,-12,-1 },
    { -3,-1,-15,-1,  2,-1,-10,-1 },
    {  0,-1,-12,-1,  0,-1,  7,-1 }
};

/* Harmonia: um acorde por compasso, no contratempo */
static const int8_t mus_harm[MUS_COMPASSOS] = {
     3, 0,-1, 0,  3, 0,-1, 0,
     3, 0,-1, 0,  3, 0,-1, 3,
     3,-2, 1, 0,  3,-2, 1, 0,
     3, 0,-1, 0,  3, 0,-1, 3
};

/* Bateria: 1=bumbo 2=caixa 3=chimbal */
static const int8_t mus_bat[MUS_PASSOS_COMP] = {
    1, 0, 3, 0,  2, 0, 3, 0
};

/* Transposicao por fase, em semitons */
static const int mus_transp[N_FASES] = {
     0, -3, -5, +5, +2, -7, +7, -1
};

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
    const float passo_fr=(sr*60.0f)/((float)MUS_BPM*2.0f);

    float f_base=mus_freq(329.63f,mus_transp[f-1]);   /* MI */

    float am=0, ab=0, ah=0, ar=0;
    float fm=0, fb=0, fh=0;
    int mel_ant=-999, bx_ant=-999;
    float env_m=0, env_b=0, env_h=0;
    float noise_lp=0;

    for(int i=0;i<MUS_FRAMES;i++){
        float pos_f=(float)i/passo_fr;
        int pos=(int)pos_f;
        while(pos>=MUS_TOTAL) pos-=MUS_TOTAL;
        float frac=pos_f-(float)(int)pos_f;
        while(frac>=1.0f) frac-=1.0f;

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
            env_m-=1.0f/(passo_fr*0.88f);
            if(env_m<0.0f) env_m=0.0f;
        }

        /* ---- BAIXO ---- */
        int nb=mus_baixo[comp][sub];
        if(nb!=bx_ant){
            if(nb>=-30){
                fb=mus_freq(f_base,nb-12);
                env_b=1.0f;
            } else {
                env_b*=0.52f;
            }
            bx_ant=nb;
        }
        if(env_b>0.0f){
            env_b-=1.0f/(passo_fr*1.20f);
            if(env_b<0.0f) env_b=0.0f;
        }

        /* ---- HARMONIA no contratempo ---- */
        if(sub==2||sub==6){
            fh=mus_freq(f_base,(int)mus_harm[comp]-12);
            env_h=0.80f;
        }
        if(env_h>0.0f){
            env_h-=1.0f/(passo_fr*0.44f);
            if(env_h<0.0f) env_h=0.0f;
        }

        /* ---- BATERIA ---- */
        int bat=mus_bat[sub];
        float vbat=0.0f;
        if(bat>0 && frac<0.28f){
            float tb=frac/0.28f;
            float eb=(1.0f-tb)*(1.0f-tb);
            noise_lp=noise_lp*0.72f+(frand()-0.5f)*0.28f;
            if(bat==1){
                float fbk=110.0f-70.0f*tb;
                ar+=(2.0f*M_PI_F*fbk)/sr;
                if(ar>2.0f*M_PI_F) ar-=2.0f*M_PI_F;
                vbat=msin(ar)*0.52f*eb;
            } else if(bat==2){
                vbat=noise_lp*0.66f*eb;
            } else {
                vbat=(frand()-0.5f)*0.24f*eb*eb;
            }
        }

        /* ---- OSCILADORES ---- */
        am+=(2.0f*M_PI_F*fm)/sr; if(am>2.0f*M_PI_F) am-=2.0f*M_PI_F;
        ab+=(2.0f*M_PI_F*fb)/sr; if(ab>2.0f*M_PI_F) ab-=2.0f*M_PI_F;
        ah+=(2.0f*M_PI_F*fh)/sr; if(ah>2.0f*M_PI_F) ah-=2.0f*M_PI_F;

        float s=msin(am);
        float mel=s*0.68f + msin(am*2.0f)*0.20f + msin(am*3.0f)*0.10f;
        float baixo=msin(ab)*0.80f + msin(ab*2.0f)*0.14f;
        float harm=msin(ah)*0.56f + msin(ah*1.189f)*0.28f;

        /* [FIX v3.1] pesos aumentados — a musica estava baixa mesmo
           a 100%. Melodia e baixo sobem, harmonia acompanha. */
        float v = mel   * env_m * 0.52f
                + baixo * env_b * 0.42f
                + harm  * env_h * 0.22f
                + vbat  * 0.30f;

        float tg=(float)i/(float)MUS_FRAMES;
        if(tg<0.003f)      v*=tg/0.003f;
        else if(tg>0.997f) v*=(1.0f-tg)/0.003f;

        int16_t sv=(int16_t)(v*11000.0f);
        g_musica[i*2]  =sv;
        g_musica[i*2+1]=(int16_t)((int32_t)sv*94/100);
    }

    mus_pos=0;
    mus_pronta=true;
}

/* ============================================================================
   [5c] MISTURA E ENVIO
============================================================================ */

static float Vol_Do_Evento(int id){
    switch(id){
        case S_COME: case S_ESPECIAL:   return Cfg.vol_come    /100.0f;
        case S_DOURADA:                 return Cfg.vol_dourada /100.0f;
        case S_PODER:                   return Cfg.vol_poder   /100.0f;
        case S_ESCUDO:                  return Cfg.vol_escudo  /100.0f;
        case S_MORTE: case S_GAMEOVER:  return Cfg.vol_morte   /100.0f;
        case S_FASE: case S_INICIO:
        case S_CAMPEAO: case S_FOGO_ART:return Cfg.vol_fase    /100.0f;
        case S_COMBO:                   return Cfg.vol_combo   /100.0f;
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
    if(fase_limpa)  mus_vol*=0.45f;
    if(celebrando)  mus_vol*=0.30f;
    if(sn_no_menu)  mus_vol*=0.85f;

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
   [6] HIGH SCORE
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
   [7] MAPAS PROCEDURAIS
============================================================================ */

static bool Zona_Segura(int x,int y){
    if(y>=12&&y<=16&&x>=4&&x<=16) return true;
    if(x<=1||x>=COLS-2||y<=1||y>=ROWS-2) return true;
    return false;
}

static void Limpar_Map(void){
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++)
            g_obs[r][c]=false;
    g_n_obs=0;
}

static void Por_Bloco(int x,int y){
    if(x<0||x>=COLS||y<0||y>=ROWS) return;
    if(Zona_Segura(x,y)) return;
    if(g_obs[y][x]) return;
    g_obs[y][x]=true;
    g_n_obs++;
}

static void Por_Linha_H(int x0,int x1,int y){
    for(int x=x0;x<=x1;x++) Por_Bloco(x,y);
}

static void Gerar_Mapa(int f){
    Limpar_Map();

    switch(f){
        case 1:
            break;

        case 2:
            for(int x=4;x<COLS-4;x++){
                if(x!=10&&x!=16&&x!=22) Por_Bloco(x,4);
                if(x!=10&&x!=16&&x!=22) Por_Bloco(x,ROWS-5);
            }
            for(int y=4;y<ROWS-4;y++){
                if(y!=10&&y!=14&&y!=20) Por_Bloco(4,y);
                if(y!=10&&y!=14&&y!=20) Por_Bloco(COLS-5,y);
            }
            break;

        case 3:{
            int cx=COLS/2, cy=ROWS/2;
            for(int x=cx-6;x<=cx+6;x++){
                Por_Bloco(x,cy-1);
                Por_Bloco(x,cy);
                Por_Bloco(x,cy+1);
            }
            for(int y=cy-6;y<=cy+6;y++){
                Por_Bloco(cx-1,y);
                Por_Bloco(cx,y);
                Por_Bloco(cx+1,y);
            }
            break;}

        case 4:
            for(int x=6;x<COLS-4;x+=5){
                int h=4+rand_int(6);
                int y0=(x%10==1)?3:ROWS-3-h;
                for(int y=y0;y<y0+h;y++) Por_Bloco(x,y);
            }
            break;

        case 5:{
            int cx=COLS/2, cy=ROWS/2;
            for(int d=0;d<8;d++){
                Por_Bloco(cx+d,cy-d);
                Por_Bloco(cx+d,cy+d);
                Por_Bloco(cx-d,cy-d);
                Por_Bloco(cx-d,cy+d);
            }
            for(int d=0;d<5;d++){
                Por_Bloco(cx+10+d,cy-d);
                Por_Bloco(cx+10+d,cy+d);
                Por_Bloco(cx-10-d,cy-d);
                Por_Bloco(cx-10-d,cy+d);
            }
            break;}

        case 6:
            for(int y=5;y<ROWS-3;y+=5){
                int abertura=4+rand_int(8);
                for(int x=3;x<COLS-3;x++){
                    if(x>=abertura&&x<abertura+6) continue;
                    Por_Bloco(x,y);
                }
            }
            break;

        case 7:{
            int tw=4, th=4;
            for(int dy=0;dy<th;dy++)
                for(int dx=0;dx<tw;dx++){
                    Por_Bloco(3+dx,3+dy);
                    Por_Bloco(COLS-4-dx,3+dy);
                    Por_Bloco(3+dx,ROWS-4-dy);
                    Por_Bloco(COLS-4-dx,ROWS-4-dy);
                }
            Por_Linha_H(8,COLS-9,ROWS/2);
            for(int k=-1;k<=1;k++){
                int cc=COLS/2+k;
                if(g_obs[ROWS/2][cc]){
                    g_obs[ROWS/2][cc]=false;
                    g_n_obs--;
                }
            }
            break;}

        case 8:{
            int n=30+rand_int(20);
            for(int i=0;i<n;i++){
                int x=3+rand_int(COLS-6);
                int y=3+rand_int(ROWS-6);
                Por_Bloco(x,y);
                if(frand()<0.4f) Por_Bloco(x+1,y);
                if(frand()<0.3f) Por_Bloco(x,y+1);
            }
            break;}
    }
}

/* ============================================================================
   [8] SPAWN E INICIALIZACAO
============================================================================ */

static bool Cel_Livre(int x,int y){
    if(x<0||x>=COLS||y<0||y>=ROWS) return false;
    if(g_obs[y][x]) return false;
    for(int i=0;i<g_len;i++)
        if(g_corpo[i].x==x&&g_corpo[i].y==y) return false;
    if(g_poder_no_chao&&g_poder_cel.x==x&&g_poder_cel.y==y) return false;
    return true;
}

static bool Achar_Celula_Livre(Cel* out){
    for(int t=0;t<400;t++){
        int x=rand_int(COLS), y=rand_int(ROWS);
        if(Cel_Livre(x,y)){ out->x=x; out->y=y; return true; }
    }
    int y0=rand_int(ROWS);
    for(int k=0;k<ROWS;k++){
        int y=(y0+k)%ROWS;
        for(int x=0;x<COLS;x++)
            if(Cel_Livre(x,y)){ out->x=x; out->y=y; return true; }
    }
    return false;
}

static void Spawn_Comida(void){
    Cel c;
    if(!Achar_Celula_Livre(&c)){
        fase_limpa=true;
        return;
    }
    g_comida=c;

    float r=frand();
    if(r<0.08f)      g_tipo_comida=C_DOURADA;
    else if(r<0.18f) g_tipo_comida=C_RAPIDA;
    else if(r<0.26f) g_tipo_comida=C_LENTA;
    else             g_tipo_comida=C_NORMAL;

    g_especial=(g_tipo_comida!=C_NORMAL);
    g_comida_timer=g_especial?(360+rand_int(240)):0;
}

static void Spawn_Poder(void){
    Cel c;
    if(!Achar_Celula_Livre(&c)) return;
    g_poder_cel=c;
    g_poder_tipo=rand_int(N_PODER);
    g_poder_no_chao=true;
    g_poder_spawn_timer=480;
}

static void Init_Cobra(void){
    g_len=4;
    for(int i=0;i<g_len;i++){
        g_corpo[i].x=10-i;
        g_corpo[i].y=14;
        g_prev[i]=g_corpo[i];
    }
    g_dir_x=1; g_dir_y=0;
    g_fila_n=0;
    g_frame_cont=0;
    g_interp=0.0f;
}

static void Parar_Celebracao(void){
    celebrando=false;
    for(int i=0;i<MAX_FOGO_ART;i++) g_fart[i].vida=0;
}

static void Nova_Fase(int f){
    if(f<1) f=1;
    if(f>N_FASES) f=N_FASES;
    fase=f;
    Gerar_Mapa(f);

    Parar_Celebracao();

    /* ordem correcta: a cobra primeiro, depois a comida */
    g_poder_no_chao=false;
    Init_Cobra();
    Spawn_Comida();
    g_poder_spawn_timer=300+rand_int(300);

    poder_dur=Cfg_PoderFrames();
    for(int i=0;i<N_PODER;i++) poder[i]=0;
    coletas=0;
    meta=Cfg_MetaFase(f);
    combo=0;
    combo_timer=0;

    passo_frames=Cfg_PassoFase(f);
    Atualizar_Passo_Alvo();

    Gerar_Musica(f);
    aud_iniciado=0;

    fase_limpa=false;
    esperando=false;

    char m[64];
    s_copy(m,sizeof(m),"FASE ");
    num_cat(m,sizeof(m),f);
    Msg(m);
}

static void Novo_Jogo(void){
    vidas=Cfg.vidas_ini;
    score=0; combo=0; combo_max=0;
    game_over=false; pausado=false;
    shake=0; flash=0;
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;
    Nova_Fase(Cfg.fase_ini);
}

static void Perder_Vida(void){
    vidas--;
    combo=0;
    shake=14; flash=8;
    for(int i=0;i<N_PODER;i++) poder[i]=0;
    Parar_Celebracao();

    float cx=GX+g_corpo[0].x*TILE+TILE*0.5f;
    float cy=GY+g_corpo[0].y*TILE+TILE*0.5f;
    Spawn_Parts(cx,cy,Cfg_CorCabeca(),20);

    if(vidas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
    } else {
        Tocar(S_MORTE,2);
        g_poder_no_chao=false;
        Init_Cobra();
        Spawn_Comida();
        Msg("VIDA PERDIDA");
    }
}

/* ============================================================================
   [8b] COMEMORACAO FINAL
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
    Tocar(S_CAMPEAO,2);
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
   [9] LOGICA
============================================================================ */

static void Enfileirar_Dir(int dx,int dy){
    int ult_dx=g_dir_x, ult_dy=g_dir_y;
    if(g_fila_n>0){
        ult_dx=g_fila_dx[g_fila_n-1];
        ult_dy=g_fila_dy[g_fila_n-1];
    }
    if(dx==-ult_dx&&dy==-ult_dy) return;
    if(dx==ult_dx&&dy==ult_dy) return;
    if(g_fila_n>=2) return;
    g_fila_dx[g_fila_n]=dx;
    g_fila_dy[g_fila_n]=dy;
    g_fila_n++;
}

static void Aplicar_Poder(int tipo){
    poder[tipo]=poder_dur;
    Tocar(S_PODER,1);
    Msg(nome_poder[tipo]);
}

static void Coletar_Comida(void){
    int pts=pts_comida[g_tipo_comida]*(1+(fase-1)/2);
    if(poder[P_DOBRO]>0) pts*=2;

    combo++;
    combo_timer=CFG_COMBO_JANELA;
    if(combo>combo_max) combo_max=combo;
    int mult=1+combo/5;
    if(mult>4) mult=4;
    pts*=mult;

    score+=pts;
    coletas++;

    if(g_len<MAX_CORPO){
        g_corpo[g_len]=g_corpo[g_len-1];
        g_prev[g_len]=g_corpo[g_len];
        g_len++;
    }

    switch(g_tipo_comida){
        case C_DOURADA:
            Tocar(S_DOURADA,1);
            break;
        case C_RAPIDA:
            passo_frames-=0.8f;
            if(passo_frames<2.5f) passo_frames=2.5f;
            Atualizar_Passo_Alvo();
            Tocar(S_COME,0);
            break;
        case C_LENTA:
            passo_frames+=1.2f;
            if(passo_frames>16.0f) passo_frames=16.0f;
            Atualizar_Passo_Alvo();
            Tocar(S_COME,0);
            break;
        default:
            Tocar(S_COME,0);
            break;
    }

    if(combo>=3&&combo%3==0) Tocar(S_COMBO,1);

    float cx=GX+g_comida.x*TILE+TILE*0.5f;
    float cy=GY+g_comida.y*TILE+TILE*0.5f;
    Spawn_Parts(cx,cy,cor_comida[g_tipo_comida],8);

    if(!g_poder_no_chao&&frand()<0.15f) Spawn_Poder();

    if(coletas>=meta){
        fase_limpa=true;
        score+=500+vidas*150;
        if(fase>=N_FASES){
            Iniciar_Celebracao();
            Msg("CAMPEAO DO SNAKE!");
        } else {
            Tocar(S_FASE,2);
            Msg("FASE CONCLUIDA!");
        }
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
    } else {
        Spawn_Comida();
    }
}

/* recua g_corpo E g_prev — sem corrupcao na interpolacao */
static void Recuar_Passo(void){
    for(int i=0;i<g_len;i++) g_corpo[i]=g_prev[i];
    g_frame_cont=0;
    g_interp=0.0f;
}

static void Passo_Cobra(void){
    for(int i=0;i<g_len;i++) g_prev[i]=g_corpo[i];

    if(g_fila_n>0){
        g_dir_x=g_fila_dx[0];
        g_dir_y=g_fila_dy[0];
        for(int i=0;i<g_fila_n-1;i++){
            g_fila_dx[i]=g_fila_dx[i+1];
            g_fila_dy[i]=g_fila_dy[i+1];
        }
        g_fila_n--;
    }

    for(int i=g_len-1;i>0;i--)
        g_corpo[i]=g_corpo[i-1];

    g_corpo[0].x+=g_dir_x;
    g_corpo[0].y+=g_dir_y;

    if(poder[P_WRAP]>0){
        if(g_corpo[0].x<0) g_corpo[0].x=COLS-1;
        if(g_corpo[0].x>=COLS) g_corpo[0].x=0;
        if(g_corpo[0].y<0) g_corpo[0].y=ROWS-1;
        if(g_corpo[0].y>=ROWS) g_corpo[0].y=0;
    }

    int hx=g_corpo[0].x, hy=g_corpo[0].y;
    bool morreu=false;

    if(hx<0||hx>=COLS||hy<0||hy>=ROWS){
        if(poder[P_WRAP]<=0) morreu=true;
    }

    if(!morreu&&hx>=0&&hx<COLS&&hy>=0&&hy<ROWS){
        if(g_obs[hy][hx]){
            if(poder[P_ESCUDO]>0){
                poder[P_ESCUDO]=0;
                Tocar(S_ESCUDO,1);
                Msg("ESCUDO ABSORVEU!");
                Recuar_Passo();
                return;
            }
            morreu=true;
        }
    }

    if(!morreu){
        for(int i=1;i<g_len;i++){
            if(g_corpo[i].x==hx&&g_corpo[i].y==hy){
                if(poder[P_ESCUDO]>0){
                    poder[P_ESCUDO]=0;
                    Tocar(S_ESCUDO,1);
                    Msg("ESCUDO ABSORVEU!");
                    Recuar_Passo();
                    return;
                }
                morreu=true;
                break;
            }
        }
    }

    if(morreu){ Perder_Vida(); return; }

    if(hx==g_comida.x&&hy==g_comida.y)
        Coletar_Comida();

    if(g_poder_no_chao&&hx==g_poder_cel.x&&hy==g_poder_cel.y){
        g_poder_no_chao=false;
        Aplicar_Poder(g_poder_tipo);
    }
}

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.12f; p->dx*=0.98f;
        p->vida--;
    }
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    Update_Parts();
    Update_Celebracao();

    if(pausado||game_over||fase_limpa||esperando) return;

    if(combo_timer>0){ combo_timer--; if(combo_timer==0) combo=0; }

    for(int i=0;i<N_PODER;i++)
        if(poder[i]>0) poder[i]--;

    if(g_comida_timer>0){
        g_comida_timer--;
        if(g_comida_timer==0) Spawn_Comida();
    }

    if(g_poder_no_chao){
        g_poder_spawn_timer--;
        if(g_poder_spawn_timer<=0) g_poder_no_chao=false;
    } else {
        g_poder_spawn_timer--;
        if(g_poder_spawn_timer<=0){
            if(frand()<0.3f) Spawn_Poder();
            else g_poder_spawn_timer=180;
        }
    }

    if(poder[P_IMA]>0&&tick%30==0){
        int dx=g_corpo[0].x-g_comida.x;
        int dy=g_corpo[0].y-g_comida.y;
        if(dx>0&&Cel_Livre(g_comida.x+1,g_comida.y)) g_comida.x++;
        else if(dx<0&&Cel_Livre(g_comida.x-1,g_comida.y)) g_comida.x--;
        else if(dy>0&&Cel_Livre(g_comida.x,g_comida.y+1)) g_comida.y++;
        else if(dy<0&&Cel_Livre(g_comida.x,g_comida.y-1)) g_comida.y--;
    }

    int alvo=passo_alvo-((g_len-4)/40);
    if(alvo<PASSO_PISO_ABS) alvo=PASSO_PISO_ABS;

    g_frame_cont++;
    if(g_frame_cont>=alvo){
        g_frame_cont=0;
        Passo_Cobra();
    }

    if(Cfg.interpol){
        g_interp=(float)g_frame_cont/(float)alvo;
        if(g_interp>1.0f) g_interp=1.0f;
    } else {
        g_interp=1.0f;
    }
}

/* ============================================================================
   [10] PAINEL
============================================================================ */

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"SNAKE",0x40FF80,1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,0x607090,1);
    graphics_fill_rect(PX+PW-46,y-1,14,10,Cfg_CorCabeca());
    graphics_fill_rect(PX+PW-32,y-1,14,10,Cfg_CorCorpo());
    Borda(PX+PW-47,y-2,30,12,0x506878);
    y+=18;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"FASE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),fase);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),N_FASES);
    s_cat(b,sizeof(b),"  "); s_cat(b,sizeof(b),Cfg_DifNome());
    sys_draw_string(PX+12,y,b,0x40D0FF,1); y+=16;

    sys_draw_string(PX+12,y,"VIDAS",0x8090A0,1); y+=13;
    for(int i=0;i<vidas&&i<6;i++){
        int nx=PX+12+i*14;
        graphics_fill_rect(nx+4,y,3,3,Cfg_CorCabeca());
        graphics_fill_rect(nx,y+3,11,4,Cfg_CorCorpo());
    }
    y+=17;

    sys_draw_string(PX+12,y,"COMBO",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),combo);
    if(combo>=3){
        int m=1+combo/5; if(m>4)m=4;
        s_cat(b,sizeof(b),"  x"); num_cat(b,sizeof(b),m);
    }
    sys_draw_string(PX+12,y,b,combo>=3?0xFF8000:0xC0C0C0,1); y+=16;

    sys_draw_string(PX+12,y,"TAMANHO",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),g_len);
    sys_draw_string(PX+12,y,b,0xC0C0C0,1); y+=14;

    graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
    if(meta>0){
        int w=(PW-24)*coletas/meta;
        if(w>PW-24) w=PW-24;
        graphics_fill_rect(PX+12,y,w,6,Cfg_CorCabeca());
    }
    b[0]='\0'; num_cat(b,sizeof(b),coletas);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),meta);
    sys_draw_string(PX+12,y+9,b,0x8090A0,1);
    y+=24;

    sys_draw_string(PX+12,y,"PODERES",0x8090A0,1); y+=13;
    int algum=0;
    for(int i=0;i<N_PODER;i++){
        if(poder[i]<=0) continue;
        algum=1;
        graphics_fill_rect(PX+12,y,10,9,cor_poder[i]);
        sys_draw_string(PX+14,y+1,letra_poder[i],0x000000,1);
        sys_draw_string(PX+28,y+1,nome_poder[i],cor_poder[i],1);
        int w=(PW-40)*poder[i]/(poder_dur>0?poder_dur:1);
        graphics_fill_rect(PX+28,y+10,w,2,cor_poder[i]);
        y+=15;
    }
    if(!algum){ sys_draw_string(PX+12,y,"(nenhum)",0x506070,1); y+=13; }
    y+=6;

    sys_draw_string(PX+12,y,"COMIDAS",0x8090A0,1); y+=13;
    for(int i=0;i<N_COMIDA;i++){
        graphics_fill_rect(PX+12,y+1,8,8,cor_comida[i]);
        b[0]='\0'; num_cat(b,sizeof(b),pts_comida[i]);
        s_cat(b,sizeof(b)," pts");
        char linha[48];
        s_copy(linha,sizeof(linha),nome_comida[i]);
        s_cat(linha,sizeof(linha),"  ");
        s_cat(linha,sizeof(linha),b);
        sys_draw_string(PX+26,y+1,linha,0x90A0B0,1);
        y+=11;
    }
    y+=6;

    sys_draw_string(PX+12,y,"WASD / setas",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"Mouse guia",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC pause  M som",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"R reiniciar",0x607080,1); y+=13;
    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
}

/* ============================================================================
   [11] RENDER DO CENARIO
   
   Fundo, grade, obstaculos, comida, poder, cobra, particulas, molduras.
   NAO desenha caixas de estado nem painel — isso e do Render_Game().
============================================================================ */

static void Render_Cenario(void){
    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    for(int i=0;i<8;i++){
        uint32_t c=0x040810+(uint32_t)(i*2)*0x010102;
        graphics_fill_rect(GX,GY+i*(GH/8),GW,GH/8,c);
    }

    if(Cfg.grade){
        for(int x=0;x<=COLS;x++)
            graphics_fill_rect(GX+x*TILE,GY,1,GH,0x0A1020);
        for(int y=0;y<=ROWS;y++)
            graphics_fill_rect(GX,GY+y*TILE,GW,1,0x0A1020);
    }

    for(int r=0;r<ROWS;r++)
        for(int c=0;c<COLS;c++){
            if(!g_obs[r][c]) continue;
            int bx=GX+c*TILE+sx;
            int by=GY+r*TILE+sy;
            graphics_fill_rect(bx+1,by+1,TILE-2,TILE-2,0x405878);
            graphics_fill_rect(bx+1,by+1,TILE-2,2,0x607898);
            graphics_fill_rect(bx+1,by+TILE-3,TILE-2,2,0x283848);
        }

    /* comida */
    {
        int fx=GX+g_comida.x*TILE+sx;
        int fy=GY+g_comida.y*TILE+sy;
        uint32_t cc=cor_comida[g_tipo_comida];

        bool visivel=true;
        if(g_comida_timer>0&&g_comida_timer<90)
            visivel=((tick/6)%2==0);

        if(visivel){
            float pulso=1.0f+0.15f*msin((float)tick*0.15f);
            int half=(int)(TILE*0.5f*pulso);
            int cx=fx+TILE/2, cy=fy+TILE/2;
            graphics_fill_rect(cx-half,cy-half,half*2,half*2,cc);
            graphics_fill_rect(cx-half+2,cy-half+2,half*2-4,3,Shade(cc,60));
            graphics_fill_rect(cx-2,cy-2,4,4,Shade(cc,80));
        }
    }

    /* poder no chao */
    if(g_poder_no_chao){
        bool vis=(g_poder_spawn_timer>90)||((tick/5)%2==0);
        if(vis){
            int px=GX+g_poder_cel.x*TILE+sx;
            int py=GY+g_poder_cel.y*TILE+sy;
            uint32_t pc=cor_poder[g_poder_tipo];
            graphics_fill_rect(px+2,py+2,TILE-4,TILE-4,pc);
            Borda(px+1,py+1,TILE-2,TILE-2,Shade(pc,60));
            sys_draw_string(px+6,py+5,letra_poder[g_poder_tipo],0x000000,1);
        }
    }

    /* cobra */
    for(int i=g_len-1;i>=0;i--){
        float ix=(float)g_prev[i].x+((float)g_corpo[i].x-(float)g_prev[i].x)*g_interp;
        float iy=(float)g_prev[i].y+((float)g_corpo[i].y-(float)g_prev[i].y)*g_interp;

        if(g_corpo[i].x-g_prev[i].x>COLS/2||g_prev[i].x-g_corpo[i].x>COLS/2)
            ix=(float)g_corpo[i].x;
        if(g_corpo[i].y-g_prev[i].y>ROWS/2||g_prev[i].y-g_corpo[i].y>ROWS/2)
            iy=(float)g_corpo[i].y;

        int bx=GX+(int)(ix*TILE)+sx;
        int by=GY+(int)(iy*TILE)+sy;

        if(i==0){
            uint32_t hc=game_over?0x606060:
                        (poder[P_ESCUDO]>0)?0x40A0E0:Cfg_CorCabeca();
            graphics_fill_rect(bx+1,by+1,TILE-2,TILE-2,hc);
            graphics_fill_rect(bx+2,by+2,TILE-4,3,Shade(hc,50));

            int ex1,ey1,ex2,ey2;
            if(g_dir_x==1)       { ex1=bx+12; ey1=by+4;  ex2=bx+12; ey2=by+12; }
            else if(g_dir_x==-1) { ex1=bx+4;  ey1=by+4;  ex2=bx+4;  ey2=by+12; }
            else if(g_dir_y==-1) { ex1=bx+4;  ey1=by+4;  ex2=bx+12; ey2=by+4; }
            else                 { ex1=bx+4;  ey1=by+12; ex2=bx+12; ey2=by+12; }
            graphics_fill_rect(ex1,ey1,4,4,0xFFFFFF);
            graphics_fill_rect(ex2,ey2,4,4,0xFFFFFF);
            graphics_fill_rect(ex1+1,ey1+1,2,2,0x000000);
            graphics_fill_rect(ex2+1,ey2+1,2,2,0x000000);

            if(!game_over&&(tick/8)%3!=0){
                uint32_t lc=0xFF4060;
                if(g_dir_x==1)      graphics_fill_rect(bx+TILE-1,by+8,4,2,lc);
                else if(g_dir_x==-1) graphics_fill_rect(bx-3,by+8,4,2,lc);
                else if(g_dir_y==-1) graphics_fill_rect(bx+8,by-3,2,4,lc);
                else                graphics_fill_rect(bx+8,by+TILE-1,2,4,lc);
            }
        } else {
            float frac=(float)i/(float)g_len;
            int pad=1+(int)(frac*3.0f);
            int sz=TILE-pad*2;
            if(sz<4) sz=4;

            uint32_t bc=game_over?Shade(0x606060,-(int)(frac*40.0f))
                                 :Shade(Cfg_CorCorpo(),-(int)(frac*60.0f));
            if(poder[P_ESCUDO]>0) bc=Shade(bc,-20);

            graphics_fill_rect(bx+pad,by+pad,sz,sz,bc);
            if(sz>6)
                graphics_fill_rect(bx+pad+1,by+pad+1,sz-2,2,Shade(bc,40));
            if(i%3==0&&sz>8)
                graphics_fill_rect(bx+pad+sz/2-1,by+pad+sz/2-1,3,3,Shade(bc,-30));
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
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);
}

/* ============================================================================
   [12] RENDER DO JOGO
============================================================================ */

static void Render_Game(void){
    Render_Cenario();

    if(msg_timer>0&&!sn_no_menu){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    int cx=GX+GW/2, cy=GY+GH/2;

    if(sn_no_menu){
        /* nada — o menu trata do seu proprio desenho */
    }
    else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x102040);
        Borda(cx-110,cy-30,220,60,0x4080D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    }
    else if(game_over){
        graphics_fill_rect(cx-160,cy-55,320,110,0x301010);
        Borda(cx-160,cy-55,320,110,0xA03030);
        sys_draw_string(cx-40,cy-40,"GAME OVER",0xFFFFFF,1);
        char b[64];
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-14,b,0xFFD700,1);
        s_copy(b,sizeof(b),"TAMANHO: "); num_cat(b,sizeof(b),g_len);
        sys_draw_string(cx-64,cy+2,b,0xC0C0C0,1);
        s_copy(b,sizeof(b),"COMBO MAX: "); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(cx-68,cy+18,b,0xC0C0C0,1);
        sys_draw_string(cx-108,cy+38,"ESPACO ou R para recomecar",0xFFFF00,1);
    }
    else if(fase_limpa){
        char b[80];

        if(fase>=N_FASES&&Cfg.final_rico){
            /* FINAL ESTILO TOP GEAR */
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
            sys_draw_string(cx-88,by+48,"MUNDIAL DE SNAKE",0xFFD020,1);
            sys_draw_string(cx-108,by+64,"As 8 fases conquistadas!",0x80E0A0,1);

            int ly=by+88;
            b[0]='\0'; s_copy(b,sizeof(b),"PONTOS FINAIS: ");
            num_cat(b,sizeof(b),score);
            sys_draw_string(cx-88,ly,b,0xFFFFFF,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"RECORDE: ");
            num_cat(b,sizeof(b),hiscore);
            sys_draw_string(cx-72,ly,b,0xFFD700,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"TAMANHO FINAL: ");
            num_cat(b,sizeof(b),g_len);
            sys_draw_string(cx-80,ly,b,0x60FF90,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"COMBO MAXIMO: x");
            num_cat(b,sizeof(b),combo_max);
            sys_draw_string(cx-80,ly,b,0xFF8000,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"VIDAS RESTANTES: ");
            num_cat(b,sizeof(b),vidas);
            sys_draw_string(cx-88,ly,b,0xFF6090,1); ly+=22;

            if((tick/16)%2==0)
                sys_draw_string(cx-100,ly,"ESPACO para jogar de novo",0xFFFF00,1);
        }
        else if(fase>=N_FASES){
            graphics_fill_rect(cx-170,cy-55,340,110,0x103010);
            Borda(cx-170,cy-55,340,110,0x30A030);
            sys_draw_string(cx-56,cy-40,"JOGO COMPLETO!",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"TOTAL: "); num_cat(b,sizeof(b),score);
            sys_draw_string(cx-56,cy-12,b,0xFFD700,1);
            sys_draw_string(cx-100,cy+24,"ESPACO para jogar de novo",0xFFFF00,1);
        }
        else {
            graphics_fill_rect(cx-170,cy-55,340,110,0x103010);
            Borda(cx-170,cy-55,340,110,0x30A030);
            sys_draw_string(cx-56,cy-40,"FASE CONCLUIDA",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"BONUS: ");
            num_cat(b,sizeof(b),500+vidas*150);
            sys_draw_string(cx-56,cy-12,b,0xFFD700,1);
            sys_draw_string(cx-108,cy+24,"ESPACO para a proxima fase",0xFFFF00,1);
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
   [13] IPC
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
   [14] MENUS
============================================================================ */
#include "SN_MENU.H"

/* ============================================================================
   [15] COMANDOS DISCRETOS
============================================================================ */

static void Ir_Para_Menu(void){
    Audio_Stop();
    Cfg_Salvar();
    tela_actual=TELA_MENU;
    menu_sel=1;
    sn_no_menu=1;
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
   [16] MAIN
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

    /* Cena de fundo do menu: tabuleiro montado, cobra parada. */
    Novo_Jogo();
    esperando=true;
    tick=0;
    msg_timer=0;

    tela_actual=TELA_MENU;
    menu_sel=0;
    sn_no_menu=1;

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

        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        /* ---------------- MENUS ---------------- */
        if(tela_actual!=TELA_JOGO){
            sn_no_menu=1;

            if(focado){
                Menu_Input(kb,kb_ant);
                kb_ant=kb;
            }

            if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
                Tratar_Fechamento_Software();
                break;
            }
            sn_no_menu=(tela_actual!=TELA_JOGO)?1:0;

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

        sn_no_menu=0;

        /* ---------------- JOGO ---------------- */
        if(focado){
            if(!game_over&&!fase_limpa&&!esperando&&!pausado){
                if((kb&KB_UP)   &&!(kb_ant&KB_UP))    Enfileirar_Dir(0,-1);
                if((kb&KB_DOWN) &&!(kb_ant&KB_DOWN))  Enfileirar_Dir(0, 1);
                if((kb&KB_LEFT) &&!(kb_ant&KB_LEFT))  Enfileirar_Dir(-1,0);
                if((kb&KB_RIGHT)&&!(kb_ant&KB_RIGHT)) Enfileirar_Dir( 1,0);
            }

            if((kb&KB_ESC)&&!(kb_ant&KB_ESC)){
                if(!game_over&&!fase_limpa&&!esperando){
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
                        int ccx=GX+g_corpo[0].x*TILE+TILE/2;
                        int ccy=GY+g_corpo[0].y*TILE+TILE/2;
                        int ddx=rx-ccx, ddy=ry-ccy;
                        int adx=ddx<0?-ddx:ddx;
                        int ady=ddy<0?-ddy:ddy;
                        if(adx>ady) Enfileirar_Dir(ddx>0?1:-1,0);
                        else        Enfileirar_Dir(0,ddy>0?1:-1);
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
