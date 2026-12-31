/* ============================================================================
   TOP GEAR LBF v5.3 — NOVA BASE DOS JOGOS LBF-OS
   Corrida pseudo-3D profissional + INTEL HDA
   
   ARQUITECTURA EM TRES CAMADAS
   ---------------------------------------------------------------------------
   TG_CONFIG.H   limites e valores base       (compilacao)
   TG_RUNTIME.H  configuracao viva + paleta   (execucao, sem desenho)
   TG_MENU.H     menu no painel direito       (execucao, com desenho)
   topgear.c     motor do jogo
   
   ORDEM DE INCLUDE — RESPEITAR
   ---------------------------------------------------------------------------
   1. headers do sistema
   2. TG_CONFIG.H + TG_RUNTIME.H      <- aqui no topo, UMA vez cada
   3. ... codigo do jogo ...
   4. TG_MENU.H na seccao [16]        <- depois do Render_Game
   
   ---------------------------------------------------------------------------
   RENDER EM DUAS METADES
   ---------------------------------------------------------------------------
   Render_Cenario()  ceu, montanhas, chao, pista, objetos laterais, rivais
   Render_Game()     chama Render_Cenario() e acrescenta jogador,
                     particulas, HUD, velocimetro, caixas e painel
   
   O menu usa so Render_Cenario(): ve a pista e o carro, nunca os
   relatorios. Assim nao ha texto fantasma por baixo do menu.
   
   ---------------------------------------------------------------------------
   AUDIO — orcamento por tempo real (base v3.7, comprovada)
   ---------------------------------------------------------------------------
   Blocos de 40 ms produzidos a cada 45 ms reais = 89% do consumo.
   Envio nao-bloqueante. Motor com fase continua e dois osciladores
   desafinados. Chiado de pneus em banda alta. Musica ADSR por tema.
   
   ---------------------------------------------------------------------------
   JOGABILIDADE — grelha original da v3.4
   ---------------------------------------------------------------------------
   Escada compacta, todos a frente: do mais lento (seg 38) ao SENNA
   (seg 6). Um passo de fisica por iteracao, sys_sleep(16).
   
   ---------------------------------------------------------------------------
   CONTROLES
     W / seta cima      acelerar        S / seta baixo    frear
     A/D ou setas       virar           ESPACO            nitro
     Q/E                marcha manual   T                 auto/manual
     ESC                pause           M                 mute
     R                  reiniciar
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

/* --- camada de configuracao: limites primeiro, estado vivo depois --- */
#include "TG_CONFIG.H"
#include "TG_RUNTIME.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

/* ============================================================================
   [1] GEOMETRIA DA JANELA E DA ARENA
============================================================================ */

#define WIN_W       900
#define WIN_H       680

#define GX          20
#define GY          60
#define GW          640
#define GH          560

#define PX          (GX + GW + 20)
#define PY          GY
#define PW          (WIN_W - PX - 20)

#define HORIZON     (GY + 190)
#define ROAD_BOTTOM (GY + GH - 10)
#define SEG_LEN     200
#define DRAW_SEGS   110
#define ROAD_W      2000
#define CAM_HEIGHT  1100
#define CAM_DEPTH_F 0.84f

#define N_SEG       1600
#define N_PISTAS    8

#define MAPA_X      (PX + 14)
#define MAPA_Y      (PY + 300)
#define MAPA_W      (PW - 28)
#define MAPA_H      110

#define HS_FILE     "TOPGEAR.DAT"
#define M_PI_F      3.14159265358979f

#define PLAYER_W        116
#define PLAYER_H        74
#define RIVAL_FRAC_ROAD 25
#define RIVAL_MAX_W     102
#define RIVAL_MIN_W     5

#define MAX_NUVENS    14
#define MAX_ESTRELAS  70
#define MAX_FLOCOS    90
#define MAX_PINGOS    110
#define MAX_AVES      6

/* --- aliases vindos da configuracao de compilacao --- */
#define APP_TITLE       CFG_NOME_JOGO " " CFG_VERSAO
#define MAX_RIVAIS      CFG_RIVAIS_MAX
#define MAX_PARTS       CFG_PARTICULAS
#define MAX_FOGO        CFG_FOGO_MAX
#define MAX_CONFETE     CFG_CONFETE_MAX
#define COUNT_FRAMES    CFG_CONTAGEM_FRAMES
#define ACOST_PCT       CFG_ACOSTAMENTO
#define FAIXA_ON        CFG_FAIXA_ON
#define FAIXA_OFF       CFG_FAIXA_OFF
#define CLASSIF_LINHAS  CFG_CLASSIF_LINHAS
#define KMH_ALERTA      480

/* KMH_POR_UNID e PASSO_Z_BASE vem do TG_CONFIG.H — nao redefinir aqui */
#define U(kmh)          ((float)(kmh)/KMH_POR_UNID)

#define VEL_MAX_JOGADOR U(CFG_KMH_JOGADOR)
#define FATOR_NITRO     ((float)CFG_KMH_NITRO/(float)CFG_KMH_JOGADOR)

#define STEER_PROP      (CFG_VOLANTE_PROP /100.0f)
#define STEER_MIN       (CFG_VOLANTE_MIN  /100.0f)
#define STEER_MAX       (CFG_VOLANTE_MAX  /100.0f)
#define STEER_RELEASE   (CFG_VOLANTE_SOLTA/100.0f)
#define PASSO_VOLANTE   (CFG_PASSO_VOLANTE/1000.0f)

enum {
    CEU_NUVENS=0, CEU_SOL, CEU_NOITE, CEU_NEVE,
    CEU_ALPINO, CEU_POEIRA, CEU_TROPICAL, CEU_CHUVA
};

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
   
   Os quatro primeiros sao exigidos pelo TG_MENU.H, que entra tarde
   mas chama estas funcoes.
============================================================================ */

static void Novo_Jogo(void);
static void Iniciar_Contagem(void);
static void Tratar_Fechamento_Software(void);
static void Render_Cenario(void);
static void Render_Game(void);

static uint32_t Shade(uint32_t c,int d);
static uint32_t Mistura(uint32_t a,uint32_t b,int pct);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Nova_Corrida(int p);
static void Salvar_Hiscore(void);
static void Gerar_Musica(int tema);
static void Audio_Stop(void);
static void Init_Atmosfera(int p);
static void hda_abrir(void);
static void hda_fechar(void);
static void Render_Painel(void);
static void Draw_Velocimetro_Analogico(int cx,int cy,int raio);
static void Draw_Velocimetro_Digital(void);

/* ============================================================================
   [3] TIPOS E ESTADO
============================================================================ */

/* Estado de ecra lido pelo Render_Game.
   Vive aqui porque o TG_MENU.H so entra na seccao [16].
   1 = menu/config activo, 0 = jogo normal. */
static int tg_no_menu = 1;

enum {
    PROP_NENHUM=0,
    PROP_ARVORE, PROP_COQUEIRO, PROP_CACTO, PROP_ARBUSTO,
    PROP_PINHEIRO, PROP_PLACA_ESQ, PROP_PLACA_DIR, PROP_POSTE
};

typedef struct {
    float curva, altura;
    int   faixa;
    bool  pit;
    uint8_t prop_tipo;
    int8_t  prop_lado;
    uint8_t prop_dist;
} Segmento;

typedef struct {
    float z,x,vel,vel_teto;
    int   volta;
    bool  ativo;
    uint32_t cor;
    float alvo_x;
    int   think;
    bool  estava_atras;
    int   ultra_cool;
    bool  principal;
    int   nivel;
    char  nome[12];
} Rival;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
typedef struct { float x,y,w,vel; int tipo; } Nuvem;
typedef struct { float x,y; int fase,brilho; } Estrela;
typedef struct { float x,y,vy,vx; int tam,camada; } Floco;
typedef struct { float x,y,vy,vx; int comp; } Pingo;
typedef struct { float x,y,vx,fase; int tam; } Ave;
typedef struct { float x,y,dx,dy; int vida,maxvida; uint32_t cor; } Fogo;
typedef struct { float x,y,vy,vx; int fase,tam; uint32_t cor; } Confete;

static Segmento g_seg[N_SEG];
static Rival    g_riv[MAX_RIVAIS];
static Particula g_parts[MAX_PARTS];

static Nuvem   g_nuv[MAX_NUVENS];
static Estrela g_est[MAX_ESTRELAS];
static Floco   g_flo[MAX_FLOCOS];
static Pingo   g_pin[MAX_PINGOS];
static Ave     g_ave[MAX_AVES];
static int g_n_nuv=0,g_n_est=0,g_n_flo=0,g_n_pin=0,g_n_ave=0;
static int g_ceu_tipo=CEU_NUVENS;
static int g_relampago=0, g_relampago_cool=0;

static Fogo    g_fogo[MAX_FOGO];
static Confete g_conf[MAX_CONFETE];
static bool celebrando=false, celeb_mundial=false;
static int  celeb_timer=0, prox_fogo=0;

static float g_mapa_px[N_SEG/8];
static float g_mapa_py[N_SEG/8];
static int   g_mapa_n=0;

static float p_z,p_x,p_vel,p_vel_max;
static int   p_marcha;
static bool  p_manual;
static float p_nitro;
static bool  p_nitro_on;
static int   p_volta,p_posicao;
static int   p_tempo,p_volta_tempo,p_melhor_volta;
static int   p_ultras;

static int pista,score,hiscore,corridas_ok;
static int tick,msg_timer,shake,flash;
static char msg[64];

static bool pausado=false,mudo=false;
static bool game_over=false,corrida_fim=false,esperando=true;

static int countdown=0,count_num=0,count_vai_timer=0;
static int derrape_cool=0,derrape_nivel=0;

static bool k_acel=false,k_freio=false,k_nitro=false;
static bool tg_k_esq=false,tg_k_dir=false;
static float steer=0.0f;
static bool cruise=false;

static int mouse_steer=0,mouse_steer_frames=0;
static float gauge_agulha=0.0f;

static uint32_t rng_state=0x70F6EA21u;

typedef struct {
    uint32_t ceu_topo,ceu_base;
    uint32_t grama_a,grama_b;
    uint32_t estrada_a,estrada_b;
    uint32_t faixa,acost_a,acost_b;
    uint32_t montanha;
    const char* nome;
} Tema;

static const Tema g_tema[N_PISTAS] = {
    { 0x2868D0,0x70B8F8,0x208030,0x187028,0x505058,0x484850,
      0xE8E8F0,0xC03030,0xE8E8E8,0x3860B8,"CAMPO ABERTO" },
    { 0x5838A0,0xE8A060,0x604020,0x503818,0x484048,0x403840,
      0xF0E0C0,0xD06020,0xF0E0C0,0x684060,"DESERTO" },
    { 0x060810,0x182848,0x14301C,0x0C2414,0x303038,0x282830,
      0xD0D0E0,0x3060C0,0xD0D0E0,0x101830,"NOTURNA" },
    { 0x506888,0xA8C0D8,0xE0E8F0,0xD0D8E8,0x606878,0x585F70,
      0xFFFFFF,0xD04040,0xF0F0F8,0x8098B8,"NEVE" },
    { 0x1C4878,0x68A8D8,0x308040,0x287038,0x505050,0x484848,
      0xF0F0F0,0xE0A020,0xF0F0F0,0x305878,"MONTANHA" },
    { 0x704028,0xD08850,0x806030,0x705028,0x585048,0x504840,
      0xF0E0B0,0xC05020,0xF0E0B0,0x884838,"CANYON" },
    { 0x1858A8,0x50C8E8,0x209048,0x188040,0x484850,0x404048,
      0xE0F0FF,0x20A0C0,0xE0F0FF,0x206088,"LITORAL" },
    { 0x181028,0x40305C,0x282840,0x202038,0x383840,0x303038,
      0xFFE0FF,0xC030A0,0xFFE0FF,0x2C2044,"FINAL" }
};

/* ============================================================================
   [4] HELPERS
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
    char b[16];
    itoa((uint64_t)(uint32_t)v,b,10);
    s_cat(o,n,b);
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
static float fminf_(float a,float b){ return a<b?a:b; }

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
    int ar=(a>>16)&0xFF,ag=(a>>8)&0xFF,ab=a&0xFF;
    int br=(b>>16)&0xFF,bg=(b>>8)&0xFF,bb=b&0xFF;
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

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*3.5f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.5f;
            g_parts[i].vida=10+rand_int(14);
            g_parts[i].cor=cor;
            break;
        }
}
static void Spawn_Fumo(float cx,float cy,int n){
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx+(frand()-0.5f)*10.0f;
            g_parts[i].y=cy;
            g_parts[i].dx=(frand()-0.5f)*1.4f;
            g_parts[i].dy=-0.4f-frand()*0.8f;
            g_parts[i].vida=14+rand_int(12);
            g_parts[i].cor=(k%2)?0xC8C8D0:0x98989C;
            break;
        }
}

static void Trapezio(int y0,int y1,int x0,int w0,int x1,int w1,uint32_t cor){
    if(y1<y0){ int t=y0;y0=y1;y1=t; t=x0;x0=x1;x1=t; t=w0;w0=w1;w1=t; }
    if(y1<GY||y0>GY+GH) return;
    int span=y1-y0; if(span<1) span=1;
    for(int y=y0;y<=y1;y++){
        if(y<GY||y>=GY+GH) continue;
        int t=(y-y0)*100/span;
        int xc=x0+(x1-x0)*t/100;
        int wc=w0+(w1-w0)*t/100;
        if(wc<1) wc=1;
        int xa=xc-wc/2, xb=xc+wc/2;
        if(xb<GX||xa>GX+GW) continue;
        if(xa<GX) xa=GX;
        if(xb>GX+GW) xb=GX+GW;
        if(xb>xa) graphics_fill_rect(xa,y,xb-xa,1,cor);
    }
}
static void ArenaRect(int x,int y,int w,int h,uint32_t cor){
    if(w<1)w=1; if(h<1)h=1;
    if(x<GX){ w-=(GX-x); x=GX; }
    if(y<GY){ h-=(GY-y); y=GY; }
    if(x+w>GX+GW) w=(GX+GW)-x;
    if(y+h>GY+GH) h=(GY+GH)-y;
    if(w>0&&h>0) graphics_fill_rect(x,y,w,h,cor);
}
static void LinhaGrossa(int x0,int y0,int x1,int y1,int esp,uint32_t cor){
    int dx=x1-x0,dy=y1-y0;
    int adx=(int)fabsf_((float)dx),ady=(int)fabsf_((float)dy);
    int passos=adx>ady?adx:ady;
    if(passos<1) passos=1;
    if(passos>200) passos=200;
    for(int s=0;s<=passos;s++){
        int px=x0+dx*s/passos, py=y0+dy*s/passos;
        graphics_fill_rect(px-esp/2,py-esp/2,esp,esp,cor);
    }
}

/* ============================================================================
   [5] SPRITE DO CARRO — GRELHA FIXA 48x32
============================================================================ */
#define SPR_W 48
#define SPR_H 32

static void Draw_Carro(int cx,int cy,int larg,int alt,uint32_t cor,
                       bool jogador,bool turbo)
{
    if(larg<6) larg=6;
    if(alt<5)  alt=5;

    {
        int margem=larg/2+larg/4;
        if(cx+margem<GX) return;
        if(cx-margem>GX+GW) return;
        if(cy-alt>GY+GH) return;
        if(cy<GY) return;
    }

    int ox=cx-larg/2, oy=cy-alt;

    #define GX_(g) (ox+((g)*larg)/SPR_W)
    #define GY_(g) (oy+((g)*alt)/SPR_H)

    #define SPR(gx,gy,gw,gh,c) do{ \
        int _x=GX_(gx),_y=GY_(gy); \
        int _w=GX_((gx)+(gw))-_x,_h=GY_((gy)+(gh))-_y; \
        if(_w<1)_w=1; if(_h<1)_h=1; \
        if(_x<GX){_w-=(GX-_x);_x=GX;} \
        if(_y<GY){_h-=(GY-_y);_y=GY;} \
        if(_x+_w>GX+GW)_w=(GX+GW)-_x; \
        if(_y+_h>GY+GH)_h=(GY+GH)-_y; \
        if(_w>0&&_h>0) graphics_fill_rect(_x,_y,_w,_h,(c)); \
    }while(0)

    #define PXR(x,y,w,h,c) do{ \
        int _x=(x),_y=(y),_w=(w),_h=(h); \
        if(_w<1)_w=1; if(_h<1)_h=1; \
        if(_x<GX){_w-=(GX-_x);_x=GX;} \
        if(_y<GY){_h-=(GY-_y);_y=GY;} \
        if(_x+_w>GX+GW)_w=(GX+GW)-_x; \
        if(_y+_h>GY+GH)_h=(GY+GH)-_y; \
        if(_w>0&&_h>0) graphics_fill_rect(_x,_y,_w,_h,(c)); \
    }while(0)

    uint32_t corpo=cor;
    uint32_t brilho=Shade(cor,65);
    uint32_t claro=Shade(cor,32);
    uint32_t medio=Shade(cor,-18);
    uint32_t escuro=Shade(cor,-52);
    uint32_t contorn=Shade(cor,-88);

    uint32_t pneu=0x101016, pneu_hi=0x262832;
    uint32_t vidro=0x1A2838, vidro_m=0x2E4864, vidro_r=0x6C98C0;

    bool farois=(pista==2||pista==7);

    SPR(3,29,42,1,0x12121A);
    SPR(1,30,46,1,0x0A0A10);
    SPR(4,31,40,1,0x12121A);

    SPR(2,18,5,1,pneu);
    SPR(1,19,7,10,pneu);
    SPR(2,29,5,1,pneu);
    if(larg>=26){ SPR(2,20,2,8,pneu_hi); SPR(4,22,2,4,0x3C404E); }

    SPR(41,18,5,1,pneu);
    SPR(40,19,7,10,pneu);
    SPR(41,29,5,1,pneu);
    if(larg>=26){ SPR(44,20,2,8,pneu_hi); SPR(42,22,2,4,0x3C404E); }

    SPR(6,24,36,3,escuro);
    SPR(7,27,34,1,contorn);
    SPR(6,24,36,1,contorn);

    if(larg>=28){ SPR(15,25,18,3,0x14141C); SPR(16,25,16,1,0x282834); }
    if(larg>=34){
        SPR(12,26,3,2,0x484C58); SPR(33,26,3,2,0x484C58);
        SPR(13,26,1,1,0xC8D0DC); SPR(34,26,1,1,0xC8D0DC);
    }

    SPR(7,15,34,1,claro);
    SPR(6,16,36,1,brilho);
    SPR(5,17,38,1,corpo);
    SPR(4,18,40,5,corpo);
    SPR(5,23,38,1,medio);

    SPR(5,17,2,6,claro);
    SPR(41,17,2,6,medio);
    SPR(4,18,1,5,contorn);
    SPR(43,18,1,5,contorn);

    SPR(6,18,36,4,contorn);
    SPR(7,18,34,4,0x1E1820);

    SPR(7,19,8,2,farois?0xFF2010:0xD81810);
    SPR(33,19,8,2,farois?0xFF2010:0xD81810);
    if(larg>=24){
        SPR(8,19,5,1,farois?0xFF8060:0xFF5838);
        SPR(35,19,5,1,farois?0xFF8060:0xFF5838);
        SPR(7,20,2,1,0xFFA020);
        SPR(39,20,2,1,0xFFA020);
    }
    if(larg>=36){
        SPR(16,19,4,2,0xB8140C); SPR(28,19,4,2,0xB8140C);
        SPR(17,19,2,1,0xF04028); SPR(29,19,2,1,0xF04028);
    }
    if(larg>=28){ SPR(21,19,6,3,0xE4E6EC); SPR(22,20,4,1,0x505868); }

    SPR(9,12,30,1,claro);
    SPR(8,13,32,2,corpo);
    SPR(8,13,2,2,brilho);
    SPR(38,13,2,2,medio);
    if(larg>=32){ SPR(14,13,20,1,medio); SPR(16,14,16,1,escuro); }

    SPR(12,6,24,1,contorn);
    SPR(11,7,26,1,corpo);
    SPR(10,8,28,2,corpo);
    SPR(9,10,30,2,corpo);

    SPR(13,7,22,1,vidro);
    SPR(12,8,24,2,vidro_m);
    SPR(11,10,26,2,vidro);
    if(larg>=28){
        SPR(15,8,5,1,vidro_r);
        SPR(14,9,4,1,vidro_r);
        SPR(13,10,3,1,vidro_m);
    }

    SPR(14,4,20,1,brilho);
    SPR(13,5,22,1,claro);

    if(larg>=30){
        SPR(5,11,4,2,corpo);  SPR(6,11,2,1,brilho);
        SPR(39,11,4,2,corpo); SPR(40,11,2,1,claro);
    }
    if(jogador && larg>=34){
        SPR(8,15,32,1,claro);
        SPR(9,16,30,1,escuro);
    }

    if(turbo){
        int fh=4+rand_int(4);
        uint32_t fc=(tick/2)%2?0x2098FF:0x60D8FF;
        int fx1=GX_(12), fx2=GX_(33);
        int fw=GX_(15)-fx1; if(fw<2) fw=2;
        int fy=GY_(28);
        int fhh=GY_(28+fh)-fy; if(fhh<3) fhh=3;
        PXR(fx1,fy,fw,fhh,fc);
        PXR(fx2,fy,fw,fhh,fc);
        if(fw>=3){
            PXR(fx1+1,fy,fw-2,fhh*2/3,0xB8F0FF);
            PXR(fx2+1,fy,fw-2,fhh*2/3,0xB8F0FF);
            PXR(fx1+1,fy,fw-2,fhh/3,0xFFFFFF);
            PXR(fx2+1,fy,fw-2,fhh/3,0xFFFFFF);
        }
    }

    #undef SPR
    #undef PXR
    #undef GX_
    #undef GY_
}

/* ============================================================================
   [6] AUDIO — v6.0
   
   [6a] nucleo: relogio, HDA, tabela de seno, SFX, mixer de eventos
   [6b] musica: 8 composicoes proprias, uma por pista
   [6c] motor com RPM por marcha + derrape ressonante + mistura
============================================================================ */

#define MIX_FRAMES      CFG_MIX_FRAMES
#define MIX_PERIODO_MS  CFG_MIX_PERIODO_MS
#define MIX_MAX_BLOCOS  CFG_MIX_MAX_BLOCOS
#define SFX_MAX         CFG_SFX_MAX
#define EV_SLOTS        CFG_EV_SLOTS
#define MUS_FRAMES      CFG_MUS_FRAMES
#define HDA_CHUNK       CFG_HDA_CHUNK

#define AUD_SR          48000.0f
#define AUD_2PI         (2.0f*M_PI_F)

static uint64_t aud_t0=0, aud_ms_feitos=0;
static int aud_iniciado=0;

enum {
    S_NITRO=0,S_COLISAO,S_SAIDA,S_ULTRA,
    S_VOLTA,S_FIM,S_GAMEOVER,S_MARCHA,S_PIT,S_INICIO,
    S_BIP,S_FOGO,S_CAMPEAO,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));
static int16_t g_musica[MUS_FRAMES*2] __attribute__((aligned(4096)));

static uint32_t mus_pos=0;
static bool mus_pronta=false;
static int  mus_tema=-1;

typedef struct { int id; uint32_t pos; int prio; float vol; } EvSlot;
static EvSlot ev[EV_SLOTS];
static int ev_cool=0;

static int  hda_sid=-1;
static bool hda_activo=false;

/* --- RNG privado: o audio nao mexe no rng_state do jogo --- */
static uint32_t aud_rng=0x1BADC0DEu;
static float arand(void){
    aud_rng=aud_rng*1103515245u+12345u;
    return (float)((aud_rng>>16)&0x7FFF)/32767.0f;
}
static float arbip(void){ return arand()-0.5f; }

/* --- oscilladores baratos --- */
#define SEN_TAB 1024
static float g_sen[SEN_TAB+1];
static bool  g_sen_ok=false;

static void Init_Seno(void){
    if(g_sen_ok) return;
    for(int i=0;i<=SEN_TAB;i++)
        g_sen[i]=msin(AUD_2PI*(float)i/(float)SEN_TAB);
    g_sen_ok=true;
}
static float Wrap1(float f){
    f-=(float)(int)f;
    if(f<0.0f) f+=1.0f;
    return f;
}
static float SenF(float f){
    f=Wrap1(f);
    float x=f*(float)SEN_TAB;
    int i=(int)x;
    float fr=x-(float)i;
    return g_sen[i]+(g_sen[i+1]-g_sen[i])*fr;
}
static float Saw(float f){ return 2.0f*Wrap1(f)-1.0f; }
static float Pul(float f,float duty){ return (Wrap1(f)<duty)?1.0f:-1.0f; }

/* --- temperamento igual: indice = semitom + SEM_OFF --- */
#define SEM_OFF 36
#define SEM_N   73
static float g_sem[SEM_N];
static bool  g_sem_ok=false;
static void Init_Sem(void){
    if(g_sem_ok) return;
    g_sem[SEM_OFF]=1.0f;
    for(int i=SEM_OFF+1;i<SEM_N;i++) g_sem[i]=g_sem[i-1]*1.059463094f;
    for(int i=SEM_OFF-1;i>=0;i--)   g_sem[i]=g_sem[i+1]*0.943874313f;
    g_sem_ok=true;
}
static float Nota(float tom,int n){
    int i=n+SEM_OFF;
    if(i<0) i=0;
    if(i>=SEM_N) i=SEM_N-1;
    return tom*g_sem[i];
}

/* ---------------------------------------------------------------------------
   HDA — envio nao-bloqueante
--------------------------------------------------------------------------- */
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

/* ---------------------------------------------------------------------------
   SFX
--------------------------------------------------------------------------- */
static void Gerar_SFX(void){
    Init_Seno(); Init_Sem();

    for(int s=0;s<N_SFX;s++){
        int n;
        switch(s){
            case S_NITRO:    n=11000; break;
            case S_FIM:      n=14000; break;
            case S_GAMEOVER: n=12000; break;
            case S_INICIO:   n=8000;  break;
            case S_BIP:      n=5000;  break;
            case S_FOGO:     n=7000;  break;
            case S_CAMPEAO:  n=15000; break;
            case S_MARCHA:   n=2600;  break;
            case S_COLISAO:  n=6000;  break;
            case S_SAIDA:    n=4200;  break;
            case S_PIT:      n=5000;  break;
            case S_ULTRA:    n=11000; break;
            case S_VOLTA:    n=12000; break;
            default:         n=6000;  break;
        }
        if(n<4) n=4;
        if(n>SFX_MAX) n=SFX_MAX;
        sfx_frames[s]=(uint32_t)n;

        float ph=0.0f, ph2=0.0f, lp=0.0f, lp2=0.0f;
        for(int i=0;i<n;i++){
            float t=(float)i/(float)n;
            float env=1.0f-t;
            float freq=440.0f, val=0.0f;

            switch(s){
                case S_NITRO:{
                    freq=900.0f+2100.0f*t;
                    lp=lp*0.72f+arbip()*0.28f;
                    float e=(t<0.10f)?(t/0.10f):(1.0f-(t-0.10f)/0.90f);
                    val=(lp*0.80f+SenF(ph)*0.42f+SenF(ph2)*0.16f)
                        *15000.0f*e;
                    break;}
                case S_COLISAO:{
                    freq=150.0f-95.0f*t;
                    lp=lp*0.55f+arbip()*0.45f;
                    val=(lp*0.85f+SenF(ph*3.70f)*0.34f
                        +SenF(ph*5.30f)*0.20f+SenF(ph)*0.45f)
                        *16000.0f*env*env;
                    break;}
                case S_SAIDA:{
                    freq=90.0f;
                    lp=lp*0.86f+arbip()*0.14f;
                    float hp=lp-lp2; lp2=lp2*0.90f+lp*0.10f;
                    val=(hp*0.95f+lp*0.45f)*9500.0f*(0.35f+0.65f*env);
                    break;}
                case S_MARCHA:{
                    freq=210.0f-130.0f*t;
                    float cl=(t<0.05f)?arbip()*1.5f:0.0f;
                    val=(cl+SenF(ph)*0.45f)*9000.0f*env;
                    break;}
                case S_PIT:{
                    freq=520.0f+380.0f*t;
                    lp=lp*0.80f+arbip()*0.20f;
                    val=(lp*0.55f+SenF(ph)*0.32f+SenF(ph2)*0.14f)
                        *8500.0f*(0.35f+0.65f*env);
                    break;}
                case S_ULTRA:{
                    int d=(int)(t*2.0f);
                    float m[]={1.0f,1.5f};
                    freq=620.0f*m[d>1?1:d];
                    float loc=(t*2.0f)-(float)d;
                    float corpo=1.0f-loc*0.30f;
                    float cauda=(t<0.75f)?1.0f:(1.0f-(t-0.75f)/0.25f);
                    val=(Pul(ph,0.35f)*0.40f+Saw(ph2)*0.26f
                        +SenF(ph)*0.34f)*13000.0f*corpo*cauda;
                    break;}
                case S_VOLTA:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.25f,1.5f};
                    freq=560.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    float corpo=1.0f-loc*0.28f;
                    float cauda=(t<0.80f)?1.0f:(1.0f-(t-0.80f)/0.20f);
                    val=(Pul(ph,0.30f)*0.42f+SenF(ph2)*0.24f
                        +SenF(ph)*0.34f)*13000.0f*corpo*cauda;
                    break;}
                case S_FIM:{
                    int d=(int)(t*6.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f};
                    freq=440.0f*m[d>5?5:d];
                    float loc=(t*6.0f)-(float)d;
                    val=(Saw(ph)*0.34f+Saw(ph2)*0.22f+SenF(ph)*0.44f)
                        *14000.0f*(1.0f-loc*0.35f);
                    break;}
                case S_GAMEOVER:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,0.8f,0.63f,0.5f};
                    freq=380.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(Saw(ph)*0.40f+SenF(ph*0.5f)*0.34f)
                        *14000.0f*(1.0f-t*0.4f)*(1.0f-loc*0.20f);
                    break;}
                case S_BIP:
                    freq=880.0f;
                    val=SenF(ph)*14000.0f*(1.0f-t*0.7f);
                    if(t<0.02f) val*=t/0.02f;
                    break;
                case S_FOGO:
                    if(t<0.10f){
                        freq=900.0f;
                        val=arbip()*15000.0f*(1.0f-t/0.10f);
                    } else {
                        freq=1500.0f-1100.0f*t;
                        val=(SenF(ph)*0.4f+arbip()*0.6f)*10000.0f*env*env;
                    }
                    break;
                case S_CAMPEAO:{
                    int d=(int)(t*7.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f,3.0f,4.0f};
                    freq=440.0f*m[d>6?6:d];
                    float loc=(t*7.0f)-(float)d;
                    val=(Saw(ph)*0.30f+Saw(ph2)*0.22f+SenF(ph)*0.40f
                        +SenF(ph*3.0f)*0.10f)
                        *15000.0f*(1.0f-loc*0.35f)*(1.0f-t*0.25f);
                    break;}
                default:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.5f,2.0f};
                    freq=440.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(Pul(ph,0.40f)*0.45f+SenF(ph2)*0.25f)
                        *13000.0f*(1.0f-loc*0.5f);
                    break;}
            }
            ph =Wrap1(ph +freq/AUD_SR);
            ph2=Wrap1(ph2+(freq*2.0f)/AUD_SR);
            if(val> 32000.0f) val= 32000.0f;
            if(val<-32000.0f) val=-32000.0f;
            sfx[s][i]=(int16_t)val;
        }
    }
    for(int i=0;i<EV_SLOTS;i++){
        ev[i].id=-1; ev[i].pos=0; ev[i].prio=0; ev[i].vol=0.8f;
    }
}

static float Vol_Do_Evento(int id){
    switch(id){
        case S_NITRO:   return Cfg.vol_nitro  /100.0f;
        case S_ULTRA:   return Cfg.vol_ultra  /100.0f;
        case S_COLISAO: return Cfg.vol_colisao/100.0f;
        case S_VOLTA:   return CFG_VOL_VOLTA  /100.0f;
        case S_BIP:     return CFG_VOL_BIP    /100.0f;
        case S_FOGO:    return CFG_VOL_FOGO   /100.0f;
        case S_FIM:
        case S_CAMPEAO: return CFG_VOL_FIM    /100.0f;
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

/* ============================================================================
   [6b] MUSICA — 8 temas proprios
   
   Grelha: 4 compassos x 8 colcheias = 32 passos, repetida.
   Bateria em semicolcheias (16 por compasso).
   O buffer fica com um numero INTEIRO de compassos: loop sem clique.
   
   mel: semitons acima da tonica.  -1 = pausa   -2 = sustenta
============================================================================ */

typedef struct {
    const char* nome;
    int16_t bpm;
    float   tom;
    int8_t  mel[32];
    int8_t  raiz[4];
    uint8_t maj4;         /* bit i = compasso i e maior */
    uint8_t baixo;        /* estilo 0..3 */
    uint8_t bat;          /* estilo 0..3 */
    uint8_t lead;         /* timbre 0..3 */
    uint8_t eco;          /* 0..3 */
} TemaMus;

static const TemaMus g_mus_tema[N_PISTAS] = {
  { "TEMA CAMPO", 140, 220.00f,
    { 12,-2,15,12, 19,-2,17,15,  17,-2,15,17, 20,-2,17,15,
      15,-2,12,15, 19,-2,15,12,  10,-2,14,10, 17,-2,14,10 },
    { 0, 8, 3,10 }, 0x0E, 0, 0, 0, 2 },

  { "TEMA DESERTO", 132, 146.83f,
    { 12,-2,13,12, 15,-2,13,12,  13,-2,12,13, 17,-2,15,13,
      12,-2,10,12, 15,-2,12,10,  10,-2, 8,10, 13,-2,12,-1 },
    { 0, 1, 0,10 }, 0x0A, 2, 1, 3, 3 },

  { "TEMA NOITE", 126, 164.81f,
    { 12,-1,-2,15, -1,19,-2,-1,  17,-1,15,-2, -1,12,-2,-1,
      15,-2,-1,12, -1,15,19,-2,  14,-1,-2,10, -1, 7,-2,-1 },
    { 0, 5, 3, 7 }, 0x0C, 1, 2, 2, 3 },

  { "TEMA NEVE", 118, 130.81f,
    { 12,-2,-2,15, -2,19,-2,17,  20,-2,-2,17, -2,15,-2,12,
      19,-2,-2,15, -2,14,-2,10,  17,-2,-2,12, -2,15,-2,-1 },
    { 0, 8,10, 5 }, 0x06, 3, 3, 0, 3 },

  { "TEMA MONTANHA", 146, 196.00f,
    { 12,12,-2,15, 14,12,-2,10,  14,14,-2,17, 15,14,-2,12,
      15,15,-2,19, 17,15,-2,12,  17,15,14,12, 10,12,-2,-1 },
    { 0,10, 8, 3 }, 0x0E, 1, 1, 1, 1 },

  { "TEMA CANYON", 138, 220.00f,
    {  0,-2, 3, 6,  7,-2,10,12,  12,-2,10, 7,  6,-2, 3, 0,
       5,-2, 8,12, 15,-2,12, 8,   7,-2,10,14, 17,-2,14,10 },
    { 0, 0, 5, 7 }, 0x00, 2, 0, 0, 2 },

  { "TEMA LITORAL", 152, 174.61f,
    { 12,-2,16,12, 19,-2,17,16,  17,-2,14,17, 21,-2,19,17,
      19,-2,16,19, 24,-2,21,19,  16,14,12,14, 16,-2,12,-1 },
    { 0, 5, 7, 9 }, 0x07, 1, 1, 2, 2 },

  { "TEMA FINAL", 158, 146.83f,
    { 12,12,15,-2, 17,15,12,-2,  10,10,14,-2, 15,14,10,-2,
       8, 8,12,-2, 14,12, 8,-2,   7, 7,11,-2, 12,11, 7,-1 },
    { 0,10, 8, 7 }, 0x0E, 1, 1, 3, 3 }
};

static const int8_t mus_bx[4][8]={
    { 0, 0,12, 0,  0, 0,12, 7 },
    { 0,12, 0,12,  0,12, 0,12 },
    { 0, 0, 7, 0,  0, 0,10, 7 },
    { 0, 0, 0,12,  7, 7, 0,10 }
};

static const uint16_t bat_kick [4]={ 0x0101, 0x0141, 0x0109, 0x0501 };
static const uint16_t bat_caixa[4]={ 0x1010, 0x1010, 0x1014, 0x1010 };
static const uint16_t bat_hat  [4]={ 0x5555, 0xFFFF, 0xAAAA, 0xEEEE };

static void Gerar_Musica(int tema){
    Init_Seno(); Init_Sem();
    if(tema<0) tema=0;
    if(tema>=N_PISTAS) tema=N_PISTAS-1;
    if(mus_pronta && mus_tema==tema) return;

    const TemaMus* T=&g_mus_tema[tema];

    float passo_ideal=(AUD_SR*60.0f)/((float)T->bpm*2.0f);
    int bars=(int)((float)MUS_FRAMES/(passo_ideal*8.0f)+0.5f);
    bars=((bars+2)/4)*4;
    if(bars<4)  bars=4;
    if(bars>32) bars=32;

    int   passos=bars*8;
    float passo =(float)MUS_FRAMES/(float)passos;
    float passo16=passo*0.5f;

    uint16_t mk=bat_kick [T->bat&3];
    uint16_t mc=bat_caixa[T->bat&3];
    uint16_t mh=bat_hat  [T->bat&3];
    const int8_t* bx=mus_bx[T->baixo&3];

    int   step_ant=-1, s16_ant=-1, bar_ant=-1;
    float fm=T->tom, fb=T->tom*0.5f, fp1=T->tom, fp2=T->tom;
    float env_m=0.0f, env_b=0.0f, env_p=0.15f;
    float pl=0.0f, pl2=0.0f, pb=0.0f, pp1=0.0f, pp2=0.0f, pv=0.0f;
    float ek=0.0f, es=0.0f, eh=0.0f, fk=110.0f, pk=0.0f;
    float lead_lp=0.0f, bass_lp=0.0f, nz_lp=0.0f, nz_hp=0.0f;

    for(int i=0;i<MUS_FRAMES;i++){
        float posf=(float)i/passo;
        int step=(int)posf; if(step>=passos) step=passos-1;
        float tn=posf-(float)step;
        int bar=(step/8)%4;
        int sb =step%8;

        if(step!=step_ant){
            step_ant=step;
            int nm=T->mel[step%32];
            if(nm>=0){ fm=Nota(T->tom,nm); env_m=1.0f; }
            else if(nm==-1){ env_m=0.0f; }

            int rn=T->raiz[bar];
            fb=Nota(T->tom,rn+bx[sb]-12);
            env_b=1.0f;
        }
        if(bar!=bar_ant){
            bar_ant=bar;
            int rn=T->raiz[bar];
            bool maj=((T->maj4>>bar)&1)!=0;
            fp1=Nota(T->tom,rn);
            fp2=Nota(T->tom,rn+(maj?4:3));
            env_p=0.15f;
        }

        int s16=(int)((float)i/passo16);
        if(s16>=passos*2) s16=passos*2-1;
        if(s16!=s16_ant){
            s16_ant=s16;
            uint16_t bit=(uint16_t)(1u<<(s16%16));
            if(mk&bit){ ek=1.0f; fk=112.0f; }
            if(mc&bit){ es=1.0f; }
            if(mh&bit){ eh=1.0f; }
        }

        float gate=(tn<0.86f)?1.0f:(1.0f-(tn-0.86f)/0.14f);
        if(gate<0.0f) gate=0.0f;
        if(env_m>0.0f){
            if(tn<0.06f) env_m=1.0f;
            else env_m-=1.0f/(passo*1.6f);
            if(env_m<0.0f) env_m=0.0f;
        }
        if(env_b>0.0f){
            env_b-=1.0f/(passo*0.95f);
            if(env_b<0.0f) env_b=0.0f;
        }
        env_p+=(0.78f-env_p)*0.0006f;

        pv=Wrap1(pv+5.5f/AUD_SR);
        float vib=1.0f+((T->lead==3)?0.008f:0.004f)*SenF(pv);
        pl =Wrap1(pl +(fm*vib)/AUD_SR);
        pl2=Wrap1(pl2+(fm*1.006f*vib)/AUD_SR);

        float raw;
        switch(T->lead&3){
            case 0: raw=Pul(pl,0.25f)*0.58f+Pul(pl2,0.30f)*0.34f; break;
            case 1: raw=Saw(pl)*0.48f+Saw(pl2)*0.28f+SenF(pl*2.0f)*0.20f; break;
            case 2: raw=Pul(pl,0.50f)*0.52f+Pul(pl*2.0f,0.50f)*0.22f; break;
            default:raw=Saw(pl)*0.54f+Saw(pl2)*0.34f; break;
        }
        lead_lp+=(raw-lead_lp)*0.50f;
        float lead=lead_lp*env_m*gate;

        pb=Wrap1(pb+fb/AUD_SR);
        float braw=Saw(pb)*0.55f+SenF(pb*0.5f)*0.45f;
        bass_lp+=(braw-bass_lp)*0.26f;
        float baixo=bass_lp*env_b*gate;

        pp1=Wrap1(pp1+fp1/AUD_SR);
        pp2=Wrap1(pp2+fp2/AUD_SR);
        float pad=(SenF(pp1)*0.55f+SenF(pp2)*0.45f)*env_p;

        float nz=arbip();
        nz_lp=nz_lp*0.70f+nz*0.30f;
        nz_hp=nz-nz_lp;

        float drums=0.0f;
        if(ek>0.002f){
            fk*=0.99969f;
            pk=Wrap1(pk+fk/AUD_SR);
            drums+=SenF(pk)*ek*0.95f;
            ek*=0.99900f;
        }
        if(es>0.002f){
            drums+=(nz_hp*0.70f+SenF(pk*1.7f)*0.22f)*es*0.55f;
            es*=0.99850f;
        }
        if(eh>0.002f){
            drums+=nz_hp*eh*0.20f;
            eh*=0.99750f;
        }

        float cl=lead*0.30f+baixo*0.34f+pad*0.11f+drums*0.30f;
        float cr=lead*0.34f+baixo*0.34f+pad*0.08f+drums*0.30f;

        float l=cl*9500.0f, r=cr*9500.0f;
        if(l> 30000.0f) l= 30000.0f;
        if(l<-30000.0f) l=-30000.0f;
        if(r> 30000.0f) r= 30000.0f;
        if(r<-30000.0f) r=-30000.0f;
        g_musica[i*2]  =(int16_t)l;
        g_musica[i*2+1]=(int16_t)r;
    }

    /* crossfade do fim com o inicio */
    {
        int xf=256;
        if(xf>MUS_FRAMES/8) xf=MUS_FRAMES/8;
        for(int k=0;k<xf;k++){
            float a=(float)k/(float)xf;
            int it=(MUS_FRAMES-xf+k)*2, ih=k*2;
            g_musica[it]  =(int16_t)((float)g_musica[it]  *(1.0f-a)
                                    +(float)g_musica[ih]  *a);
            g_musica[it+1]=(int16_t)((float)g_musica[it+1]*(1.0f-a)
                                    +(float)g_musica[ih+1]*a);
        }
    }

    /* eco ping-pong circular */
    {
        float gan[4]={0.0f,0.12f,0.20f,0.28f};
        float g=gan[T->eco&3];
        int dly=(int)(AUD_SR*0.115f);
        if(g>0.01f && dly<MUS_FRAMES/4){
            for(int i=0;i<MUS_FRAMES;i++){
                int j=i-dly; if(j<0) j+=MUS_FRAMES;
                int l=g_musica[i*2]  +(int)((float)g_musica[j*2+1]*g);
                int r=g_musica[i*2+1]+(int)((float)g_musica[j*2]  *g);
                if(l> 32000) l= 32000; if(l<-32000) l=-32000;
                if(r> 32000) r= 32000; if(r<-32000) r=-32000;
                g_musica[i*2]  =(int16_t)l;
                g_musica[i*2+1]=(int16_t)r;
            }
        }
    }

    mus_pos=0; mus_pronta=true; mus_tema=tema;
}

/* ============================================================================
   [6c] MOTOR + DERRAPE + MISTURA
   
   MOTOR: RPM sai da velocidade DENTRO da marcha. Ao subir de marcha o
   teto sobe, o RPM cai, o som desce e volta a subir.
   DERRAPE: ruido em dois ressonadores (~1.7 kHz e ~2.6 kHz) + parciais
   tonais com glide. Guincho, nao chiado. Na relva vira gravilha.
============================================================================ */

static float mot_rpm=0.16f, mot_amp=0.0f;
static float mot_p1=0,mot_p2=0,mot_p3=0,mot_ps=0;
static float mot_blo=0,mot_bba=0;
static float mot_nlp=0,mot_crack=0,mot_vento=0;
static float mot_turbo=0,mot_turbo_amp=0;

static float der_amp=0.0f;
static float der_b1lo=0,der_b1ba=0,der_b2lo=0,der_b2ba=0;
static float der_t1=0,der_t2=0,der_lfo=0,der_lfo2=0;

static float Marcha_Teto_Aud(void){
    float t;
    switch(p_marcha){
        case 1: t=p_vel_max*0.32f; break;
        case 2: t=p_vel_max*0.58f; break;
        case 3: t=p_vel_max*0.82f; break;
        default:t=p_vel_max;       break;
    }
    if(p_nitro_on) t*=FATOR_NITRO;
    return (t>0.0f)?t:1.0f;
}

static void Mixar_E_Tocar(void){
    Init_Seno();

    float fv=p_vel/(p_vel_max>0.0f?p_vel_max:1.0f);
    if(fv<0.0f) fv=0.0f;
    if(fv>1.20f) fv=1.20f;

    float teto=Marcha_Teto_Aud();
    float frac=p_vel/teto;
    if(frac<0.0f) frac=0.0f;
    if(frac>1.12f) frac=1.12f;

    float throttle=((k_acel||cruise)&&!k_freio)?1.0f:0.0f;
    if(esperando||pausado||game_over||corrida_fim||tg_no_menu) throttle=0.0f;

    float rpm_alvo=0.16f+0.88f*frac;
    if(countdown>0) rpm_alvo=0.34f;
    if(esperando||game_over||tg_no_menu) rpm_alvo=0.16f;
    if(p_nitro_on) rpm_alvo+=0.06f;
    if(rpm_alvo>1.10f) rpm_alvo=1.10f;

    float amp_alvo=2400.0f+5200.0f*rpm_alvo+2600.0f*throttle;
    if(esperando||pausado||game_over) amp_alvo*=0.30f;
    if(corrida_fim) amp_alvo*=0.25f;
    if(tg_no_menu)  amp_alvo*=0.35f;
    if(countdown>0) amp_alvo*=0.75f;
    amp_alvo*=Cfg.vol_motor/100.0f;

    float f_corpo=380.0f+1100.0f*rpm_alvo+480.0f*throttle;
    float fc=2.0f*msin(M_PI_F*f_corpo/AUD_SR);
    if(fc>0.90f) fc=0.90f;

    float carga=fabsf_(steer)*(0.35f+0.65f*fv);
    bool  grama=(p_x<-1.0f||p_x>1.0f);
    float der_alvo=0.0f;
    if(derrape_nivel==1)      der_alvo=0.34f;
    else if(derrape_nivel==2) der_alvo=0.68f;
    else if(derrape_nivel>=3) der_alvo=1.00f;
    der_alvo*=0.60f+0.40f*fminf_(carga*1.5f,1.0f);
    if(grama) der_alvo*=0.75f;
    if(pausado||esperando||game_over||corrida_fim||tg_no_menu) der_alvo=0.0f;

    float fr1=grama? 720.0f:(1720.0f+380.0f*carga);
    float fr2=grama?1180.0f:(2650.0f+460.0f*carga);
    float c1=2.0f*msin(M_PI_F*fr1/AUD_SR);
    float c2=2.0f*msin(M_PI_F*fr2/AUD_SR);
    float q1=grama?0.70f:0.25f;
    float q2=grama?0.80f:0.30f;
    float amp_der_max=7200.0f*(Cfg.vol_derrape/100.0f);
    float pan=steer*0.30f;
    float gl=1.0f-pan, gr=1.0f+pan;

    float mus_vol=Cfg.vol_musica/100.0f;
    if(pausado) mus_vol*=0.40f;
    if(corrida_fim||game_over) mus_vol*=0.48f;
    if(esperando) mus_vol*=0.80f;
    if(countdown>0) mus_vol*=0.48f;
    if(celebrando) mus_vol*=0.32f;

    for(int i=0;i<MIX_FRAMES;i++){
        float vl=0.0f, vr=0.0f;

        /* ---------------- MOTOR ---------------- */
        float kr=(rpm_alvo>mot_rpm)?0.0016f:0.0009f;
        mot_rpm+=(rpm_alvo-mot_rpm)*kr;
        mot_amp+=(amp_alvo-mot_amp)*0.0012f;

        float fmot=24.0f+196.0f*mot_rpm;
        float inc=fmot/AUD_SR;
        mot_p1=Wrap1(mot_p1+inc);
        mot_p2=Wrap1(mot_p2+inc*2.0f);
        mot_p3=Wrap1(mot_p3+inc*3.0f);
        mot_ps=Wrap1(mot_ps+inc*0.5f);

        float nz=arbip();
        mot_nlp=mot_nlp*0.80f+nz*0.20f;

        float duty=0.16f+0.26f*throttle;
        float exc=Pul(mot_p1,duty)*0.50f
                + Pul(mot_p2,0.40f)*0.18f
                + Saw(mot_p3)*0.10f
                + SenF(mot_ps)*0.34f
                + mot_nlp*(0.20f+0.55f*throttle)*(0.35f+0.65f*mot_rpm);

        if(throttle<0.1f&&mot_rpm>0.45f&&arand()<0.0004f) mot_crack=1.0f;
        mot_crack*=0.985f;
        exc+=nz*mot_crack*0.55f;

        mot_blo+=fc*mot_bba;
        float hi=exc-mot_blo-0.45f*mot_bba;
        mot_bba+=fc*hi;
        float motor=mot_blo*0.85f+mot_bba*0.45f+exc*0.12f;

        vl+=motor*mot_amp;
        vr+=motor*mot_amp;

        float ta=p_nitro_on?1.0f:0.0f;
        mot_turbo_amp+=(ta-mot_turbo_amp)*0.0008f;
        if(mot_turbo_amp>0.002f){
            mot_turbo=Wrap1(mot_turbo+(1500.0f+2200.0f*mot_rpm)/AUD_SR);
            float tw=SenF(mot_turbo)*mot_turbo_amp*900.0f
                     *(Cfg.vol_nitro/100.0f);
            vl+=tw; vr+=tw;
        }

        mot_vento=mot_vento*0.94f+nz*0.06f;
        float vw=mot_vento*fv*fv*1800.0f;
        vl+=vw; vr+=vw;

        /* ---------------- DERRAPE ---------------- */
        float kd=(der_alvo>der_amp)?0.0012f:0.00035f;
        der_amp+=(der_alvo-der_amp)*kd;

        if(der_amp>0.002f){
            float rn=arbip();
            der_b1lo+=c1*der_b1ba;
            float h1=rn-der_b1lo-q1*der_b1ba;
            der_b1ba+=c1*h1;

            der_b2lo+=c2*der_b2ba;
            float h2=rn-der_b2lo-q2*der_b2ba;
            der_b2ba+=c2*h2;

            der_lfo =Wrap1(der_lfo +11.0f/AUD_SR);
            der_lfo2=Wrap1(der_lfo2+ 2.3f/AUD_SR);
            float wob  =0.68f+0.24f*SenF(der_lfo)+0.12f*SenF(der_lfo2);
            float glide=1.0f+0.035f*SenF(der_lfo2);

            der_t1=Wrap1(der_t1+(fr1*glide)/AUD_SR);
            der_t2=Wrap1(der_t2+(fr2*glide*0.997f)/AUD_SR);
            float tonal=(SenF(der_t1)*0.60f+SenF(der_t2)*0.32f)
                        *(grama?0.08f:0.30f);

            float sk=(der_b1ba*0.55f+der_b2ba*0.35f+tonal)*wob;
            float a=sk*der_amp*amp_der_max;
            vl+=a*gl;
            vr+=a*gr;
        }

        /* ---------------- MUSICA ---------------- */
        if(mus_pronta){
            uint32_t idx=mus_pos+(uint32_t)i;
            while(idx>=MUS_FRAMES) idx-=MUS_FRAMES;
            vl+=(float)g_musica[idx*2]  *mus_vol;
            vr+=(float)g_musica[idx*2+1]*mus_vol;
        }

        /* ---------------- EVENTOS ---------------- */
        for(int s=0;s<EV_SLOTS;s++){
            if(ev[s].id<0) continue;
            uint32_t idx=ev[s].pos+(uint32_t)i;
            if(idx<sfx_frames[ev[s].id]){
                float a=(float)sfx[ev[s].id][idx]*ev[s].vol;
                vl+=a; vr+=a;
            }
        }

        if(vl> 28000.0f) vl= 28000.0f+(vl-28000.0f)*0.35f;
        if(vl<-28000.0f) vl=-28000.0f+(vl+28000.0f)*0.35f;
        if(vr> 28000.0f) vr= 28000.0f+(vr-28000.0f)*0.35f;
        if(vr<-28000.0f) vr=-28000.0f+(vr+28000.0f)*0.35f;
        if(vl> 32000.0f) vl= 32000.0f;
        if(vl<-32000.0f) vl=-32000.0f;
        if(vr> 32000.0f) vr= 32000.0f;
        if(vr<-32000.0f) vr=-32000.0f;

        g_mix[i*2]  =(int16_t)vl;
        g_mix[i*2+1]=(int16_t)vr;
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
   [8] ATMOSFERA
============================================================================ */

static void Init_Atmosfera(int p){
    g_n_nuv=0; g_n_est=0; g_n_flo=0; g_n_pin=0; g_n_ave=0;
    g_relampago=0; g_relampago_cool=120+rand_int(200);

    switch(p){
        case 0: g_ceu_tipo=CEU_NUVENS;   break;
        case 1: g_ceu_tipo=CEU_SOL;      break;
        case 2: g_ceu_tipo=CEU_NOITE;    break;
        case 3: g_ceu_tipo=CEU_NEVE;     break;
        case 4: g_ceu_tipo=CEU_ALPINO;   break;
        case 5: g_ceu_tipo=CEU_POEIRA;   break;
        case 6: g_ceu_tipo=CEU_TROPICAL; break;
        default:g_ceu_tipo=CEU_CHUVA;    break;
    }

    if(g_ceu_tipo==CEU_NUVENS||g_ceu_tipo==CEU_ALPINO||
       g_ceu_tipo==CEU_TROPICAL||g_ceu_tipo==CEU_POEIRA)
    {
        int n=(g_ceu_tipo==CEU_NUVENS)?12:
              (g_ceu_tipo==CEU_TROPICAL)?9:
              (g_ceu_tipo==CEU_ALPINO)?7:5;
        if(n>MAX_NUVENS) n=MAX_NUVENS;
        g_n_nuv=n;
        for(int i=0;i<n;i++){
            g_nuv[i].x=frand()*(float)(GW+240)-120.0f;
            g_nuv[i].y=(float)(14+rand_int(105));
            g_nuv[i].w=(float)(46+rand_int(56));
            g_nuv[i].vel=0.06f+frand()*0.16f;
            g_nuv[i].tipo=rand_int(3);
        }
    }
    if(g_ceu_tipo==CEU_NOITE){
        g_n_est=MAX_ESTRELAS;
        for(int i=0;i<g_n_est;i++){
            g_est[i].x=frand()*(float)GW;
            g_est[i].y=frand()*(float)(HORIZON-GY-14);
            g_est[i].fase=rand_int(240);
            g_est[i].brilho=40+rand_int(60);
        }
    }
    if(g_ceu_tipo==CEU_NEVE){
        g_n_flo=MAX_FLOCOS;
        for(int i=0;i<g_n_flo;i++){
            int cam=i%3;
            g_flo[i].camada=cam;
            g_flo[i].x=frand()*(float)GW;
            g_flo[i].y=frand()*(float)GH;
            g_flo[i].vy=0.5f+(float)cam*0.7f+frand()*0.4f;
            g_flo[i].vx=(frand()-0.5f)*0.5f;
            g_flo[i].tam=1+cam;
        }
    }
    if(g_ceu_tipo==CEU_CHUVA){
        g_n_pin=MAX_PINGOS;
        for(int i=0;i<g_n_pin;i++){
            g_pin[i].x=frand()*(float)(GW+120)-60.0f;
            g_pin[i].y=frand()*(float)GH;
            g_pin[i].vy=7.0f+frand()*5.0f;
            g_pin[i].vx=-1.6f-frand()*1.2f;
            g_pin[i].comp=6+rand_int(8);
        }
    }
    if(g_ceu_tipo==CEU_ALPINO||g_ceu_tipo==CEU_POEIRA||
       g_ceu_tipo==CEU_TROPICAL)
    {
        int n=(g_ceu_tipo==CEU_TROPICAL)?5:3;
        if(n>MAX_AVES) n=MAX_AVES;
        g_n_ave=n;
        for(int i=0;i<n;i++){
            g_ave[i].x=frand()*(float)GW;
            g_ave[i].y=(float)(24+rand_int(90));
            g_ave[i].vx=(frand()<0.5f?-1.0f:1.0f)*(0.25f+frand()*0.45f);
            g_ave[i].fase=frand()*2.0f*M_PI_F;
            g_ave[i].tam=4+rand_int(5);
        }
    }
}

static void Update_Atmosfera(void){
    if(!Cfg.ceus) return;

    float arrasto=p_vel*0.015f;
    for(int i=0;i<g_n_nuv;i++){
        g_nuv[i].x-=g_nuv[i].vel+arrasto;
        float lim=g_nuv[i].w+140.0f;
        if(g_nuv[i].x<-lim) g_nuv[i].x=(float)GW+100.0f+frand()*80.0f;
    }
    for(int i=0;i<g_n_est;i++){
        g_est[i].fase++;
        if(g_est[i].fase>=240) g_est[i].fase=0;
    }
    {
        float vento=steer*0.6f+p_vel*0.025f;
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
    {
        float vento=steer*0.5f;
        for(int i=0;i<g_n_pin;i++){
            g_pin[i].y+=g_pin[i].vy;
            g_pin[i].x+=g_pin[i].vx-vento;
            if(g_pin[i].y>(float)GH){
                g_pin[i].y=-12.0f;
                g_pin[i].x=frand()*(float)(GW+120)-20.0f;
            }
            if(g_pin[i].x<-70.0f) g_pin[i].x=(float)GW+40.0f;
        }
    }
    for(int i=0;i<g_n_ave;i++){
        g_ave[i].x+=g_ave[i].vx;
        g_ave[i].fase+=0.10f;
        if(g_ave[i].fase>2.0f*M_PI_F) g_ave[i].fase-=2.0f*M_PI_F;
        g_ave[i].y+=msin(g_ave[i].fase*0.4f)*0.20f;
        if(g_ave[i].x<-30.0f) g_ave[i].x=(float)GW+20.0f;
        if(g_ave[i].x>(float)GW+30) g_ave[i].x=-20.0f;
        if(g_ave[i].y<16.0f) g_ave[i].y=16.0f;
        if(g_ave[i].y>130.0f) g_ave[i].y=130.0f;
    }
    if(g_ceu_tipo==CEU_CHUVA){
        if(g_relampago>0) g_relampago--;
        if(g_relampago_cool>0) g_relampago_cool--;
        else {
            g_relampago=3+rand_int(4);
            g_relampago_cool=180+rand_int(320);
        }
    }
}

/* ============================================================================
   [9] COMEMORACAO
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

static void Iniciar_Celebracao(bool mundial){
    celebrando=true; celeb_mundial=mundial;
    celeb_timer=0; prox_fogo=0;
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
    Explodir_Fogo(GX+GW*0.5f,GY+GH*0.32f);
    if(mundial){
        Explodir_Fogo(GX+GW*0.25f,GY+GH*0.42f);
        Explodir_Fogo(GX+GW*0.75f,GY+GH*0.42f);
        Tocar(S_CAMPEAO,2);
    }
}
static void Parar_Celebracao(void){
    celebrando=false; celeb_mundial=false;
    for(int i=0;i<MAX_FOGO;i++) g_fogo[i].vida=0;
}
static void Update_Celebracao(void){
    if(!celebrando) return;
    celeb_timer++;
    prox_fogo--;
    if(prox_fogo<=0){
        Explodir_Fogo(GX+60.0f+frand()*(GW-120.0f),
                      GY+50.0f+frand()*(GH*0.55f));
        if(celeb_mundial){
            if(rand_int(100)<45)
                Explodir_Fogo(GX+60.0f+frand()*(GW-120.0f),
                              GY+50.0f+frand()*(GH*0.55f));
            prox_fogo=18+rand_int(16);
        } else prox_fogo=28+rand_int(24);
    }
    for(int i=0;i<MAX_FOGO;i++){
        Fogo* f=&g_fogo[i];
        if(f->vida<=0) continue;
        f->x+=f->dx; f->y+=f->dy;
        f->dy+=0.09f; f->dx*=0.975f; f->dy*=0.975f;
        f->vida--;
    }
    for(int i=0;i<MAX_CONFETE;i++){
        Confete* c=&g_conf[i];
        c->fase++; if(c->fase>=240) c->fase=0;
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
    for(int i=0;i<MAX_FOGO;i++){
        Fogo* f=&g_fogo[i];
        if(f->vida<=0) continue;
        int px=(int)f->x,py=(int)f->y;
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
   [10] CEU
============================================================================ */

static void Draw_Nuvem(int bx,int by,int w,uint32_t cor,uint32_t sombra,int tipo){
    if(bx+w<GX||bx>GX+GW) return;
    int h=w*30/100; if(h<5) h=5;

    #define NB(x,y,ww,hh,c) do{ \
        int _x=(x),_y=(y),_w=(ww),_h=(hh); \
        if(_w<1)_w=1; if(_h<1)_h=1; \
        if(_x<GX){_w-=(GX-_x);_x=GX;} \
        if(_y<GY){_h-=(GY-_y);_y=GY;} \
        if(_x+_w>GX+GW)_w=(GX+GW)-_x; \
        if(_y+_h>HORIZON)_h=HORIZON-_y; \
        if(_w>0&&_h>0) graphics_fill_rect(_x,_y,_w,_h,(c)); \
    }while(0)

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

static void Draw_Sol(int cx,int cy,int raio,uint32_t nucleo,uint32_t halo,int raios){
    for(int k=4;k>=1;k--){
        int rr=raio+k*raio/3;
        uint32_t hc=Mistura(halo,nucleo,12+(4-k)*10);
        for(int yy=-rr;yy<=rr;yy++){
            int dy=yy<0?-yy:yy;
            if(dy>rr) continue;
            int t=dy*100/rr;
            int hw=rr-(t*t*rr)/10000;
            if(hw<1) continue;
            int py=cy+yy;
            if(py<GY||py>=HORIZON) continue;
            int xa=cx-hw,xb=cx+hw;
            if(xb<GX||xa>GX+GW) continue;
            if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
            if(xb>xa) graphics_fill_rect(xa,py,xb-xa,1,hc);
        }
    }
    for(int yy=-raio;yy<=raio;yy++){
        int dy=yy<0?-yy:yy;
        int t=dy*100/raio;
        int hw=raio-(t*t*raio)/10000;
        if(hw<1) continue;
        int py=cy+yy;
        if(py<GY||py>=HORIZON) continue;
        int xa=cx-hw,xb=cx+hw;
        if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
        if(xb>xa) graphics_fill_rect(xa,py,xb-xa,1,nucleo);
    }
    if(raios){
        int pulse=(tick/8)%3;
        for(int k=0;k<8;k++){
            float ang=(float)k*M_PI_F*0.25f+(float)tick*0.002f;
            int dist=raio+12+pulse*3;
            int px=cx+(int)(mcos(ang)*(float)dist);
            int py=cy+(int)(msin(ang)*(float)dist);
            if(px<GX||px>=GX+GW||py<GY||py>=HORIZON) continue;
            graphics_fill_rect(px-1,py-1,3,3,Mistura(nucleo,halo,40));
        }
    }
}

static void Draw_Lua(int cx,int cy,int raio){
    for(int yy=-raio;yy<=raio;yy++){
        int dy=yy<0?-yy:yy;
        int t=dy*100/raio;
        int hw=raio-(t*t*raio)/10000;
        if(hw<1) continue;
        int py=cy+yy;
        if(py<GY||py>=HORIZON) continue;
        int xa=cx-hw,xb=cx+hw;
        if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
        if(xb>xa) graphics_fill_rect(xa,py,xb-xa,1,0xE8E8DC);
    }
    graphics_fill_rect(cx-raio/3,cy-raio/4,raio/4,raio/4,0xC8C8BC);
    graphics_fill_rect(cx+raio/5,cy+raio/6,raio/3,raio/5,0xD0D0C4);
    graphics_fill_rect(cx-raio/6,cy+raio/3,raio/5,raio/6,0xC4C4B8);
    for(int k=1;k<=2;k++){
        int rr=raio+k*5;
        for(int yy=-rr;yy<=rr;yy+=2){
            int dy=yy<0?-yy:yy;
            int t=dy*100/rr;
            int hw=rr-(t*t*rr)/10000;
            if(hw<1) continue;
            int py=cy+yy;
            if(py<GY||py>=HORIZON) continue;
            int xa=cx-hw,xb=cx+hw;
            if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
            if(xb>xa) graphics_fill_rect(xa,py,xb-xa,1,0x303848);
        }
    }
}

static void Draw_Ave(int bx,int by,int tam,uint32_t cor,float fase){
    if(bx<GX-20||bx>GX+GW+20) return;
    int flap=(int)(msin(fase)*3.0f);
    for(int k=0;k<tam;k++){
        int px=bx-k,py=by-(k*flap)/(tam>0?tam:1);
        if(px<GX||px>=GX+GW||py<GY||py>=HORIZON) continue;
        graphics_fill_rect(px,py,2,1,cor);
    }
    for(int k=0;k<tam;k++){
        int px=bx+k,py=by-(k*flap)/(tam>0?tam:1);
        if(px<GX||px>=GX+GW||py<GY||py>=HORIZON) continue;
        graphics_fill_rect(px,py,2,1,cor);
    }
    if(bx>=GX&&bx<GX+GW&&by>=GY&&by<HORIZON)
        graphics_fill_rect(bx,by,2,2,cor);
}

static void Render_Ceu(void){
    const Tema* T=&g_tema[pista];
    int ceu_h=HORIZON-GY;
    for(int i=0;i<10;i++){
        int fh=ceu_h/10;
        int fy=GY+i*fh;
        if(i==9) fh=ceu_h-9*(ceu_h/10);
        graphics_fill_rect(GX,fy,GW,fh,Mistura(T->ceu_topo,T->ceu_base,i*100/9));
    }

    switch(g_ceu_tipo){
    case CEU_NUVENS:
        for(int i=0;i<g_n_nuv;i++)
            Draw_Nuvem(GX+(int)g_nuv[i].x,GY+(int)g_nuv[i].y,
                       (int)g_nuv[i].w,0xFCFCFF,0xC4D4E8,g_nuv[i].tipo);
        break;

    case CEU_SOL:
        Draw_Sol(GX+GW*72/100,GY+52,26,0xFFF4C0,0xFFD060,1);
        for(int i=0;i<g_n_nuv;i++){
            uint32_t nc=Mistura(0xFFE8C0,T->ceu_base,35);
            Draw_Nuvem(GX+(int)g_nuv[i].x,GY+(int)g_nuv[i].y,
                       (int)(g_nuv[i].w*0.7f),nc,
                       Mistura(nc,T->ceu_base,45),g_nuv[i].tipo);
        }
        break;

    case CEU_NOITE:
        for(int i=0;i<g_n_est;i++){
            int b=g_est[i].brilho+
                  (int)(msin((float)g_est[i].fase*2.0f*M_PI_F/240.0f)*35.0f);
            if(b<20)b=20; if(b>100)b=100;
            uint32_t ec=Mistura(0x101828,0xFFFFFF,b);
            int px=GX+(int)g_est[i].x, py=GY+(int)g_est[i].y;
            if(px<GX||px>=GX+GW||py<GY||py>=HORIZON) continue;
            int sz=(b>75)?2:1;
            graphics_fill_rect(px,py,sz,sz,ec);
            if(b>88&&px+1<GX+GW&&py+1<HORIZON){
                uint32_t fr=Mistura(ec,0x101828,50);
                graphics_fill_rect(px-1,py,1,1,fr);
                graphics_fill_rect(px+2,py,1,1,fr);
                graphics_fill_rect(px,py-1,1,1,fr);
                graphics_fill_rect(px,py+2,1,1,fr);
            }
        }
        Draw_Lua(GX+GW*78/100,GY+46,20);
        break;

    case CEU_NEVE:
        for(int i=0;i<6&&i<MAX_NUVENS;i++){
            int bx=GX+((i*128+(int)(p_z*0.006f))%(GW+180))-90;
            int by=GY+12+(i*23)%60;
            uint32_t nc=Mistura(0xD8E0EC,T->ceu_topo,25);
            Draw_Nuvem(bx,by,72+(i%3)*18,nc,
                       Mistura(nc,T->ceu_topo,40),i%3);
        }
        break;

    case CEU_ALPINO:
        for(int i=0;i<g_n_nuv;i++)
            Draw_Nuvem(GX+(int)g_nuv[i].x,GY+(int)g_nuv[i].y,
                       (int)g_nuv[i].w,0xF4F8FF,0xBCCCE0,g_nuv[i].tipo);
        for(int i=0;i<g_n_ave;i++)
            Draw_Ave(GX+(int)g_ave[i].x,GY+(int)g_ave[i].y,
                     g_ave[i].tam,0x28303C,g_ave[i].fase);
        break;

    case CEU_POEIRA:
        Draw_Sol(GX+GW*26/100,GY+96,22,0xFFC878,0xE07838,0);
        for(int k=0;k<5;k++){
            int yy=GY+120+k*13;
            if(yy>=HORIZON) break;
            uint32_t pc=Mistura(T->ceu_base,0xD8A060,22+k*6);
            int off=(int)(p_z*0.01f+(float)k*40.0f)%90;
            for(int bx=GX-off;bx<GX+GW;bx+=90){
                int xa=bx,xb=bx+54;
                if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
                if(xb>xa) graphics_fill_rect(xa,yy,xb-xa,3,pc);
            }
        }
        for(int i=0;i<g_n_ave;i++)
            Draw_Ave(GX+(int)g_ave[i].x,GY+(int)g_ave[i].y,
                     g_ave[i].tam,0x40281C,g_ave[i].fase);
        break;

    case CEU_TROPICAL:
        Draw_Sol(GX+GW*80/100,GY+40,20,0xFFFFD8,0xFFE890,1);
        for(int i=0;i<g_n_nuv;i++)
            Draw_Nuvem(GX+(int)g_nuv[i].x,GY+(int)g_nuv[i].y,
                       (int)(g_nuv[i].w*0.85f),0xFFFFFF,0xC0DCEC,
                       g_nuv[i].tipo);
        for(int i=0;i<g_n_ave;i++)
            Draw_Ave(GX+(int)g_ave[i].x,GY+(int)g_ave[i].y,
                     g_ave[i].tam,0xF8F8FF,g_ave[i].fase);
        break;

    case CEU_CHUVA:
        for(int i=0;i<8;i++){
            int bx=GX+((i*104+(int)(p_z*0.010f))%(GW+200))-100;
            int by=GY+6+(i*17)%54;
            uint32_t nc=Mistura(0x38304C,T->ceu_topo,30);
            Draw_Nuvem(bx,by,86+(i%3)*22,nc,Mistura(nc,0x100818,45),i%3);
        }
        if(g_relampago>0){
            uint32_t fc=(g_relampago%2)?0x6058A0:0x8880C8;
            graphics_fill_rect(GX,GY,GW,ceu_h*45/100,
                               Mistura(T->ceu_topo,fc,55));
            int rx=GX+GW*30/100+(tick*7)%200;
            int ry=GY+10;
            for(int k=0;k<7;k++){
                int sy=ry+k*11;
                if(sy>=HORIZON) break;
                int sx=rx+((k%2)?7:-7);
                if(sx>=GX&&sx<GX+GW) graphics_fill_rect(sx,sy,3,11,0xF0F0FF);
                rx=sx;
            }
        }
        break;
    default: break;
    }
}

static void Render_Precipitacao(void){
    if(!Cfg.ceus) return;

    if(g_ceu_tipo==CEU_NEVE){
        for(int i=0;i<g_n_flo;i++){
            int px=GX+(int)g_flo[i].x, py=GY+(int)g_flo[i].y;
            if(px<GX||px>=GX+GW||py<GY||py>=GY+GH) continue;
            int t=g_flo[i].tam;
            uint32_t fc=(g_flo[i].camada==0)?0xC8D8E8:
                        (g_flo[i].camada==1)?0xE8F0F8:0xFFFFFF;
            graphics_fill_rect(px,py,t,t,fc);
            if(t>=3&&px+1<GX+GW&&py+1<GY+GH){
                graphics_fill_rect(px-1,py+1,1,1,fc);
                graphics_fill_rect(px+t,py+1,1,1,fc);
                graphics_fill_rect(px+1,py-1,1,1,fc);
                graphics_fill_rect(px+1,py+t,1,1,fc);
            }
        }
    }
    else if(g_ceu_tipo==CEU_CHUVA){
        for(int i=0;i<g_n_pin;i++){
            int px=GX+(int)g_pin[i].x, py=GY+(int)g_pin[i].y;
            for(int k=0;k<g_pin[i].comp;k++){
                int sx=px-k/3, sy=py+k;
                if(sx<GX||sx>=GX+GW||sy<GY||sy>=GY+GH) continue;
                graphics_fill_rect(sx,sy,1,1,0xA8B8D8);
            }
        }
        for(int k=0;k<10;k++){
            int sx=GX+((tick*13+k*67)%GW);
            int sy=GY+GH-8-(k%4)*3;
            if((tick+k)%7<3) graphics_fill_rect(sx,sy,2,1,0xC0CCE0);
        }
    }
}

/* ============================================================================
   [11] PISTA, CENARIO, RIVAIS
============================================================================ */

static void Add_Trecho(int ini,int fim,float curva,float a0,float a1){
    if(ini<0) ini=0;
    if(fim>N_SEG) fim=N_SEG;
    int span=fim-ini; if(span<1) span=1;
    for(int i=ini;i<fim;i++){
        float t=(float)(i-ini)/(float)span;
        float e=t*t*(3.0f-2.0f*t);
        g_seg[i].curva=curva*e*(1.0f-e)*4.0f;
        g_seg[i].altura=a0+(a1-a0)*e;
    }
}

static void Gerar_Tracado_Mapa(void){
    float ang=0,x=0,y=0;
    float minx=1e9f,maxx=-1e9f,miny=1e9f,maxy=-1e9f;
    g_mapa_n=N_SEG/8;
    for(int k=0;k<g_mapa_n;k++){
        int si=k*8;
        for(int j=0;j<8;j++) ang+=g_seg[si+j].curva*0.010f;
        x+=mcos(ang); y+=msin(ang);
        g_mapa_px[k]=x; g_mapa_py[k]=y;
        if(x<minx)minx=x; if(x>maxx)maxx=x;
        if(y<miny)miny=y; if(y>maxy)maxy=y;
    }
    float sx=maxx-minx; if(sx<1.0f)sx=1.0f;
    float sy=maxy-miny; if(sy<1.0f)sy=1.0f;
    float esc=sx>sy?sx:sy;
    for(int k=0;k<g_mapa_n;k++){
        g_mapa_px[k]=(g_mapa_px[k]-minx)/esc;
        g_mapa_py[k]=(g_mapa_py[k]-miny)/esc;
    }
}

static void Popular_Cenario_Pista(int p){
    for(int i=0;i<N_SEG;i++){
        g_seg[i].prop_tipo=PROP_NENHUM;
        g_seg[i].prop_lado=0;
        g_seg[i].prop_dist=145;
    }
    for(int i=20;i<N_SEG-20;i++){
        float cv=g_seg[i].curva;
        if(fabsf_(cv)>0.24f && (i%7)==0){
            g_seg[i].prop_tipo=(cv>0.0f)?PROP_PLACA_DIR:PROP_PLACA_ESQ;
            g_seg[i].prop_lado=(cv>0.0f)?-1:1;
            g_seg[i].prop_dist=132;
        }
    }
    for(int i=12;i<N_SEG-16;i++){
        if(g_seg[i].prop_tipo!=PROP_NENHUM) continue;
        if(g_seg[i].pit) continue;
        if((i%16)!=0 && (i%23)!=0) continue;

        uint8_t tipo=PROP_NENHUM;
        int8_t lado=(rand_int(2)==0)?-1:1;
        uint8_t dist=(uint8_t)(145+rand_int(75));

        switch(p){
            case 0:
                if((i%64)==0){ tipo=PROP_COQUEIRO; lado=2; dist=155; }
                else if(rand_int(100)<75) tipo=PROP_ARVORE;
                else tipo=PROP_ARBUSTO;
                break;
            case 1:
                tipo=(rand_int(100)<72)?PROP_CACTO:PROP_ARBUSTO; break;
            case 2:
                if((i%32)==0){ tipo=PROP_POSTE; lado=2; dist=134; }
                else tipo=PROP_ARVORE;
                break;
            case 3: tipo=PROP_PINHEIRO; break;
            case 4:
                tipo=(rand_int(100)<55)?PROP_PINHEIRO:PROP_ARVORE; break;
            case 5:
                tipo=(rand_int(100)<65)?PROP_CACTO:PROP_ARBUSTO; break;
            case 6:
                tipo=PROP_COQUEIRO;
                if((i%32)==0) lado=2;
                dist=(uint8_t)(148+rand_int(40));
                break;
            default:
                if((i%32)==0){ tipo=PROP_POSTE; lado=2; dist=134; }
                else tipo=PROP_COQUEIRO;
                break;
        }
        g_seg[i].prop_tipo=tipo;
        g_seg[i].prop_lado=lado;
        g_seg[i].prop_dist=dist;
    }
}

static void Gerar_Pista(int p){
    for(int i=0;i<N_SEG;i++){
        g_seg[i].curva=0; g_seg[i].altura=0;
        g_seg[i].faixa=(i/3)%2; g_seg[i].pit=false;
    }
    int pos=0,trecho=0;
    while(pos<N_SEG-40){
        int len=40+rand_int(90);
        if(pos+len>N_SEG) len=N_SEG-pos;

        float curva=0;
        int tipo=rand_int(100);
        int forca=CFG_CURVA_FORCA+p*CFG_CURVA_PASSO;
        if(forca>90) forca=90;

        if(tipo<32)      curva=0.0f;
        else if(tipo<58) curva=(float)(rand_int(forca)+15)/100.0f;
        else if(tipo<84) curva=-(float)(rand_int(forca)+15)/100.0f;
        else curva=((frand()<0.5f)?1.0f:-1.0f)*
                   (float)(rand_int(forca)+30)/70.0f;

        float a0=g_seg[pos>0?pos-1:0].altura;
        float a1=a0;
        if(rand_int(100)<45){
            a1=a0+(frand()-0.5f)*(1200.0f+p*180.0f);
            if(a1>3000.0f)a1=3000.0f;
            if(a1<-1500.0f)a1=-1500.0f;
        }
        Add_Trecho(pos,pos+len,curva,a0,a1);
        pos+=len; trecho++;
        if(trecho>60) break;
    }
    int cauda=N_SEG-60;
    Add_Trecho(cauda,N_SEG,0.0f,g_seg[cauda>0?cauda-1:0].altura,0.0f);

    for(int k=1;k<=2;k++){
        int base=(N_SEG*k)/3;
        for(int i=base;i<base+14&&i<N_SEG;i++) g_seg[i].pit=true;
    }
    Popular_Cenario_Pista(p);
    Gerar_Tracado_Mapa();
}

/* ---------------------------------------------------------------------------
   GRELHA DE LARGADA — formula original da v3.4
   
   Todos a frente, escada compacta de 4 segmentos. O mais lento fica
   mais longe (seg 38), o SENNA mais perto (seg 6). NAO ALTERAR.
--------------------------------------------------------------------------- */
static void Init_Rivais(int p){
    (void)p;
    static const float faixas[3]={ -0.52f, 0.0f, 0.52f };
    int n=Cfg.rivais;

    for(int i=0;i<MAX_RIVAIS;i++){
        Rival* r=&g_riv[i];
        const RivalCfg* c=&TABELA_RIVAIS[i];

        r->ativo=(i<n);
        r->principal=(c->classe==9);
        r->nivel=c->classe;
        r->vel_teto=U(c->kmh)*Cfg_DifRival();
        r->cor=c->cor;
        s_copy(r->nome,sizeof(r->nome),c->nome);

        r->z=(float)(SEG_LEN*(CFG_GRID_SEG_INI+(n-1-i)*CFG_GRID_SEG_PASSO));
        r->x=faixas[i%3]+((i/3)%2==0?-0.08f:0.08f);
        r->alvo_x=r->x;
        r->vel=0.0f;
        r->volta=1;
        r->think=rand_int(60);
        r->estava_atras=false;
        r->ultra_cool=0;
    }
}

static void Nova_Corrida(int p){
    pista=p;
    Gerar_Pista(p);
    Init_Rivais(p);
    Init_Atmosfera(p);
    Parar_Celebracao();

    p_z=0; p_x=0; p_vel=0;
    p_marcha=1;
    p_nitro=100.0f; p_nitro_on=false;
    p_volta=1; p_posicao=Cfg.rivais+1;
    p_tempo=0; p_volta_tempo=0; p_melhor_volta=0;
    p_ultras=0;
    p_vel_max=VEL_MAX_JOGADOR;

    k_acel=k_freio=k_nitro=false;
    tg_k_esq=tg_k_dir=false;
    steer=0.0f; cruise=false;
    mouse_steer=0; mouse_steer_frames=0;
    derrape_cool=0; derrape_nivel=0;
    gauge_agulha=0.0f;

    corrida_fim=false; esperando=false;
    shake=0; flash=0;
    countdown=0; count_num=0; count_vai_timer=0;
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;

    Gerar_Musica(p);
    aud_iniciado=0;
    Msg(g_tema[p].nome);
}

static void Novo_Jogo(void){
    score=0; corridas_ok=0;
    game_over=false; pausado=false;
    p_manual=false;
    Nova_Corrida(0);
    esperando=true;
    Msg("ESPACO PARA LARGAR");
}

static void Iniciar_Contagem(void){
    countdown=COUNT_FRAMES;
    count_num=3;
    count_vai_timer=0;
    Tocar(S_BIP,2);
}

/* ============================================================================
   [12] UPDATE — UM PASSO POR ITERACAO
============================================================================ */

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* q=&g_parts[i];
        if(q->vida<=0) continue;
        q->x+=q->dx; q->y+=q->dy;
        q->dy+=0.22f; q->dx*=0.97f;
        q->vida--;
    }
}

static float Vel_Teto_Marcha(void){
    switch(p_marcha){
        case 1: return p_vel_max*0.32f;
        case 2: return p_vel_max*0.58f;
        case 3: return p_vel_max*0.82f;
        default:return p_vel_max;
    }
}

static void Update_Derrapagem(void){
    float forca=fabsf_(steer);
    float fv=p_vel/(p_vel_max>0.0f?p_vel_max:1.0f);
    if(forca<0.22f||fv<0.25f){ derrape_nivel=0; return; }

    float indice=forca*(0.45f+fv*0.55f);
    int nivel=(indice>0.68f)?3:(indice>0.40f)?2:1;
    derrape_nivel=nivel;

    if(derrape_cool>0) derrape_cool--;
    else {
        if(nivel>=2&&fv>0.45f){
            int cx=GX+GW/2+(int)(p_x*70.0f);
            int lado=(steer>0.0f)?-1:1;
            Spawn_Fumo((float)(cx+lado*44),(float)(ROAD_BOTTOM-4),
                       nivel==3?3:2);
        }
        derrape_cool=4;
    }
}

static void Update_Game(void){
    tick++;
    Audio_Tick();
    if(msg_timer>0) msg_timer--;
    if(shake>0) shake--;
    if(flash>0) flash--;
    Update_Parts();
    Update_Atmosfera();
    Update_Celebracao();

    {
        float alvo=p_vel/(p_vel_max>0.0f?p_vel_max:1.0f);
        if(alvo>1.20f) alvo=1.20f;
        gauge_agulha+=(alvo-gauge_agulha)*0.18f;
    }

    if(mouse_steer_frames>0) mouse_steer_frames--;
    if(count_vai_timer>0) count_vai_timer--;

    if(game_over||esperando||pausado||corrida_fim){
        derrape_nivel=0;
        return;
    }

    if(countdown>0){
        countdown--;
        derrape_nivel=0;
        if(countdown==0){
            count_num--;
            if(count_num>0){
                countdown=COUNT_FRAMES;
                Tocar(S_BIP,2);
            } else {
                count_vai_timer=40;
                Tocar(S_INICIO,2);
                Msg("LARGOU!");
                cruise=Cfg.cruzeiro?true:false;
            }
        }
        return;
    }

    p_tempo++; p_volta_tempo++;

    int si=((int)(p_z/SEG_LEN))%N_SEG;
    if(si<0) si+=N_SEG;
    float curva_atual=g_seg[si].curva;

    p_nitro_on=k_nitro&&p_nitro>1.0f;
    if(p_nitro_on){
        p_nitro-=(CFG_NITRO_GASTO/100.0f)/Cfg_DifNitro();
        if(p_nitro<0) p_nitro=0;
    } else {
        p_nitro+=CFG_NITRO_RECARGA/100.0f;
        if(p_nitro>100.0f) p_nitro=100.0f;
    }
    bool boost=p_nitro_on;

    float teto=Vel_Teto_Marcha();
    if(boost) teto*=FATOR_NITRO;

    bool acelera=k_acel||cruise;
    if(k_freio){ acelera=false; cruise=false; }

    if(k_freio) p_vel-=0.42f;
    else if(acelera){
        float ganho=0.16f+(boost?0.22f:0.0f);
        float folga=(teto-p_vel)/teto;
        if(folga<0.15f) folga=0.15f;
        p_vel+=ganho*folga*2.2f;
    } else p_vel-=0.055f;

    if(p_vel>teto) p_vel-=(p_vel-teto)*0.12f;
    if(p_vel<0) p_vel=0;

    if(!p_manual){
        float frac=p_vel/p_vel_max;
        int nova=1;
        if(frac>0.80f) nova=4;
        else if(frac>0.56f) nova=3;
        else if(frac>0.30f) nova=2;
        if(nova!=p_marcha){ p_marcha=nova; Tocar(S_MARCHA,0); }
    }

    float alvo_steer=0.0f;
    if(tg_k_esq) alvo_steer-=1.0f;
    if(tg_k_dir) alvo_steer+=1.0f;
    if(alvo_steer==0.0f&&mouse_steer_frames>0)
        alvo_steer=(float)mouse_steer;

    {
        float dif=alvo_steer-steer;
        float adif=fabsf_(dif);
        if(adif>0.001f){
            float passo=adif*STEER_PROP;
            if(passo<STEER_MIN) passo=STEER_MIN;
            if(passo>STEER_MAX) passo=STEER_MAX;
            if(alvo_steer==0.0f) passo*=STEER_RELEASE;
            if(passo>adif) passo=adif;
            steer+=(dif>0.0f)?passo:-passo;
        } else steer=alvo_steer;
    }
    if(steer>1.0f) steer=1.0f;
    if(steer<-1.0f) steer=-1.0f;

    Update_Derrapagem();

    p_x+=steer*PASSO_VOLANTE;
    p_x-=curva_atual*p_vel*0.0009f;

    bool na_grama=(p_x<-1.0f||p_x>1.0f);
    if(na_grama){
        float penal=0.955f;
        penal=1.0f-(1.0f-penal)*Cfg_DifGrama();
        p_vel*=penal;
        float lim=p_vel_max*0.35f/Cfg_DifGrama();
        if(p_vel>lim) p_vel=lim;
        if(tick%8==0){
            Tocar(S_SAIDA,0);
            shake=3;
            Spawn_Parts(GX+GW/2+(p_x>0?90:-90),ROAD_BOTTOM-20,
                        g_tema[pista].grama_a,3);
        }
        if(p_x<-1.5f)p_x=-1.5f;
        if(p_x> 1.5f)p_x= 1.5f;
    }

    float passo_z=Cfg_PassoZ();
    p_z+=p_vel*(float)SEG_LEN*passo_z;
    float comp=(float)(N_SEG*SEG_LEN);

    if(p_z>=comp*(float)p_volta){
        if(p_melhor_volta==0||p_volta_tempo<p_melhor_volta)
            p_melhor_volta=p_volta_tempo;
        p_volta_tempo=0;
        p_volta++;
        if(p_volta>Cfg.voltas){
            corrida_fim=true;
            derrape_nivel=0;
            int bonus=1200-p_tempo/6;
            if(bonus<200) bonus=200;
            bonus+=(Cfg.rivais+2-p_posicao)*400;
            bonus+=p_ultras*25;
            score+=bonus;
            corridas_ok++;
            Tocar(S_FIM,2);
            if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }

            bool venceu=(p_posicao<=2);
            bool ultima=(pista>=N_PISTAS-1);
            if(venceu){
                Iniciar_Celebracao(ultima);
                Msg(ultima?"CAMPEAO MUNDIAL!":"VITORIA! PODIO GARANTIDO");
            } else Msg("CORRIDA CONCLUIDA!");
        } else {
            Tocar(S_VOLTA,1);
            char m[48];
            s_copy(m,sizeof(m),"VOLTA ");
            num_cat(m,sizeof(m),p_volta);
            s_cat(m,sizeof(m),"/");
            num_cat(m,sizeof(m),Cfg.voltas);
            Msg(m);
        }
    }

    if(g_seg[si].pit&&p_nitro<100.0f){
        p_nitro+=CFG_NITRO_PIT/100.0f;
        if(p_nitro>100.0f) p_nitro=100.0f;
        if(tick%12==0) Tocar(S_PIT,0);
    }

    for(int i=0;i<MAX_RIVAIS;i++){
        if(!g_riv[i].ativo) continue;
        Rival* r=&g_riv[i];
        r->think++;
        if(r->ultra_cool>0) r->ultra_cool--;

        int ri=((int)(r->z/SEG_LEN))%N_SEG;
        if(ri<0) ri+=N_SEG;
        float cv=g_seg[ri].curva;

        {
            int intervalo=r->principal?70:(r->nivel>0?55:45);
            float amplitude=r->principal?1.0f:(r->nivel>0?1.2f:1.4f);
            if(r->think>intervalo){
                r->think=0;
                r->alvo_x=(frand()-0.5f)*amplitude;
            }
        }
        float dif=r->alvo_x-r->x;
        if(dif>0.02f) r->x+=0.02f;
        else if(dif<-0.02f) r->x-=0.02f;
        r->x-=cv*r->vel*0.0012f;
        if(r->x<-1.05f)r->x=-1.05f;
        if(r->x> 1.05f)r->x= 1.05f;

        float gap=(r->z-p_z)/comp;
        float rb=1.0f;
        if(r->principal){
            if(gap<-0.06f) rb=1.06f;
            else if(gap>0.08f) rb=0.96f;
        } else if(r->nivel==0){
            if(gap<-0.12f) rb=1.06f;
            else if(gap>0.10f) rb=0.92f;
        } else {
            if(gap<-0.10f) rb=1.04f;
            else if(gap>0.10f) rb=0.94f;
        }

        float teto_r=r->vel_teto*rb;
        {
            float ac=r->principal?0.19f:(r->nivel>0?0.18f:0.17f);
            if(r->vel<teto_r){
                float folga=(teto_r-r->vel)/teto_r;
                if(folga<0.15f) folga=0.15f;
                r->vel+=ac*folga*2.2f;
            } else r->vel-=(r->vel-teto_r)*0.12f;
        }

        float v=r->vel*(0.97f+0.05f*msin((float)tick*0.02f+(float)i));
        if(v<0) v=0;
        r->z+=v*(float)SEG_LEN*passo_z;
        if(r->z>=comp*(float)r->volta) r->volta++;

        for(int j=i+1;j<MAX_RIVAIS;j++){
            if(!g_riv[j].ativo) continue;
            if(fabsf_(g_riv[j].z-r->z)<SEG_LEN*0.9f){
                float rdx=g_riv[j].x-r->x;
                if(fabsf_(rdx)<0.28f){
                    float e=(rdx>=0.0f)?0.025f:-0.025f;
                    r->x-=e; g_riv[j].x+=e;
                }
            }
        }

        if(fabsf_(r->z-p_z)<SEG_LEN*1.1f){
            float dx=r->x-p_x;
            if(fabsf_(dx)<0.30f){
                p_x-=(dx>0?0.10f:-0.10f);
                p_vel*=0.92f;
                r->vel*=0.94f;
                r->x+=(dx>0?0.06f:-0.06f);
                if(tick%6==0){
                    Tocar(S_COLISAO,1);
                    shake=5; flash=4;
                    Spawn_Parts(GX+GW/2,ROAD_BOTTOM-40,0xFFC040,5);
                }
            }
        }

        bool atras=(r->z<p_z);
        if(atras&&!r->estava_atras&&r->ultra_cool<=0){
            score+=r->principal?300:(100+r->nivel*40);
            p_ultras++;
            r->ultra_cool=180;
            Tocar(S_ULTRA,1);
            char m[48];
            s_copy(m,sizeof(m),r->principal?"PASSOU O ":"PASSOU ");
            s_cat(m,sizeof(m),r->nome);
            if(r->principal) s_cat(m,sizeof(m),"!");
            Msg(m);
        }
        r->estava_atras=atras;
    }

    int frente=0;
    for(int i=0;i<MAX_RIVAIS;i++)
        if(g_riv[i].ativo&&g_riv[i].z>p_z) frente++;
    p_posicao=frente+1;
}

/* ============================================================================
   [13] OBJETOS DE CENARIO
============================================================================ */

static void Draw_Prop(int cx,int cy,int road_w,uint8_t tipo,int lado){
    if(tipo==PROP_NENHUM) return;
    if(cy<=HORIZON||cy>=GY+GH+40) return;

    #define PSET(x,y,w,h,c) do{ \
        int _x=(x),_y=(y),_w=(w),_h=(h); \
        if(_w<1)_w=1; if(_h<1)_h=1; \
        if(_x<GX){_w-=(GX-_x);_x=GX;} \
        if(_y<GY){_h-=(GY-_y);_y=GY;} \
        if(_x+_w>GX+GW)_w=(GX+GW)-_x; \
        if(_y+_h>GY+GH)_h=(GY+GH)-_y; \
        if(_w>0&&_h>0) graphics_fill_rect(_x,_y,_w,_h,(c)); \
    }while(0)

    if(tipo==PROP_PLACA_ESQ||tipo==PROP_PLACA_DIR){
        int w=road_w*11/100;
        if(w<5) return;
        if(w>46) w=46;
        int h=w*85/100; if(h<4)h=4;
        int post=h*55/100; if(post<2)post=2;
        int bx=cx-w/2, by=cy-post-h;

        PSET(cx-w/2,cy-1,w,2,0x102010);
        int pw=w/6; if(pw<2)pw=2;
        PSET(cx-pw/2,cy-post,pw,post,0xC8D0DC);
        PSET(bx,by,w,h,0xF8F8FF);
        if(w>=8&&h>=6){
            PSET(bx+1,by+1,w-2,h-2,0x183888);
            int dir=(tipo==PROP_PLACA_DIR)?1:-1;
            int rows=h-4; if(rows<3)rows=3;
            int mid=rows/2;
            int cw=(w-4)/2; if(cw<2)cw=2;
            for(int r=0;r<rows;r++){
                int d=(r<=mid)?r:(rows-1-r);
                int off=(dir>0)?(d-mid/2):(mid/2-d);
                int sx=bx+2+(w-4-cw)/2+off;
                PSET(sx,by+2+r,cw,1,0xE82820);
                if(cw>=4) PSET(sx+(dir>0?-1:cw),by+2+r,1,1,0xFFFFFF);
            }
        }
    }
    else if(tipo==PROP_ARVORE){
        int h=road_w*42/100;
        if(h<8) return;
        if(h>175)h=175;
        int w=h*68/100; if(w<6)w=6;
        int th=h*36/100;
        int tw=w*18/100; if(tw<2)tw=2;
        int ch=h-th;

        PSET(cx-w*45/100,cy-2,w*90/100,3,0x103818);
        PSET(cx-tw/2,cy-th,tw,th,0x584030);
        if(tw>=3) PSET(cx-tw/2,cy-th,tw/2,th,0x785844);

        int top=cy-h;
        for(int row=0;row<ch;row++){
            int dc=row-ch/2;
            int ad=dc<0?-dc:dc;
            int hr=ch/2; if(hr<1)hr=1;
            int pct=100-(ad*ad*82)/(hr*hr);
            if(pct<28)pct=28;
            int rw=w*pct/100; if(rw<3)rw=3;
            uint32_t cf=(row<ch/3)?0x3C9848:(row<ch*2/3)?0x287834:0x1C5824;
            PSET(cx-rw/2,top+row,rw,1,cf);
            if(rw>=8&&row<ch*2/3) PSET(cx-rw/2+1,top+row,rw/3,1,0x54B45C);
        }
    }
    else if(tipo==PROP_COQUEIRO){
        int h=road_w*48/100;
        if(h<9) return;
        if(h>195)h=195;
        int w=h*65/100; if(w<6)w=6;

        PSET(cx-w*35/100,cy-2,w*70/100,3,0x103818);
        int lean=(lado<0)?(w/5):-(w/5);
        int tw=w/11; if(tw<2)tw=2;
        int th=h*76/100;
        for(int s=0;s<8;s++){
            int sy=cy-(th*(s+1))/8;
            int sh=(th/8)+1;
            int sx=cx+(lean*s)/8-tw/2;
            PSET(sx,sy,tw,sh,(s%2==0)?0x6E5640:0x886C52);
        }
        int tx=cx+lean, ty=cy-th;
        PSET(tx-tw,ty-2,tw*2,4,0x483820);
        int fw=w/2; if(fw<3)fw=3;
        int fh=h*26/100; if(fh<3)fh=3;
        for(int f=0;f<fh;f++){
            int dy=f-fh/3;
            int span=fw-(f*fw)/(fh+2);
            if(span<2)span=2;
            uint32_t fc=(f<fh/2)?0x389840:0x206828;
            PSET(tx-span-f/2,ty+dy,span,2,fc);
            PSET(tx+f/2,ty+dy,span,2,fc);
        }
        PSET(tx-fw/3,ty-fh/2,fw*2/3,fh/2,0x4CB050);
    }
    else if(tipo==PROP_CACTO){
        int h=road_w*32/100;
        if(h<7) return;
        if(h>135)h=135;
        int w=h*58/100; if(w<5)w=5;
        int sw=w*28/100; if(sw<2)sw=2;

        PSET(cx-w*40/100,cy-2,w*80/100,2,0x281C10);
        PSET(cx-sw/2,cy-h+1,sw,h-1,0x287838);
        if(sw>=4) PSET(cx-sw/2+1,cy-h+1,sw/3,h-2,0x44A054);
        if(w>=8){
            int aw=sw*75/100; if(aw<2)aw=2;
            int ly=cy-h*58/100;
            int lh=h*26/100; if(lh<2)lh=2;
            PSET(cx-w/2,ly+lh-aw,w/2,aw,0x287838);
            PSET(cx-w/2,ly,aw,lh,0x348C44);
            int ry=cy-h*68/100;
            int rh=h*30/100; if(rh<2)rh=2;
            PSET(cx,ry+rh-aw,w/2,aw,0x287838);
            PSET(cx+w/2-aw,ry,aw,rh,0x20642C);
        }
    }
    else if(tipo==PROP_ARBUSTO){
        int h=road_w*13/100;
        if(h<4) return;
        if(h>52)h=52;
        int w=h*135/100;
        PSET(cx-w/2,cy-1,w,2,0x102810);
        PSET(cx-w*40/100,cy-h,w*80/100,h*40/100,0x388840);
        PSET(cx-w/2,cy-h*65/100,w,h*65/100,0x24642C);
    }
    else if(tipo==PROP_PINHEIRO){
        int h=road_w*42/100;
        if(h<8) return;
        if(h>170)h=170;
        int w=h*62/100; if(w<6)w=6;
        int th=h*22/100; if(th<2)th=2;
        int tw=w*18/100; if(tw<2)tw=2;
        int ch=h-th;

        PSET(cx-w*40/100,cy-2,w*80/100,2,0x304050);
        PSET(cx-tw/2,cy-th,tw,th,0x503828);
        for(int r=0;r<ch;r++){
            int rw=2+(w*r)/(ch>1?ch:1);
            uint32_t pc=(pista==3&&(r%6)<2)?0xE8F4FF:
                        ((r%4)==0?0x1C5830:0x287440);
            PSET(cx-rw/2,cy-h+r,rw,1,pc);
        }
    }
    else if(tipo==PROP_POSTE){
        int h=road_w*44/100;
        if(h<8) return;
        if(h>180)h=180;
        int pw=road_w/45; if(pw<2)pw=2;
        int aw=road_w*10/100; if(aw<4)aw=4;
        PSET(cx-pw/2,cy-h,pw,h,0x708098);
        int dir=(lado<0)?1:-1;
        int lx=(dir>0)?cx:(cx-aw);
        PSET(lx,cy-h,aw,pw,0x90A0B8);
        int lamp=(dir>0)?(cx+aw-4):(cx-aw);
        PSET(lamp,cy-h+pw,5,3,0xFFE880);
        if(pista==2||pista==7){
            PSET(lamp-2,cy-h+pw-1,9,5,0x605830);
            PSET(lamp,cy-h+pw,5,3,0xFFE880);
        }
    }
    #undef PSET
}

/* ============================================================================
   [14] VELOCIMETRO
============================================================================ */

static void Draw_Velocimetro_Analogico(int cx,int cy,int raio){
    const float A0=M_PI_F*0.833f;
    const float A1=M_PI_F*2.167f;
    const float SW=A1-A0;
    uint32_t cor_j=Cfg_CorJogador();

    for(int yy=-raio-4;yy<=raio+4;yy++){
        int dy=yy<0?-yy:yy;
        int rr=raio+4;
        if(dy>rr) continue;
        int t=dy*100/rr;
        int hw=rr-(t*t*rr)/10000;
        if(hw<1) continue;
        int py=cy+yy;
        if(py<GY||py>=GY+GH) continue;
        int xa=cx-hw,xb=cx+hw;
        if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
        if(xb>xa) graphics_fill_rect(xa,py,xb-xa,1,0x0A1018);
    }
    for(int k=0;k<360;k+=3){
        float a=(float)k*M_PI_F/180.0f;
        int px=cx+(int)(mcos(a)*(float)raio);
        int py=cy+(int)(msin(a)*(float)raio);
        if(px<GX||px>=GX+GW||py<GY||py>=GY+GH) continue;
        graphics_fill_rect(px,py,2,2,0x405878);
    }
    if(p_nitro_on){
        float af=A0+SW*fminf_(gauge_agulha,1.0f);
        for(float a=A0;a<af;a+=0.035f){
            int px=cx+(int)(mcos(a)*(float)(raio+3));
            int py=cy+(int)(msin(a)*(float)(raio+3));
            if(px<GX||px>=GX+GW||py<GY||py>=GY+GH) continue;
            graphics_fill_rect(px,py,2,2,0x60D8FF);
        }
    }
    int kmh_max=600;
    for(int v=0;v<=kmh_max;v+=100){
        float a=A0+SW*((float)v/(float)kmh_max);
        uint32_t mc=(v>=KMH_ALERTA)?0xFF5030:0x8090A0;
        int r0=raio-8,r1=raio-2;
        int x0=cx+(int)(mcos(a)*(float)r0), y0=cy+(int)(msin(a)*(float)r0);
        int x1=cx+(int)(mcos(a)*(float)r1), y1=cy+(int)(msin(a)*(float)r1);
        if(x0>=GX&&x0<GX+GW&&y0>=GY&&y0<GY+GH)
            LinhaGrossa(x0,y0,x1,y1,2,mc);
    }
    for(int v=50;v<kmh_max;v+=100){
        float a=A0+SW*((float)v/(float)kmh_max);
        int r0=raio-5,r1=raio-2;
        int x0=cx+(int)(mcos(a)*(float)r0), y0=cy+(int)(msin(a)*(float)r0);
        int x1=cx+(int)(mcos(a)*(float)r1), y1=cy+(int)(msin(a)*(float)r1);
        if(x0>=GX&&x0<GX+GW&&y0>=GY&&y0<GY+GH)
            LinhaGrossa(x0,y0,x1,y1,1,0x506070);
    }
    {
        int kmh=(int)(p_vel*KMH_POR_UNID);
        float frac=(float)kmh/(float)kmh_max;
        if(frac>1.0f) frac=1.0f;
        float a=A0+SW*frac;
        int rp=raio-11;
        int x1=cx+(int)(mcos(a)*(float)rp);
        int y1=cy+(int)(msin(a)*(float)rp);
        uint32_t ac=p_nitro_on?0x80E0FF:(kmh>KMH_ALERTA?0xFF6030:0xF0F0F8);
        if(x1>=GX&&x1<GX+GW&&y1>=GY&&y1<GY+GH){
            LinhaGrossa(cx,cy,x1,y1,2,ac);
            graphics_fill_rect(x1-1,y1-1,3,3,0xFFFFFF);
        }
    }
    graphics_fill_rect(cx-3,cy-3,7,7,0x304050);
    graphics_fill_rect(cx-2,cy-2,5,5,cor_j);

    {
        char b[16];
        int kmh=(int)(p_vel*KMH_POR_UNID);
        b[0]='\0'; num_cat(b,sizeof(b),kmh);
        int tw=(int)strlen(b)*8;
        int tx=cx-tw/2, ty=cy+raio/2;
        if(ty+8<GY+GH&&tx>=GX&&tx+tw<GX+GW)
            sys_draw_string(tx,ty,b,p_nitro_on?0x80E0FF:0xFFFFFF,1);
        if(ty+18<GY+GH&&cx-12>=GX)
            sys_draw_string(cx-12,ty+10,"km/h",0x7090B0,1);
    }
}

static void Draw_Velocimetro_Digital(void){
    char b[32];
    int kmh=(int)(p_vel*KMH_POR_UNID);
    b[0]='\0'; num_cat(b,sizeof(b),kmh);
    int tw=(int)strlen(b)*16;
    int bx=GX+GW-tw-24, by=GY+GH-46;
    graphics_fill_rect(bx-8,by-6,tw+40,34,0x0A1018);
    Borda(bx-8,by-6,tw+40,34,0x405878);
    sys_draw_string(bx,by,b,p_nitro_on?0x80E0FF:0xFFFFFF,2);
    sys_draw_string(bx+tw+4,by+14,"kmh",0x7090B0,1);
}

/* ============================================================================
   [15] MINI-MAPA, PAINEL, CONTAGEM
============================================================================ */

static void Render_MiniMapa(void){
    graphics_fill_rect(MAPA_X-2,MAPA_Y-2,MAPA_W+4,MAPA_H+4,0x0A1018);
    Borda(MAPA_X-2,MAPA_Y-2,MAPA_W+4,MAPA_H+4,0x405878);
    if(g_mapa_n<2) return;

    int uw=MAPA_W-10, uh=MAPA_H-10;
    int ax=0,ay=0;
    for(int k=0;k<g_mapa_n;k++){
        int bx=MAPA_X+5+(int)(g_mapa_px[k]*(float)uw);
        int by=MAPA_Y+5+(int)(g_mapa_py[k]*(float)uh);
        if(k>0){
            int dx=bx-ax,dy=by-ay;
            int passos=(int)(fabsf_((float)dx)>fabsf_((float)dy)?
                             fabsf_((float)dx):fabsf_((float)dy));
            if(passos<1)passos=1;
            if(passos>60)passos=60;
            for(int s=0;s<=passos;s++)
                graphics_fill_rect(ax+dx*s/passos,ay+dy*s/passos,2,2,0x384860);
        }
        ax=bx; ay=by;
    }
    graphics_fill_rect(MAPA_X+5+(int)(g_mapa_px[0]*(float)uw)-1,
                       MAPA_Y+5+(int)(g_mapa_py[0]*(float)uh)-1,4,4,0xFFFFFF);

    float comp=(float)(N_SEG*SEG_LEN);
    for(int i=0;i<MAX_RIVAIS;i++){
        if(!g_riv[i].ativo) continue;
        float frac=g_riv[i].z/comp;
        frac-=(float)(int)frac;
        int k=(int)(frac*(float)g_mapa_n);
        if(k<0)k=0; if(k>=g_mapa_n)k=g_mapa_n-1;
        int bx=MAPA_X+5+(int)(g_mapa_px[k]*(float)uw);
        int by=MAPA_Y+5+(int)(g_mapa_py[k]*(float)uh);
        if(g_riv[i].principal){
            graphics_fill_rect(bx-3,by-3,7,7,g_riv[i].cor);
            Borda(bx-4,by-4,9,9,0xFFFFFF);
        } else graphics_fill_rect(bx-2,by-2,5,5,g_riv[i].cor);
    }
    {
        float frac=p_z/comp;
        frac-=(float)(int)frac;
        int k=(int)(frac*(float)g_mapa_n);
        if(k<0)k=0; if(k>=g_mapa_n)k=g_mapa_n-1;
        int bx=MAPA_X+5+(int)(g_mapa_px[k]*(float)uw);
        int by=MAPA_Y+5+(int)(g_mapa_py[k]*(float)uh);
        graphics_fill_rect(bx-3,by-3,7,7,Cfg_CorJogador());
        Borda(bx-4,by-4,9,9,0xFFFFFF);
        if(p_nitro_on) Borda(bx-5,by-5,11,11,0x80E0FF);
    }
}

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];
    uint32_t cor_j=Cfg_CorJogador();

    sys_draw_string(PX+12,y,"TOP GEAR",0xFF9030,1); y+=13;
    sys_draw_string(PX+12,y,g_mus_tema[mus_tema>=0?mus_tema:0].nome,0x607090,1);
    graphics_fill_rect(PX+PW-34,y-1,22,10,cor_j);
    Borda(PX+PW-35,y-2,24,12,0x506878);
    y+=18;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"PISTA",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),pista+1);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),N_PISTAS);
    s_cat(b,sizeof(b),"  "); s_cat(b,sizeof(b),g_tema[pista].nome);
    sys_draw_string(PX+12,y,b,0x40D0FF,1); y+=16;

    sys_draw_string(PX+12,y,"POS",0x8090A0,1);
    sys_draw_string(PX+90,y,"VOLTA",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),p_posicao);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),Cfg.rivais+1);
    sys_draw_string(PX+12,y,b,p_posicao==1?0xFFD700:0xFFFFFF,1);
    b[0]='\0'; num_cat(b,sizeof(b),p_volta>Cfg.voltas?Cfg.voltas:p_volta);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),Cfg.voltas);
    sys_draw_string(PX+90,y,b,0x50D060,1); y+=16;

    int kmh=(int)(p_vel*KMH_POR_UNID);
    sys_draw_string(PX+12,y,"VELOCIDADE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),kmh); s_cat(b,sizeof(b)," km/h");
    sys_draw_string(PX+12,y,b,p_nitro_on?0x80E0FF:0xFFFFFF,1); y+=12;
    graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
    {
        int w=(int)((PW-24)*fminf_(p_vel/p_vel_max,1.0f));
        uint32_t c=p_nitro_on?0x40C0FF:(kmh>KMH_ALERTA?0xFF6030:0x50D060);
        graphics_fill_rect(PX+12,y,w,6,c);
    }
    y+=14;

    sys_draw_string(PX+12,y,"NITRO",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
    graphics_fill_rect(PX+12,y,(int)((PW-24)*p_nitro/100.0f),6,
                       p_nitro_on?0x80E0FF:0x3080C0);
    y+=14;

    b[0]='\0'; s_copy(b,sizeof(b),"M"); num_cat(b,sizeof(b),p_marcha);
    s_cat(b,sizeof(b),p_manual?" MAN":" AUTO");
    sys_draw_string(PX+12,y,b,0xE0C040,1);
    if(k_freio)     sys_draw_string(PX+100,y,"FREIO",0xE04030,1);
    else if(k_acel) sys_draw_string(PX+100,y,"ACEL",0x50D060,1);
    else if(cruise) sys_draw_string(PX+100,y,"CRUZEIRO",0x40A060,1);
    else            sys_draw_string(PX+100,y,"PARADO",0x708090,1);
    y+=16;

    b[0]='\0'; num_cat(b,sizeof(b),p_tempo/60); s_cat(b,sizeof(b),"s");
    sys_draw_string(PX+12,y,b,0xC0C0C0,1);
    b[0]='\0'; s_copy(b,sizeof(b),"ULTRA "); num_cat(b,sizeof(b),p_ultras);
    sys_draw_string(PX+80,y,b,0xFF8000,1);
    y+=14;

    sys_draw_string(PX+12,y,"VOLANTE",0x8090A0,1);
    {
        int bx=PX+80,bw=PW-94;
        graphics_fill_rect(bx,y+2,bw,5,0x203040);
        int meio=bx+bw/2;
        graphics_fill_rect(meio,y,1,9,0x506070);
        int off=(int)(steer*(float)(bw/2));
        int px2=off<0?meio+off:meio;
        int wl=off<0?-off:off; if(wl<1)wl=1;
        uint32_t sc=(derrape_nivel==3)?0xFF5030:
                    (derrape_nivel==2)?0xFFA030:
                    (derrape_nivel==1)?0xE0C060:0x40C0E0;
        graphics_fill_rect(px2,y+2,wl,5,sc);
    }
    y+=16;

    if(derrape_nivel>0){
        const char* dn=(derrape_nivel==3)?"DERRAPE FORTE":
                       (derrape_nivel==2)?"DERRAPANDO":"CHIADO LEVE";
        uint32_t dc=(derrape_nivel==3)?0xFF5030:
                    (derrape_nivel==2)?0xFFA030:0xE0C060;
        sys_draw_string(PX+12,y,dn,dc,1);
    }
    y+=13;

    sys_draw_string(PX+12,MAPA_Y-16,"CIRCUITO",0x8090A0,1);
    Render_MiniMapa();

    y=MAPA_Y+MAPA_H+12;
    sys_draw_string(PX+12,y,"CLASSIFICACAO",0x8090A0,1); y+=13;

    int ord[MAX_RIVAIS+1];
    float zz[MAX_RIVAIS+1];
    int cnt=0;
    for(int i=0;i<MAX_RIVAIS;i++){
        if(!g_riv[i].ativo) continue;
        ord[cnt]=i; zz[cnt]=g_riv[i].z; cnt++;
    }
    ord[cnt]=-1; zz[cnt]=p_z; cnt++;

    for(int a=0;a<cnt;a++)
        for(int bb=a+1;bb<cnt;bb++)
            if(zz[bb]>zz[a]){
                float tz=zz[a];zz[a]=zz[bb];zz[bb]=tz;
                int ti=ord[a];ord[a]=ord[bb];ord[bb]=ti;
            }

    int meu=0;
    for(int k=0;k<cnt;k++) if(ord[k]<0){ meu=k; break; }

    int ini=0;
    if(cnt>CLASSIF_LINHAS){
        ini=meu-CLASSIF_LINHAS/2;
        if(ini<0)ini=0;
        if(ini+CLASSIF_LINHAS>cnt) ini=cnt-CLASSIF_LINHAS;
    }
    int fim=ini+CLASSIF_LINHAS;
    if(fim>cnt)fim=cnt;

    if(ini>0){
        b[0]='\0'; s_copy(b,sizeof(b),"... +"); num_cat(b,sizeof(b),ini);
        sys_draw_string(PX+12,y,b,0x506070,1); y+=10;
    }
    for(int k=ini;k<fim;k++){
        int id=ord[k];
        bool eu=(id<0);
        bool prin=(!eu&&g_riv[id].principal);
        uint32_t cor=eu?cor_j:g_riv[id].cor;

        graphics_fill_rect(PX+12,y+1,7,7,cor);
        if(eu)   Borda(PX+11,y,9,9,0xFFFFFF);
        if(prin) Borda(PX+11,y,9,9,0xFFD020);

        b[0]='\0'; num_cat(b,sizeof(b),k+1); s_cat(b,sizeof(b)," ");
        s_cat(b,sizeof(b),eu?"VOCE":g_riv[id].nome);
        sys_draw_string(PX+24,y,b,eu?0xFFFFFF:(prin?0xFFD020:0x90A0B0),1);

        float dm=(zz[0]-zz[k])*0.06f;
        b[0]='\0';
        if(k==0) s_copy(b,sizeof(b),"LIDER");
        else { s_copy(b,sizeof(b),"-"); num_cat(b,sizeof(b),(int)dm);
               s_cat(b,sizeof(b),"m"); }
        sys_draw_string(PX+110,y,b,k==0?0xFFD700:0x708090,1);

        if(eu&&p_nitro_on) sys_draw_string(PX+PW-22,y,"N",0x80E0FF,1);
        else if(prin)      sys_draw_string(PX+PW-22,y,"S",0xFFD020,1);
        y+=11;
    }
    if(fim<cnt){
        b[0]='\0'; s_copy(b,sizeof(b),"... +"); num_cat(b,sizeof(b),cnt-fim);
        sys_draw_string(PX+12,y,b,0x506070,1); y+=10;
    }

    y+=6;
    sys_draw_string(PX+12,y,"W acel  S freio  A/D virar",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESP nitro  Q/E marcha  T auto",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC pause  M som  R reset",0x607080,1); y+=14;
    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
}

static void Render_Countdown(void){
    int cx=GX+GW/2, cy=GY+GH/2-30;

    if(countdown>0&&count_num>0){
        int fase=COUNT_FRAMES-countdown;
        int escala=(fase<8)?4:3;
        int bw=150,bh=110;
        graphics_fill_rect(cx-bw/2,cy-bh/2,bw,bh,0x08101C);
        Borda(cx-bw/2,cy-bh/2,bw,bh,0xFF9030);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x604018);

        for(int k=0;k<3;k++){
            int lx=cx-34+k*34, ly=cy-bh/2+12;
            bool on=(k>=count_num-1);
            graphics_fill_rect(lx-7,ly-7,14,14,on?0xFF3020:0x301818);
            Borda(lx-8,ly-8,16,16,0x402020);
        }
        char nb[8]; nb[0]='\0'; num_cat(nb,sizeof(nb),count_num);
        int tw=(int)strlen(nb)*8*escala;
        int th=8*escala;
        sys_draw_string(cx-tw/2,cy-th/2+14,nb,
                        (count_num==1)?0xFFE040:0xFFFFFF,escala);
        sys_draw_string(cx-52,cy+bh/2-18,"PREPARADO...",0x8090A0,1);
    }
    else if(count_vai_timer>0){
        int bw=190,bh=76;
        graphics_fill_rect(cx-bw/2,cy-bh/2,bw,bh,0x083010);
        Borda(cx-bw/2,cy-bh/2,bw,bh,0x40E060);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x208030);
        sys_draw_string(cx-64,cy-16,"VAI!",0x60FF80,4);
    }
}

/* ============================================================================
   [16] RENDER DO CENARIO
   
   Primeira metade do desenho: ceu, montanhas, chao, projecao da pista,
   faixas, preenchimento ate a base, objetos laterais e rivais.
   
   NAO desenha o jogador nem o painel — isso e do Render_Game().
   O menu chama esta funcao para ter a pista sem os relatorios.
============================================================================ */

static void Render_Cenario(void){
    const Tema* T=&g_tema[pista];
    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.8f);
        sy=(int)((frand()-0.5f)*(float)shake*0.8f);
    }

    Render_Ceu();

    /* --- MONTANHAS --- */
    {
        float off=p_x*40.0f+p_z*0.004f;
        for(int k=0;k<7;k++){
            int bx=GX+(int)((float)k*110.0f-off*0.5f);
            while(bx<GX-140) bx+=770;
            while(bx>GX+GW+140) bx-=770;
            int alt=40+(k*37)%50;
            uint32_t mc=Shade(T->montanha,(k%2)?0:-18);
            for(int t=0;t<alt;t++){
                int w=(t+1)*2;
                int yy=HORIZON-alt+t;
                if(yy<GY||yy>=HORIZON) continue;
                int xx=bx-w/2;
                if(xx+w<GX||xx>GX+GW) continue;
                if(xx<GX){ w-=(GX-xx); xx=GX; }
                if(xx+w>GX+GW) w=GX+GW-xx;
                if(w>0) graphics_fill_rect(xx,yy,w,1,mc);
            }
            if((pista==3||pista==4)&&alt>30){
                int topo=HORIZON-alt;
                for(int t=0;t<8&&t<alt;t++){
                    int w=(t+1)*2;
                    int yy=topo+t;
                    if(yy<GY||yy>=HORIZON) continue;
                    int xx=bx-w/2;
                    if(xx<GX)xx=GX;
                    if(xx+w>GX+GW)w=GX+GW-xx;
                    if(w>0) graphics_fill_rect(xx,yy,w,1,0xF0F8FF);
                }
            }
        }
        if(pista==4||pista==5){
            uint32_t nc=Mistura(T->montanha,T->ceu_base,45);
            for(int k=0;k<3;k++){
                int yy=HORIZON-14-k*9;
                if(yy<GY) continue;
                int off2=(int)(p_z*0.008f+(float)k*30.0f)%70;
                for(int bx=GX-off2;bx<GX+GW;bx+=70){
                    int xa=bx,xb=bx+44;
                    if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
                    if(xb>xa) graphics_fill_rect(xa,yy,xb-xa,3,nc);
                }
            }
        }
    }

    /* --- CHAO --- */
    int chao_h=(GY+GH)-HORIZON;
    for(int i=0;i<8;i++){
        int fh=chao_h/8;
        int fy=HORIZON+i*fh;
        if(i==7) fh=chao_h-7*(chao_h/8);
        graphics_fill_rect(GX,fy,GW,fh,Mistura(T->grama_a,T->grama_b,i*100/7));
    }

    int base_seg=(int)(p_z/SEG_LEN);
    float base_frac=(p_z-(float)base_seg*SEG_LEN)/(float)SEG_LEN;
    int si0=base_seg%N_SEG;
    if(si0<0) si0+=N_SEG;

    float cam_y=CAM_HEIGHT+g_seg[si0].altura;
    float cam_x=p_x*ROAD_W;

    static int px_[DRAW_SEGS],py_[DRAW_SEGS],pw_[DRAW_SEGS];
    static bool ok_[DRAW_SEGS];
    static int idx_[DRAW_SEGS];

    float acc_x=0.0f;
    float acc_dx=-(g_seg[si0].curva*base_frac);
    float max_y=(float)(GY+GH);

    for(int n=0;n<DRAW_SEGS;n++){
        int si=(base_seg+n)%N_SEG;
        if(si<0) si+=N_SEG;
        idx_[n]=si; ok_[n]=false;

        float seg_z=(float)n*SEG_LEN-base_frac*SEG_LEN;
        if(seg_z<1.0f){
            acc_x+=acc_dx; acc_dx+=g_seg[si].curva;
            continue;
        }
        float escala=CAM_DEPTH_F/seg_z;
        float wx=acc_x-cam_x;
        float wy=g_seg[si].altura-cam_y;

        int scr_x=GX+GW/2+(int)(escala*wx*(float)GW*0.5f);
        int scr_y=HORIZON-(int)(escala*wy*(float)GH*0.5f);
        int scr_w=(int)(escala*ROAD_W*(float)GW*0.5f);

        acc_x+=acc_dx; acc_dx+=g_seg[si].curva;

        if(scr_y>=GY+GH) continue;
        if(scr_w<1) continue;
        if(scr_y>(int)max_y) continue;

        px_[n]=scr_x+sx; py_[n]=scr_y+sy; pw_[n]=scr_w;
        ok_[n]=true; max_y=(float)scr_y;
    }

    /* --- PISTA --- */
    for(int n=DRAW_SEGS-1;n>0;n--){
        if(!ok_[n]||!ok_[n-1]) continue;
        int si=idx_[n];
        bool alt=g_seg[si].faixa!=0;

        int x1=px_[n],y1=py_[n],w1=pw_[n];
        int x0=px_[n-1],y0=py_[n-1],w0=pw_[n-1];
        if(y0<=y1) continue;

        uint32_t grama=alt?T->grama_a:T->grama_b;
        uint32_t acost=alt?T->acost_a:T->acost_b;
        uint32_t road=g_seg[si].pit?0x305060:(alt?T->estrada_a:T->estrada_b);
        if(pista==7) road=Shade(road,-14);

        for(int y=y1;y<y0;y++){
            if(y<GY||y>=GY+GH) continue;
            graphics_fill_rect(GX,y,GW,1,grama);
        }
        Trapezio(y1,y0,x1,w1*ACOST_PCT/100,x0,w0*ACOST_PCT/100,acost);
        Trapezio(y1,y0,x1,w1,x0,w0,road);

        {
            int ciclo=FAIXA_ON+FAIXA_OFF;
            if((si%ciclo)<FAIXA_ON){
                int lw1=w1/CFG_FAIXA_DIV; if(lw1<1)lw1=1;
                int lw0=w0/CFG_FAIXA_DIV; if(lw0<1)lw0=1;
                Trapezio(y1,y0,x1-w1/3,lw1,x0-w0/3,lw0,T->faixa);
                Trapezio(y1,y0,x1+w1/3,lw1,x0+w0/3,lw0,T->faixa);
            }
        }
        {
            int bw1=w1/40; if(bw1<1)bw1=1;
            int bw0=w0/40; if(bw0<1)bw0=1;
            Trapezio(y1,y0,x1-w1+bw1,bw1*2,x0-w0+bw0,bw0*2,Shade(acost,40));
            Trapezio(y1,y0,x1+w1-bw1,bw1*2,x0+w0-bw0,bw0*2,Shade(acost,40));
        }
    }

    /* --- PREENCHIMENTO ATE A BASE --- */
    {
        int ultimo=GY+GH;
        int ref_x=GX+GW/2, ref_w=GW/2;
        for(int n=1;n<DRAW_SEGS;n++)
            if(ok_[n]){ ref_x=px_[n]; ref_w=pw_[n]; ultimo=py_[n]; break; }
        if(ultimo<GY+GH){
            uint32_t road=T->estrada_a, acost=T->acost_a;
            if(pista==7) road=Shade(road,-14);
            for(int y=ultimo;y<GY+GH;y++)
                graphics_fill_rect(GX,y,GW,1,T->grama_a);
            int span=(GY+GH)-ultimo; if(span<1)span=1;
            for(int y=ultimo;y<GY+GH;y++){
                int t=(y-ultimo)*100/span;
                int w=ref_w+(ref_w*40/100)*t/100;
                int xa=ref_x-w*ACOST_PCT/100, xb=ref_x+w*ACOST_PCT/100;
                if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
                if(xb>xa) graphics_fill_rect(xa,y,xb-xa,1,acost);
                xa=ref_x-w; xb=ref_x+w;
                if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
                if(xb>xa) graphics_fill_rect(xa,y,xb-xa,1,road);
            }
        }
    }

    /* --- OBJETOS LATERAIS --- */
    for(int n=DRAW_SEGS-1;n>=1;n--){
        if(!ok_[n]) continue;
        int si=idx_[n];
        uint8_t tipo=g_seg[si].prop_tipo;
        if(tipo==PROP_NENHUM) continue;
        int rw=pw_[n];
        if(rw<14) continue;
        int dist=(int)g_seg[si].prop_dist;
        int8_t lado=g_seg[si].prop_lado;
        if(lado==-1||lado==2)
            Draw_Prop(px_[n]-(rw*dist)/100,py_[n],rw,tipo,-1);
        if(lado==1||lado==2)
            Draw_Prop(px_[n]+(rw*dist)/100,py_[n],rw,tipo,1);
    }

    /* --- RIVAIS --- */
    {
        int ordem[MAX_RIVAIS];
        float zz[MAX_RIVAIS];
        int nn[MAX_RIVAIS];
        int cnt=0;
        for(int i=0;i<MAX_RIVAIS;i++){
            if(!g_riv[i].ativo) continue;
            float dz=g_riv[i].z-p_z;
            if(dz<SEG_LEN*0.6f||dz>SEG_LEN*DRAW_SEGS*0.8f) continue;
            int n=(int)(dz/SEG_LEN);
            if(n<1||n>=DRAW_SEGS) continue;
            if(!ok_[n]) continue;
            ordem[cnt]=i; zz[cnt]=dz; nn[cnt]=n; cnt++;
        }
        for(int a=0;a<cnt;a++)
            for(int b=a+1;b<cnt;b++)
                if(zz[b]>zz[a]){
                    float tz=zz[a];zz[a]=zz[b];zz[b]=tz;
                    int ti=ordem[a];ordem[a]=ordem[b];ordem[b]=ti;
                    int tn=nn[a];nn[a]=nn[b];nn[b]=tn;
                }
        int desenhados=0;
        for(int k=0;k<cnt&&desenhados<Cfg.visiveis;k++){
            int i=ordem[k], n=nn[k];
            int rw=pw_[n];
            int larg=rw*RIVAL_FRAC_ROAD/100;
            if(larg>RIVAL_MAX_W) larg=RIVAL_MAX_W;
            if(larg<RIVAL_MIN_W) continue;
            int alt=larg*2/3;
            int cx=px_[n]+(int)(g_riv[i].x*(float)rw);
            int cy=py_[n];
            if(cy<GY||cy>GY+GH) continue;
            Draw_Carro(cx,cy,larg,alt,g_riv[i].cor,false,false);
            desenhados++;
        }
    }
}

/* ============================================================================
   [17] RENDER DO JOGO
   
   Cenario + jogador + particulas + HUD + velocimetro + caixas + painel.
============================================================================ */

static void Render_Game(void){
    Render_Cenario();

    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.8f);
        sy=(int)((frand()-0.5f)*(float)shake*0.8f);
    }

    /* --- JOGADOR --- */
    {
        int cx=GX+GW/2+(int)(p_x*70.0f)+sx;
        int cy=ROAD_BOTTOM-6+sy;
        int lean=(int)(steer*4.0f);
        Draw_Carro(cx+lean,cy,PLAYER_W,PLAYER_H,
                   Cfg_CorJogador(),true,p_nitro_on);
    }

    /* --- PARTICULAS --- */
    for(int i=0;i<MAX_PARTS;i++){
        Particula* q=&g_parts[i];
        if(q->vida<=0) continue;
        int sz=q->vida>10?3:2;
        int qx=(int)q->x+sx, qy=(int)q->y+sy;
        if(qx<GX||qx>=GX+GW||qy<GY||qy>=GY+GH) continue;
        graphics_fill_rect(qx,qy,sz,sz,q->cor);
    }

    Render_Precipitacao();
    Render_Celebracao();

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF6030:0xFFA060;
        Borda(GX,GY,GW,GH,fc);
        Borda(GX+1,GY+1,GW-2,GH-2,fc);
    }

    if(Cfg.velocimetro)
        Draw_Velocimetro_Analogico(GX+GW-62,GY+GH-62,CFG_VELOCIM_RAIO);
    else
        Draw_Velocimetro_Digital();

    if(!k_acel&&!cruise&&!k_freio&&!esperando&&!corrida_fim&&
       !game_over&&countdown==0&&!tg_no_menu){
        if((tick/16)%2==0)
            sys_draw_string(GX+GW/2-96,GY+30,"Aperte W ou seta cima",0xFFD040,1);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);

    if(msg_timer>0&&countdown==0&&count_vai_timer==0&&!tg_no_menu){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    int cx=GX+GW/2, cy=GY+GH/2;

    /* as caixas so aparecem fora do menu */
    if(tg_no_menu){
        /* nada — o menu trata do seu proprio desenho */
    }
    else if(esperando && !game_over){
        graphics_fill_rect(cx-160,cy-66,320,132,0x102040);
        Borda(cx-160,cy-66,320,132,0x4080D0);
        sys_draw_string(cx-52,cy-50,"TOP GEAR LBF",0xFF9030,1);
        sys_draw_string(cx-104,cy-24,"Voce: 505, nitro vai a 585",0x7090B0,1);
        sys_draw_string(cx-112,cy-8,"SENNA a 510: o teu rival directo",0xFFD020,1);
        sys_draw_string(cx-116,cy+8,"3 lentos a 446 atrapalham o caminho",0x90A0B0,1);
        sys_draw_string(cx-108,cy+24,"Podio (1º ou 2º) da fogo de artificio",0x80C0A0,1);
        sys_draw_string(cx-76,cy+46,"ESPACO para largar",0xFFFF00,1);
    }
    else if(pausado){
        graphics_fill_rect(cx-120,cy-38,240,76,0x102040);
        Borda(cx-120,cy-38,240,76,0x4080D0);
        sys_draw_string(cx-28,cy-22,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy,  "ESC para continuar",0xFFD700,1);
    }
    else if(game_over){
        graphics_fill_rect(cx-140,cy-55,280,110,0x301010);
        Borda(cx-140,cy-55,280,110,0xA03030);
        sys_draw_string(cx-48,cy-38,"FIM DE JOGO",0xFFFFFF,1);
        char b[64];
        b[0]='\0'; s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-12,b,0xFFD700,1);
        b[0]='\0'; s_copy(b,sizeof(b),"PISTAS: "); num_cat(b,sizeof(b),corridas_ok);
        sys_draw_string(cx-48,cy+4,b,0x40D0FF,1);
        sys_draw_string(cx-64,cy+32,"R para recomecar",0xFFFF00,1);
    }
    else if(corrida_fim){
        char b[80];
        bool podio=(p_posicao<=2);
        bool ultima=(pista>=N_PISTAS-1);

        if(ultima&&podio){
            int bx=cx-185,by=cy-100,bw=370,bh=200;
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
                sys_draw_string(cx-tw/2,by+14,tit,
                                (tick/10)%2?0xFFE060:0xFFD000,3);
            }
            sys_draw_string(cx-96,by+48,"MUNDIAL DE TOP GEAR",0xFFD020,1);
            sys_draw_string(cx-108,by+64,"As 8 pistas conquistadas!",0x80E0A0,1);

            int ly=by+88;
            b[0]='\0'; s_copy(b,sizeof(b),"PONTOS FINAIS: ");
            num_cat(b,sizeof(b),score);
            sys_draw_string(cx-88,ly,b,0xFFFFFF,1); ly+=16;
            b[0]='\0'; s_copy(b,sizeof(b),"RECORDE: ");
            num_cat(b,sizeof(b),hiscore);
            sys_draw_string(cx-72,ly,b,0xFFD700,1); ly+=16;
            b[0]='\0'; s_copy(b,sizeof(b),"POSICAO FINAL: ");
            num_cat(b,sizeof(b),p_posicao); s_cat(b,sizeof(b),"º");
            sys_draw_string(cx-80,ly,b,0x60FF90,1); ly+=16;
            b[0]='\0'; s_copy(b,sizeof(b),"ULTRAPASSAGENS: ");
            num_cat(b,sizeof(b),p_ultras);
            sys_draw_string(cx-88,ly,b,0xFF8000,1); ly+=16;
            b[0]='\0'; s_copy(b,sizeof(b),"TEMPO: ");
            num_cat(b,sizeof(b),p_tempo/60); s_cat(b,sizeof(b),"s");
            sys_draw_string(cx-56,ly,b,0x50D060,1); ly+=22;
            if((tick/16)%2==0)
                sys_draw_string(cx-100,ly,"ESPACO para jogar de novo",0xFFFF00,1);
        }
        else if(ultima){
            graphics_fill_rect(cx-160,cy-70,320,140,0x201828);
            Borda(cx-160,cy-70,320,140,0x806090);
            sys_draw_string(cx-72,cy-52,"TEMPORADA FECHADA",0xFFFFFF,1);
            b[0]='\0'; s_copy(b,sizeof(b),"POSICAO: ");
            num_cat(b,sizeof(b),p_posicao);
            s_cat(b,sizeof(b),"º — fora do podio");
            sys_draw_string(cx-108,cy-26,b,0xC0A0B0,1);
            b[0]='\0'; s_copy(b,sizeof(b),"TOTAL: "); num_cat(b,sizeof(b),score);
            sys_draw_string(cx-56,cy-6,b,0xFFD700,1);
            sys_draw_string(cx-112,cy+14,"Podio da fogo de artificio",0x8090A0,1);
            sys_draw_string(cx-100,cy+42,"ESPACO para jogar de novo",0xFFFF00,1);
        }
        else if(podio){
            graphics_fill_rect(cx-165,cy-72,330,144,0x103010);
            {
                int p=(tick/10)%2;
                Borda(cx-165,cy-72,330,144,p?0xFFD700:0x40E060);
                Borda(cx-163,cy-70,326,140,0x30A030);
            }
            {
                const char* tit=(p_posicao==1)?"VITORIA!":"PODIO!";
                int tw=(int)strlen(tit)*8*2;
                sys_draw_string(cx-tw/2,cy-58,tit,
                                (p_posicao==1)?0xFFE060:0xC0E0FF,2);
            }
            b[0]='\0'; s_copy(b,sizeof(b),"POSICAO: ");
            num_cat(b,sizeof(b),p_posicao); s_cat(b,sizeof(b),"º lugar");
            sys_draw_string(cx-64,cy-28,b,0xFFD700,1);
            b[0]='\0'; s_copy(b,sizeof(b),"TEMPO: ");
            num_cat(b,sizeof(b),p_tempo/60); s_cat(b,sizeof(b),"s");
            sys_draw_string(cx-52,cy-10,b,0x50D060,1);
            b[0]='\0'; s_copy(b,sizeof(b),"ULTRAPASSAGENS: ");
            num_cat(b,sizeof(b),p_ultras);
            sys_draw_string(cx-76,cy+6,b,0xFF8000,1);
            b[0]='\0'; s_copy(b,sizeof(b),"PROXIMA: ");
            if(pista+1<N_PISTAS) s_cat(b,sizeof(b),g_tema[pista+1].nome);
            sys_draw_string(cx-116,cy+24,b,0x60C0E0,1);
            sys_draw_string(cx-104,cy+48,"ESPACO para a proxima pista",0xFFFF00,1);
        }
        else {
            graphics_fill_rect(cx-150,cy-65,300,130,0x182028);
            Borda(cx-150,cy-65,300,130,0x506070);
            sys_draw_string(cx-64,cy-48,"CORRIDA CONCLUIDA",0xFFFFFF,1);
            b[0]='\0'; s_copy(b,sizeof(b),"POSICAO: ");
            num_cat(b,sizeof(b),p_posicao); s_cat(b,sizeof(b),"º");
            sys_draw_string(cx-56,cy-24,b,0xC0C0C0,1);
            b[0]='\0'; s_copy(b,sizeof(b),"TEMPO: ");
            num_cat(b,sizeof(b),p_tempo/60); s_cat(b,sizeof(b),"s");
            sys_draw_string(cx-52,cy-8,b,0x50D060,1);
            sys_draw_string(cx-104,cy+10,"Top 2 para ver os fogos",0x8090A0,1);
            sys_draw_string(cx-104,cy+34,"ESPACO para a proxima pista",0xFFFF00,1);
        }
    }

    if(!pausado&&!game_over&&!corrida_fim&&!tg_no_menu) Render_Countdown();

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
   [18] MENUS
   
   TG_RUNTIME.H ja entrou no topo — NAO incluir outra vez.
   TG_MENU.H entra AQUI porque usa Draw_Carro, Render_Cenario, Borda,
   Shade, s_copy, num_cat, WIN_W/WIN_H (ja definidos) e tg_no_menu.
============================================================================ */
#include "TG_MENU.H"

/* ============================================================================
   [19] IPC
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
   [20] COMANDOS DISCRETOS
============================================================================ */

static void Ir_Para_Menu(void){
    Audio_Stop();
    Cfg_Salvar();
    tela_actual=TELA_MENU;
    menu_sel=1;
    tg_no_menu=1;
}

static void Tratar_Tecla(unsigned char k){
    if(k==0) return;

    if(k=='r'||k=='R'){ Audio_Stop(); Novo_Jogo(); return; }

    if(k=='m'||k=='M'){
        mudo=!mudo;
        if(mudo) Audio_Stop();
        else aud_iniciado=0;
        Msg(mudo?"SOM DESLIGADO":"SOM LIGADO");
        return;
    }

    if(k=='t'||k=='T'){
        p_manual=!p_manual;
        Msg(p_manual?"CAMBIO MANUAL":"CAMBIO AUTOMATICO");
        Tocar(S_MARCHA,0);
        return;
    }

    if(k==' '){
        if(game_over){ Audio_Stop(); Novo_Jogo(); return; }
        if(corrida_fim){
            Audio_Stop();
            if(pista>=N_PISTAS-1) Novo_Jogo();
            else Nova_Corrida(pista+1);
            Iniciar_Contagem();
            return;
        }
        if(esperando){ esperando=false; Iniciar_Contagem(); return; }
        if(pausado){ pausado=false; Msg("CONTINUANDO"); return; }
        return;
    }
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

    /* Cena de fundo do menu. Novo_Jogo() ja monta pista, grelha e
       atmosfera — nao repetir Gerar_Pista aqui. */
    Novo_Jogo();
    esperando = true;
    p_vel     = 0;
    p_x       = 0;
    p_vel_max = VEL_MAX_JOGADOR;
    tick      = 0;
    msg_timer = 0;

    tela_actual = TELA_MENU;
    menu_sel    = 0;
    tg_no_menu  = 1;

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
                k_acel=k_freio=k_nitro=false;
                tg_k_esq=tg_k_dir=false;
                steer=0.0f;
                mouse_steer=0; mouse_steer_frames=0;
                derrape_nivel=0;
                kb_ant=0;
            }
        }

        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        /* ---------------- MENU NO PAINEL DIREITO ---------------- */
        if(tela_actual != TELA_JOGO){
            tg_no_menu = 1;

            if(focado){
                Menu_Input(kb,kb_ant);
                kb_ant = kb;
            }

            if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
                Tratar_Fechamento_Software();
                break;
            }
            tg_no_menu = (tela_actual != TELA_JOGO) ? 1 : 0;

            if(my_app_slot>=0 && MyApp.MainWindow){
                gui_draw_form((TForm*)MyApp.MainWindow);
                gui_render_form((TForm*)MyApp.MainWindow);

                if(tela_actual==TELA_MENU)        Render_Menu();
                else if(tela_actual==TELA_CONFIG) Render_Config();
                else                              Render_Game();

                OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
            }
            sys_sleep(16);
            continue;
        }

        tg_no_menu = 0;

        /* ---------------- JOGO ---------------- */
        if(focado){
            bool esq=(kb&KB_LEFT)!=0;
            bool dir=(kb&KB_RIGHT)!=0;
            tg_k_esq=esq&&!dir;
            tg_k_dir=dir&&!esq;

            k_acel =(kb&KB_UP)!=0;
            k_freio=(kb&KB_DOWN)!=0;

            bool nitro_agora=(kb&KB_SPACE)!=0&&countdown==0;
            if(nitro_agora&&!(kb_ant&KB_SPACE)){
                if(!esperando&&!corrida_fim&&!game_over&&!pausado
                   &&p_nitro>1.0f) Tocar(S_NITRO,2);
            }
            k_nitro=nitro_agora;

            if(k_acel&&!esperando&&!corrida_fim&&!game_over&&countdown==0)
                cruise=true;

            if(p_manual&&countdown==0){
                if((kb&KB_Q)&&!(kb_ant&KB_Q)&&p_marcha>1){
                    p_marcha--; Tocar(S_MARCHA,0);
                }
                if((kb&KB_E)&&!(kb_ant&KB_E)&&p_marcha<4){
                    p_marcha++; Tocar(S_MARCHA,0);
                }
            }

            if((kb&KB_ESC)&&!(kb_ant&KB_ESC)){
                if(!game_over&&!esperando&&!corrida_fim){
                    pausado=!pausado;
                    if(pausado) derrape_nivel=0;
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
                    if(esperando){ esperando=false; Iniciar_Contagem(); }
                    else if(corrida_fim){
                        Audio_Stop();
                        if(pista>=N_PISTAS-1) Novo_Jogo();
                        else Nova_Corrida(pista+1);
                        Iniciar_Contagem();
                    }
                    else if(!game_over&&!pausado&&countdown==0){
                        float rel=((float)(rx-GX)/(float)GW-0.5f)*2.0f;
                        if(rel<p_x-0.05f){ mouse_steer=-1; mouse_steer_frames=14; }
                        else if(rel>p_x+0.05f){ mouse_steer=1; mouse_steer_frames=14; }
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
