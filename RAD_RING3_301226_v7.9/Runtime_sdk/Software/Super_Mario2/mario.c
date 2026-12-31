/* ============================================================================
   SUPER MARIO LBF v4.3 — NOVA BASE DOS JOGOS LBF-OS
   Platformer com 8 fases e atmosferas proprias + INTEL HDA
   
   ARQUITECTURA EM TRES CAMADAS
   ---------------------------------------------------------------------------
   SM_CONFIG.H   limites e valores base       (compilacao)
   SM_RUNTIME.H  configuracao viva + paleta   (execucao, sem desenho)
   SM_MENU.H     menu sobre o jogo            (execucao, com desenho)
   mario.c       motor do jogo + musica
   
   ORDEM DE INCLUDE
   ---------------------------------------------------------------------------
   1. headers do sistema
   2. SM_CONFIG.H + SM_RUNTIME.H      <- no topo
   3. ... codigo do jogo ...
   4. SM_MENU.H na seccao [24]        <- depois do Render_Cenario
   
   ---------------------------------------------------------------------------
   [FIX v4.3] PULO RESTAURADO DO ORIGINAL v3.0
   ---------------------------------------------------------------------------
   A v4.2 tinha dois erros que impediam o pulo:
   
   1. A forca vinha de Cfg_Pulo(), lido do disco. Se o MARIO.CFG tivesse
      sido gravado por outra versao da struct, o valor podia ser 0 —
      forca zero, o Mario nunca saia do chao.
   
   2. O nascimento forcado com no_chao=true e coyote armado criava um
      estado inconsistente com a fisica do primeiro frame.
   
   Agora, EXACTAMENTE como o v3.0:
     - PULO_FORTE e PULO_FRACO sao CONSTANTES no codigo
     - nasce com no_chao=false, y=(GROUND_ROW-1)*TILE
     - jump_buf armado no main SEM condicao de countdown
     - a fisica aterra no primeiro frame e o buffer cobre a transicao
   
   A configuracao continua a ajustar velocidade e gravidade, mas a
   forca do pulo e sagrada — vem sempre das constantes testadas.
   
   ---------------------------------------------------------------------------
   AUDIO — HDA nao-blocante, orcamento por tempo real
   ---------------------------------------------------------------------------
   Blocos de 40 ms produzidos a cada 45 ms reais = 89% do consumo.
   
   ---------------------------------------------------------------------------
   MUSICA — marchinha saltitante em swing, 32 compassos, 8 tons por fase
   ---------------------------------------------------------------------------
   Vive na seccao [5b], dentro deste ficheiro, como nos outros jogos.
   
   CONTROLES
     A/D ou setas             mover
     W / seta cima / ESPACO   pular (segure para pular mais alto)
     S / seta baixo           agachar (grande)
     F ou ENTER               atirar (com fogo)
     SHIFT ou J               correr
     ESC                      pause    M mute    R reiniciar
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../engine/lbf_gfx.h"
#include "../../engine/lbf_render.h"
#include "../../engine/lbf_audio.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

/* --- camada de configuracao: limites primeiro, estado vivo depois --- */
#include "SM_CONFIG.H"
#include "SM_RUNTIME.H"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

/* ============================================================================
   [1] CONSTANTES DERIVADAS
============================================================================ */

#define APP_TITLE   CFG_NOME_JOGO " " CFG_VERSAO

#define NUM_FASES     SM_NUM_FASES
#define MAX_INIM      SM_MAX_INIM
#define MAX_ITENS     SM_MAX_ITENS
#define MAX_TIROS     SM_MAX_TIROS
#define MAX_PARTS     SM_MAX_PARTS
#define MAX_MOEDAS_FX SM_MAX_MOEDAS

#define MAX_NUVENS    SM_MAX_NUVENS
#define MAX_ESTRELAS  SM_MAX_ESTRELAS
#define MAX_FLOCOS    SM_MAX_FLOCOS
#define MAX_PINGOS    SM_MAX_PINGOS
#define MAX_AVES      SM_MAX_AVES

#define MAX_FOGO_ART  SM_MAX_FOGO_ART
#define MAX_CONFETE   SM_MAX_CONFETE

#define HS_FILE     CFG_HS_FILE
#define K_ENTER     13
#define M_PI_F      3.14159265358979f

/* ---------------------------------------------------------------------------
   [FIX v4.3] FORCA DO PULO — CONSTANTES SAGRADAS DO ORIGINAL v3.0
   
   NAO vem da configuracao. Valores testados e comprovados.
   Se o MARIO.CFG estiver corrompido, o pulo continua a funcionar.
--------------------------------------------------------------------------- */
#define PULO_FORTE  (-13.6f)
#define PULO_FRACO  (-12.2f)

#define COYOTE      CFG_COYOTE
#define JUMP_BUF    CFG_JUMP_BUF
#define QUEDA_MAX   CFG_QUEDA_MAX
#define PULO_CORTE  CFG_PULO_CORTE
#define ACEL        CFG_ACEL
#define ATRITO      CFG_ATRITO

#define INVENC_FRAMES CFG_INVENC_FRAMES
#define MORTE_FRAMES  CFG_MORTE_FRAMES
#define COUNT_FRAMES  CFG_CONTAGEM_FRAMES
#define FIM_FRAMES    CFG_FIM_FRAMES

enum {
    CEU_NUVENS=0, CEU_SOL, CEU_NOITE, CEU_NEVE,
    CEU_ALPINO, CEU_POEIRA, CEU_TROPICAL, CEU_CHUVA
};

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] PROTOTIPOS
============================================================================ */

static void Novo_Jogo(void);
static void Iniciar_Fase(int f);
static void Tratar_Fechamento_Software(void);
static void Render_Cenario(void);
static void Render_Game(void);
static void Render_Painel(void);

static uint32_t Shade(uint32_t c,int d);
static uint32_t Mistura(uint32_t a,uint32_t b,int pct);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void Msg(const char* m);
static void Tocar(int id,int prio);
static void Salvar_Hiscore(void);
static void Audio_Stop(void);
static void Atirar(void);
static void Perder_Vida(void);
static void Aplicar_Dimensoes(void);
static void Montar_Fase(int f);
static void Draw_Mario(int px,int py);

/* ============================================================================
   [3] TIPOS DE CELULA E TEMAS DE FASE
============================================================================ */

#define T_VAZIO       0
#define T_CHAO        1
#define T_TIJOLO      2
#define T_BLOCO_Q     3
#define T_BLOCO_USADO 4
#define T_PEDRA       5
#define T_CANO_TL     6
#define T_CANO_TR     7
#define T_CANO_BL     8
#define T_CANO_BR     9
#define T_MOEDA       10
#define T_MASTRO      11
#define T_TOPO        12

static uint8_t g_mapa[ROWS][WORLD_COLS];
static uint8_t g_bloco_item[ROWS][WORLD_COLS];

#define BI_MOEDA    0
#define BI_COGUMELO 1
#define BI_FLOR     2
#define BI_VIDA     3

typedef struct {
    const char* nome;
    uint32_t ceu_topo, ceu_base;
    uint32_t nuvem_cor, nuvem_sombra;
    uint32_t colina_cor, arbusto_cor;
    uint32_t grama_topo, grama_clara, grama_borda;
    uint32_t terra_base, terra_clara, terra_escura, terra_bloco;
    uint32_t pedra_base, pedra_clara, pedra_escura;
    uint32_t cano_base, cano_claro, cano_escuro;
    int      tempo_inicial;
    int      ceu_tipo;
    int      atrito_pct;
    int      cume_nevado;
    int      prop_tipo;
} TemaFase;

static const TemaFase g_temas[NUM_FASES] = {
    { "CAMPO ABERTO",
      0x2868D0,0x70B8F8, 0xFCFCFF,0xC4D4E8,
      0x2A8C46,0x38A858, 0x3CB050,0x5CD870,0x207030,
      0xC07030,0xE09050,0x804020,0xA06028,
      0xA0A0B0,0xC8C8D8,0x606070,
      0x20A030,0x60E070,0x106020,
      400, CEU_NUVENS, 100, 0, 0 },

    { "DESERTO",
      0x5838A0,0xE8A060, 0xFFE8C0,0xD89870,
      0x984438,0x708038, 0xC8B060,0xE8D080,0x907830,
      0xC09050,0xE0B878,0x886030,0xA87840,
      0xB09878,0xD8C0A0,0x786048,
      0x30A048,0x60D070,0x186028,
      390, CEU_SOL, 100, 0, 1 },

    { "NOTURNA",
      0x060810,0x182848, 0x303848,0x1C2430,
      0x142838,0x1C3828, 0x287040,0x409058,0x184828,
      0x504858,0x706878,0x302838,0x403848,
      0x606878,0x8890A0,0x38404C,
      0x208040,0x40B060,0x104820,
      380, CEU_NOITE, 100, 0, 4 },

    { "NEVE",
      0x506888,0xA8C0D8, 0xD8E0EC,0xB0BCD0,
      0x8098B8,0x2C6848, 0xF0F8FF,0xFFFFFF,0xC0D0E0,
      0xB8C8D8,0xE0ECF8,0x8898A8,0xA0B0C0,
      0xA8B8C8,0xD0E0F0,0x708090,
      0x288850,0x50B878,0x145030,
      380, CEU_NEVE, 40, 1, 2 },

    { "MONTANHA",
      0x1C4878,0x68A8D8, 0xF4F8FF,0xBCCCE0,
      0x305878,0x2C7040, 0x38A048,0x58C868,0x1C5828,
      0x806858,0xA08878,0x584838,0x6C5848,
      0x909CA8,0xB8C4D0,0x5C6874,
      0x289040,0x50C068,0x145428,
      370, CEU_ALPINO, 100, 1, 2 },

    { "CANYON",
      0x704028,0xD08850, 0xE8B878,0xC08850,
      0x884838,0x6C7838, 0xB09048,0xD0B060,0x786028,
      0xA85838,0xC87850,0x703820,0x8C4828,
      0xA06850,0xC08868,0x684430,
      0x2C8848,0x58B868,0x185428,
      370, CEU_POEIRA, 100, 0, 1 },

    { "LITORAL",
      0x1858A8,0x50C8E8, 0xFFFFFF,0xC0DCEC,
      0x206088,0x28904C, 0x30B858,0x58E080,0x187038,
      0xD0B878,0xF0DCA8,0x988048,0xB89858,
      0xA8B0B8,0xD0D8E0,0x707880,
      0x28A050,0x58D878,0x146030,
      380, CEU_TROPICAL, 100, 0, 3 },

    { "DESAFIO FINAL",
      0x181028,0x40305C, 0x38304C,0x201830,
      0x2C2044,0x283840, 0x307858,0x489878,0x1C4838,
      0x584858,0x786878,0x382838,0x483848,
      0x68607C,0x8C84A0,0x40384C,
      0x287848,0x48A868,0x144428,
      360, CEU_CHUVA, 85, 0, 4 }
};

/* ============================================================================
   [4] ESTADO
============================================================================ */

static int sm_no_menu = 1;

#define M_PEQUENO   0
#define M_GRANDE    1
#define M_FOGO      2

typedef struct {
    float x,y;
    float vx,vy;
    int   w,h;
    bool  no_chao;
    int   coyote;
    int   jump_buf;
    bool  pulando;
    int   face;
    int   modo;
    int   invenc;
    int   anim;
    int   tiro_cool;
    bool  vivo;
} Jogador;

typedef struct {
    float x,y,vx,vy;
    int   tipo;
    int   estado;
    bool  ativo;
    int   anim;
    int   timer;
    int   dir;
} Inimigo;

#define I_GOOMBA    0
#define I_KOOPA     1
#define I_PLANTA    2

typedef struct {
    float x,y,vx,vy;
    int   tipo;
    bool  ativo;
    int   saindo;
    int   anim;
} Item;

#define IT_COGUMELO 0
#define IT_FLOR     1
#define IT_VIDA     2

typedef struct { float x,y,vx,vy; int vida; } Tiro;
typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } Particula;
typedef struct { float x,y,vy; int vida; int valor; } MoedaFX;

typedef struct { float x,y,w,vel; int tipo; } Nuvem;
typedef struct { float x,y; int fase,brilho; } Estrela;
typedef struct { float x,y,vy,vx; int tam,camada; } Floco;
typedef struct { float x,y,vy,vx; int comp; } Pingo;
typedef struct { float x,y,vx,fase; int tam; } Ave;

typedef struct { float x,y,dx,dy; int vida,maxvida; uint32_t cor; } FogoArt;
typedef struct { float x,y,vy,vx; int fase,tam; uint32_t cor; } Confete;

static Jogador g_p;
static Inimigo g_inim[MAX_INIM];
static Item    g_itens[MAX_ITENS];
static Tiro    g_tiros[MAX_TIROS];
static Particula g_parts[MAX_PARTS];
static MoedaFX g_mfx[MAX_MOEDAS_FX];

static Nuvem   g_nuv[MAX_NUVENS];
static Estrela g_est[MAX_ESTRELAS];
static Floco   g_flo[MAX_FLOCOS];
static Pingo   g_pin[MAX_PINGOS];
static Ave     g_ave[MAX_AVES];
static int g_n_nuv=0,g_n_est=0,g_n_flo=0,g_n_pin=0,g_n_ave=0;
static int g_relampago=0, g_relampago_cool=0;

static FogoArt g_fart[MAX_FOGO_ART];
static Confete g_conf[MAX_CONFETE];
static bool celebrando=false;
static int  celeb_timer=0, prox_fogo=0;

static float cam_x;
static int   fase_atual;
static int   vidas,score,moedas,hiscore;
static int   tempo_restante,tempo_cont;
static int   combo_casco,combo_max;

static int   bandeira_x;
static bool  fase_limpa,jogo_vencido,game_over,pausado,mudo,esperando;
static int   fim_timer,morte_timer;
static int   tick,msg_timer,shake,flash;
static char  msg[64];

static int countdown=0,count_num=0,count_vai_timer=0;

static bool k_esq,k_dir,k_pulo,k_corre,k_agacha;
static int  mouse_dir;
static int  mouse_dir_frames;
static int  mouse_pulo_frames;

static uint32_t rng_state=0x5A17C0DEu;

/* ============================================================================
   [4b] HELPERS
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

/* [v4.4] — recorte de desenho à arena (padrão Top Gear).
   ClipRect e ClipBorda fazem o mesmo que graphics_fill_rect/Borda mas
   nunca desenham fora de GX..GX+GW / GY..GY+GH. */
static void ClipRect(int x,int y,int w,int h,uint32_t cor){
    ArenaRect(x,y,w,h,cor);
}
static void ClipBorda(int x,int y,int w,int h,uint32_t cor){
    if(w<=0||h<=0) return;
    ArenaRect(x,y,w,1,cor);
    ArenaRect(x,y+h-1,w,1,cor);
    ArenaRect(x,y,1,h,cor);
    ArenaRect(x+w-1,y,1,h,cor);
}

static void Spawn_Parts(float cx,float cy,uint32_t cor,int n){
    if(!Cfg.particulas) return;
    for(int k=0;k<n;k++)
        for(int i=0;i<MAX_PARTS;i++){
            if(g_parts[i].vida>0) continue;
            g_parts[i].x=cx; g_parts[i].y=cy;
            float ang=frand()*2.0f*M_PI_F;
            float spd=1.0f+frand()*3.6f;
            g_parts[i].dx=mcos(ang)*spd;
            g_parts[i].dy=msin(ang)*spd-1.6f;
            g_parts[i].vida=12+rand_int(16);
            g_parts[i].cor=cor;
            break;
        }
}

static void Moeda_Pop(float x,float y,int valor){
    for(int i=0;i<MAX_MOEDAS_FX;i++){
        if(g_mfx[i].vida>0) continue;
        g_mfx[i].x=x; g_mfx[i].y=y;
        g_mfx[i].vy=-6.2f;
        g_mfx[i].vida=32;
        g_mfx[i].valor=valor;
        return;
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
    S_PULO=0,S_MOEDA,S_QUEBRA,S_BATE,S_COGUMELO,S_CRESCER,S_FLOR,
    S_TIRO,S_PISAO,S_CASCO,S_CHUTE,S_MORTE,S_FASE,S_GAMEOVER,
    S_VIDA,S_BANDEIRA,S_CANO,S_INICIO,S_COMBO,S_BIP,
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
            case S_PULO: case S_BATE: case S_TIRO: case S_CHUTE:
                n=6500; break;
            case S_MOEDA: case S_PISAO: case S_CASCO: case S_COMBO:
            case S_COGUMELO: case S_CANO: case S_BIP: case S_FOGO_ART:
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
                case S_PULO:
                    freq=380.0f+520.0f*t;
                    val=msin(acc)*13000.0f*(1.0f-t*0.55f); break;
                case S_MOEDA:{
                    int d=(int)(t*2.0f);
                    freq=(d==0)?988.0f:1319.0f;
                    float loc=(t*2.0f)-(float)d;
                    val=msin(acc)*13000.0f*(1.0f-loc*0.35f);
                    break;}
                case S_QUEBRA:
                    freq=520.0f-380.0f*t;
                    val=(msin(acc)*0.4f+(frand()-0.5f)*0.6f)*13000.0f*env*env;
                    break;
                case S_BATE:
                    freq=200.0f-90.0f*t;
                    val=msin(acc)*11000.0f*env*env; break;
                case S_COGUMELO:
                    freq=420.0f+680.0f*t;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*13000.0f*(1.0f-t*0.4f);
                    break;
                case S_CRESCER:{
                    int d=(int)(t*6.0f);
                    float m[]={1.0f,1.2f,1.4f,1.6f,1.8f,2.0f};
                    freq=440.0f*m[d>5?5:d];
                    float loc=(t*6.0f)-(float)d;
                    val=msin(acc)*13000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_FLOR:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,1.5f,2.0f,2.5f};
                    freq=520.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)*13000.0f*(1.0f-t*0.35f);
                    break;}
                case S_TIRO:
                    freq=1400.0f-900.0f*t;
                    val=(msin(acc)*0.5f+(frand()-0.5f)*0.5f)*11000.0f*env;
                    break;
                case S_PISAO:
                    freq=300.0f-180.0f*t;
                    val=(msin(acc)*0.5f+(frand()-0.5f)*0.5f)*13000.0f*env*env;
                    break;
                case S_CASCO:
                    freq=680.0f-420.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*1.6f)*0.4f)*13000.0f*env;
                    break;
                case S_CHUTE:
                    freq=240.0f+420.0f*t;
                    val=(msin(acc)*0.5f+(frand()-0.5f)*0.5f)*12000.0f*env;
                    break;
                case S_MORTE:
                    freq=760.0f-700.0f*t;
                    if(freq<40.0f) freq=40.0f;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*17000.0f*env;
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
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*16000.0f*(1.0f-t*0.4f);
                    break;}
                case S_VIDA:{
                    int d=(int)(t*4.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f};
                    freq=660.0f*m[d>3?3:d];
                    float loc=(t*4.0f)-(float)d;
                    val=(msin(acc)+msin(acc*1.5f)*0.4f)*12000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_BANDEIRA:{
                    int d=(int)(t*8.0f);
                    float m[]={1.0f,1.125f,1.25f,1.5f,1.667f,2.0f,2.25f,2.5f};
                    freq=440.0f*m[d>7?7:d];
                    float loc=(t*8.0f)-(float)d;
                    val=msin(acc)*14000.0f*(1.0f-loc*0.3f);
                    break;}
                case S_CANO:
                    freq=300.0f-200.0f*t;
                    val=(msin(acc)*0.6f+(frand()-0.5f)*0.4f)*12000.0f*env;
                    break;
                case S_COMBO:
                    freq=800.0f+480.0f*msin(t*24.0f);
                    val=(msin(acc)*0.6f+msin(acc*1.5f)*0.4f)*12000.0f*env;
                    break;
                case S_BIP:
                    freq=880.0f;
                    val=msin(acc)*14000.0f*(1.0f-t*0.7f);
                    if(t<0.02f) val *= t/0.02f;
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
                    int d=(int)(t*5.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f};
                    freq=440.0f*m[d>4?4:d];
                    float loc=(t*5.0f)-(float)d;
                    val=(msin(acc)*0.7f+msin(acc*2.0f)*0.3f)*14000.0f*(1.0f-t*0.4f);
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
   [5b] MUSICA — TEMA TRADICIONAL ESTILO MARIO
   
   Marchinha saltitante em swing. 32 compassos de 4 tempos subdivididos
   em 8 colcheias = 256 posicoes. A 168 BPM dao ~23 segundos, em loop.
   
     Compassos  0..15  SECCAO A — o riff principal
     Compassos 16..31  SECCAO B — a resposta ascendente
   
   Quatro camadas: melodia staccato, baixo caminhante em oitavas,
   harmonia no contratempo, bateria leve.
   
   Oito transposicoes, uma por fase.
============================================================================ */

#define MUS_BPM         168
#define MUS_PASSOS_COMP 8
#define MUS_COMPASSOS   32
#define MUS_TOTAL       (MUS_PASSOS_COMP * MUS_COMPASSOS)

static const int8_t mus_mel[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    { 16,16,-1,16, -1,12,16,-1 },
    { 19,19,-1,-1, -1,-1, 7,-1 },
    { 12,12,-1,-1,  7, 7,-1,-1 },
    {  4, 4,-1, 9, -1,11,-1,10 },
    {  9, 9,-1, 7, -1,16,-1,19 },
    { 21,21,-1,17,-1,16,-1,-1 },
    { 12,12,-1,14,-1,11,-1, 9 },
    {  7, 7,-1,-1, -1,-1, 7,-1 },
    { 16,16,-1,16, -1,12,16,-1 },
    { 19,19,-1,-1, -1,-1, 7,-1 },
    { 12,12,-1,-1,  7, 7,-1,-1 },
    {  4, 4,-1, 9, -1,11,-1,10 },
    {  9, 9,-1, 7, -1,16,-1,19 },
    { 21,21,-1,17,-1,16,-1,-1 },
    { 12,12,-1,14,-1,11,-1, 9 },
    {  7, 7,-1,-1, -1,-1,-1,-1 },
    { -1,-1,19,-1, 18,18,-1,17 },
    { 15,15,-1,14,-1,12,-1,-1 },
    {  9, 9,-1, 8,-1, 9,-1,-1 },
    {  7, 7,-1, 5,-1, 4,-1,-1 },
    { -1,-1,19,-1, 18,18,-1,17 },
    { 15,15,-1,14,-1,12,-1,-1 },
    {  9, 9,-1,12,-1,16,-1,19 },
    { 21,21,-1,19,-1,16,-1,-1 },
    { 12,12,-1,12,-1,12,-1,14 },
    { 16,16,-1,12,-1, 9,-1, 7 },
    {  4, 4,-1, 4,-1, 4,-1, 5 },
    {  7, 7,-1, 9,-1,11,-1,12 },
    { 16,16,-1,16,-1,12,16,-1 },
    { 19,19,-1,16,-1,12,-1, 7 },
    {  9, 9,-1,11,-1,12,-1,14 },
    { 16,16,16,16, 12,-1,-1,-1 }
};

static const int8_t mus_baixo[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    {  0,-1,-12,-1,  7,-1, -5,-1 },
    {  0,-1,-12,-1,  7,-1, -5,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -3,-1,-15,-1,  4,-1, -8,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -3,-1,-15,-1,  4,-1, -8,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -7,-1,-19,-1, -7,-1, -5,-1 },
    {  0,-1,-12,-1,  7,-1, -5,-1 },
    {  0,-1,-12,-1,  7,-1, -5,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -3,-1,-15,-1,  4,-1, -8,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -3,-1,-15,-1,  4,-1, -8,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -7,-1,-19,-1, -7,-1, -5,-1 },
    {  5,-1, -7,-1,  5,-1, -7,-1 },
    {  3,-1, -9,-1,  3,-1, -9,-1 },
    {  0,-1,-12,-1,  0,-1,-12,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    {  5,-1, -7,-1,  5,-1, -7,-1 },
    {  3,-1, -9,-1,  3,-1, -9,-1 },
    {  0,-1,-12,-1,  4,-1, -8,-1 },
    {  5,-1, -7,-1,  7,-1, -5,-1 },
    {  0,-1,-12,-1,  0,-1,-12,-1 },
    { -3,-1,-15,-1, -3,-1,-15,-1 },
    { -5,-1,-17,-1, -5,-1,-17,-1 },
    { -7,-1,-19,-1, -7,-1,-19,-1 },
    {  0,-1,-12,-1,  7,-1, -5,-1 },
    { -5,-1,-17,-1,  2,-1,-10,-1 },
    { -3,-1,-15,-1,  4,-1, -8,-1 },
    {  0,-1,-12,-1,  0,-1,  7,-1 }
};

static const int8_t mus_harm[MUS_COMPASSOS] = {
     4, 4, 0, 2,  0, 2, 0,-3,
     4, 4, 0, 2,  0, 2, 0,-3,
     9, 7, 4, 0,  9, 7, 4, 9,
     4, 2, 0,-3,  4, 0, 2, 4
};

static const int8_t mus_bat[MUS_PASSOS_COMP] = {
    1, 0, 3, 0,  2, 0, 3, 0
};

static const int mus_transp[NUM_FASES] = {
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
    if(f<0) f=0;
    if(f>=NUM_FASES) f=NUM_FASES-1;

    const float sr=48000.0f;
    const float passo_frames=(sr*60.0f)/((float)MUS_BPM*2.0f);

    int tr=mus_transp[f];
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

        int nm=mus_mel[comp][sub];
        if(nm!=mel_ant){
            if(nm>=-30){
                fm=mus_freq(f_base,nm+12);
                env_m=1.0f;
            } else {
                env_m=0.0f;
            }
            mel_ant=nm;
        }
        if(env_m>0.0f){
            env_m-=1.0f/(passo_frames*0.66f);
            if(env_m<0.0f) env_m=0.0f;
        }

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
            env_b-=1.0f/(passo_frames*1.25f);
            if(env_b<0.0f) env_b=0.0f;
        }

        if(sub==2||sub==6){
            fh=mus_freq(f_base,(int)mus_harm[comp]);
            env_h=0.82f;
        }
        if(env_h>0.0f){
            env_h-=1.0f/(passo_frames*0.42f);
            if(env_h<0.0f) env_h=0.0f;
        }

        int bat=mus_bat[sub];
        float vbat=0.0f;
        if(bat>0 && frac<0.28f){
            float tb=frac/0.28f;
            float eb=(1.0f-tb)*(1.0f-tb);
            noise_lp=noise_lp*0.72f+(frand()-0.5f)*0.28f;
            if(bat==1){
                float fbk=112.0f-72.0f*tb;
                ar+=(2.0f*M_PI_F*fbk)/sr;
                if(ar>2.0f*M_PI_F) ar-=2.0f*M_PI_F;
                vbat=msin(ar)*0.52f*eb;
            } else if(bat==2){
                vbat=noise_lp*0.66f*eb;
            } else {
                vbat=(frand()-0.5f)*0.24f*eb*eb;
            }
        }

        am+=(2.0f*M_PI_F*fm)/sr; if(am>2.0f*M_PI_F) am-=2.0f*M_PI_F;
        ab+=(2.0f*M_PI_F*fb)/sr; if(ab>2.0f*M_PI_F) ab-=2.0f*M_PI_F;
        ah+=(2.0f*M_PI_F*fh)/sr; if(ah>2.0f*M_PI_F) ah-=2.0f*M_PI_F;

        float s=msin(am);
        float mel=s*0.70f + msin(am*2.0f)*0.18f + msin(am*3.0f)*0.10f;
        float baixo=msin(ab)*0.80f + msin(ab*2.0f)*0.14f;
        float harm=msin(ah)*0.56f + msin(ah*1.498f)*0.28f;

        float v = mel   * env_m * 0.40f
                + baixo * env_b * 0.32f
                + harm  * env_h * 0.15f
                + vbat  * 0.26f;

        float tg=(float)i/(float)MUS_FRAMES;
        if(tg<0.003f)      v*=tg/0.003f;
        else if(tg>0.997f) v*=(1.0f-tg)/0.003f;

        int16_t sv=(int16_t)(v*8000.0f);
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
        case S_PULO:                    return Cfg.vol_pulo    /100.0f;
        case S_MOEDA:                   return Cfg.vol_moeda   /100.0f;
        case S_QUEBRA: case S_BATE:     return Cfg.vol_bloco   /100.0f;
        case S_COGUMELO: case S_CRESCER:
        case S_FLOR: case S_VIDA:       return Cfg.vol_powerup /100.0f;
        case S_TIRO: case S_PISAO:
        case S_CASCO: case S_CHUTE:
        case S_COMBO:                   return Cfg.vol_inimigo /100.0f;
        case S_MORTE: case S_GAMEOVER:
        case S_CANO:                    return Cfg.vol_morte   /100.0f;
        case S_FASE: case S_BANDEIRA:
        case S_INICIO: case S_CAMPEAO:  return Cfg.vol_fase    /100.0f;
        case S_BIP:                     return Cfg.vol_bip     /100.0f;
        case S_FOGO_ART:                return Cfg.vol_fase    /100.0f;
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
    if(countdown>0) mus_vol*=0.50f;
    if(sm_no_menu)  mus_vol*=0.60f;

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
   [7] ATMOSFERA
============================================================================ */

static void Init_Atmosfera(int f){
    const TemaFase* T=&g_temas[f];
    g_n_nuv=0; g_n_est=0; g_n_flo=0; g_n_pin=0; g_n_ave=0;
    g_relampago=0; g_relampago_cool=140+rand_int(220);

    if(!Cfg.atmosfera) return;

    int ct=T->ceu_tipo;

    if(ct==CEU_NUVENS || ct==CEU_ALPINO || ct==CEU_TROPICAL ||
       ct==CEU_POEIRA || ct==CEU_SOL)
    {
        int n = (ct==CEU_NUVENS)?12 : (ct==CEU_TROPICAL)?9 :
                (ct==CEU_ALPINO)?7 : 5;
        if(n>MAX_NUVENS) n=MAX_NUVENS;
        g_n_nuv=n;
        for(int i=0;i<n;i++){
            g_nuv[i].x   = frand()*(float)(GW+240)-120.0f;
            g_nuv[i].y   = (float)(12+rand_int(100));
            g_nuv[i].w   = (float)(46+rand_int(56));
            g_nuv[i].vel = 0.05f+frand()*0.14f;
            g_nuv[i].tipo= rand_int(3);
        }
    }

    if(ct==CEU_NOITE){
        g_n_est=MAX_ESTRELAS;
        for(int i=0;i<g_n_est;i++){
            g_est[i].x     = frand()*(float)GW;
            g_est[i].y     = frand()*(float)(GROUND_ROW*TILE-40);
            g_est[i].fase  = rand_int(240);
            g_est[i].brilho= 40+rand_int(60);
        }
    }

    if(ct==CEU_NEVE){
        g_n_flo=MAX_FLOCOS;
        for(int i=0;i<g_n_flo;i++){
            int cam=i%3;
            g_flo[i].camada=cam;
            g_flo[i].x  = frand()*(float)GW;
            g_flo[i].y  = frand()*(float)GH;
            g_flo[i].vy = 0.5f+(float)cam*0.7f+frand()*0.4f;
            g_flo[i].vx = (frand()-0.5f)*0.5f;
            g_flo[i].tam= 1+cam;
        }
    }

    if(ct==CEU_CHUVA){
        g_n_pin=MAX_PINGOS;
        for(int i=0;i<g_n_pin;i++){
            g_pin[i].x   = frand()*(float)(GW+120)-60.0f;
            g_pin[i].y   = frand()*(float)GH;
            g_pin[i].vy  = 7.0f+frand()*5.0f;
            g_pin[i].vx  = -1.6f-frand()*1.2f;
            g_pin[i].comp= 6+rand_int(8);
        }
    }

    if(ct==CEU_ALPINO || ct==CEU_POEIRA || ct==CEU_TROPICAL){
        int n=(ct==CEU_TROPICAL)?5:3;
        if(n>MAX_AVES) n=MAX_AVES;
        g_n_ave=n;
        for(int i=0;i<n;i++){
            g_ave[i].x   = frand()*(float)GW;
            g_ave[i].y   = (float)(20+rand_int(90));
            g_ave[i].vx  = (frand()<0.5f?-1.0f:1.0f)*(0.22f+frand()*0.40f);
            g_ave[i].fase= frand()*2.0f*M_PI_F;
            g_ave[i].tam = 4+rand_int(5);
        }
    }
}

static void Update_Atmosfera(void){
    if(!Cfg.atmosfera) return;

    for(int i=0;i<g_n_nuv;i++){
        g_nuv[i].x -= g_nuv[i].vel;
        float lim=g_nuv[i].w+140.0f;
        if(g_nuv[i].x < -lim) g_nuv[i].x=(float)GW+90.0f+frand()*70.0f;
    }

    for(int i=0;i<g_n_est;i++){
        g_est[i].fase++;
        if(g_est[i].fase>=240) g_est[i].fase=0;
    }

    {
        float vento = g_p.vx*0.10f;
        for(int i=0;i<g_n_flo;i++){
            g_flo[i].y += g_flo[i].vy;
            g_flo[i].x += g_flo[i].vx - vento;
            if(g_flo[i].y>(float)GH){ g_flo[i].y=-4.0f; g_flo[i].x=frand()*(float)GW; }
            if(g_flo[i].x<-6.0f)       g_flo[i].x=(float)GW+4.0f;
            if(g_flo[i].x>(float)GW+6) g_flo[i].x=-4.0f;
        }
    }

    {
        float vento=g_p.vx*0.06f;
        for(int i=0;i<g_n_pin;i++){
            g_pin[i].y += g_pin[i].vy;
            g_pin[i].x += g_pin[i].vx - vento;
            if(g_pin[i].y>(float)GH){
                g_pin[i].y=-12.0f;
                g_pin[i].x=frand()*(float)(GW+120)-20.0f;
            }
            if(g_pin[i].x<-70.0f) g_pin[i].x=(float)GW+40.0f;
        }
    }

    for(int i=0;i<g_n_ave;i++){
        g_ave[i].x += g_ave[i].vx;
        g_ave[i].fase += 0.10f;
        if(g_ave[i].fase>2.0f*M_PI_F) g_ave[i].fase-=2.0f*M_PI_F;
        g_ave[i].y += msin(g_ave[i].fase*0.4f)*0.18f;
        if(g_ave[i].x<-30.0f)      g_ave[i].x=(float)GW+20.0f;
        if(g_ave[i].x>(float)GW+30) g_ave[i].x=-20.0f;
        if(g_ave[i].y<14.0f)  g_ave[i].y=14.0f;
        if(g_ave[i].y>130.0f) g_ave[i].y=130.0f;
    }

    if(g_temas[fase_atual].ceu_tipo==CEU_CHUVA){
        if(g_relampago>0) g_relampago--;
        if(g_relampago_cool>0) g_relampago_cool--;
        else { g_relampago=3+rand_int(4); g_relampago_cool=200+rand_int(340); }
    }
}

/* ============================================================================
   [7b] COMEMORACAO FINAL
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
        if(frac>0.4f) gfx_glow(px+1,py+1,12,cor,24);   /* engine: brilho */
        if(frac>0.5f)
            ArenaRect(px-(int)(f->dx*1.5f),py-(int)(f->dy*1.5f),
                      1,1,Shade(cor,-50));
    }
}

/* ============================================================================
   [8] CONSTRUCAO DAS FASES
============================================================================ */

static void Set(int c,int r,int t){
    if(c<0||c>=WORLD_COLS||r<0||r>=ROWS) return;
    g_mapa[r][c]=(uint8_t)t;
}
static void Q(int c,int r,int item){
    Set(c,r,T_BLOCO_Q);
    if(c>=0&&c<WORLD_COLS&&r>=0&&r<ROWS) g_bloco_item[r][c]=(uint8_t)item;
}
static void Chao(int c0,int c1){
    for(int c=c0;c<=c1;c++){ Set(c,GROUND_ROW,T_CHAO); Set(c,GROUND_ROW+1,T_CHAO); }
}
static void Cano(int c,int altura){
    int topo=GROUND_ROW-altura;
    Set(c,topo,T_CANO_TL); Set(c+1,topo,T_CANO_TR);
    for(int r=topo+1;r<GROUND_ROW;r++){ Set(c,r,T_CANO_BL); Set(c+1,r,T_CANO_BR); }
}
static void Escada(int c0,int alt,int dir){
    for(int k=0;k<alt;k++){
        int c=c0+k*dir;
        for(int r=GROUND_ROW-1-k;r<GROUND_ROW;r++) Set(c,r,T_PEDRA);
    }
}
static void Moedas_Linha(int c0,int c1,int r){
    for(int c=c0;c<=c1;c++) Set(c,r,T_MOEDA);
}
static void Plataforma_Pedra(int c0,int c1,int r){
    for(int c=c0;c<=c1;c++) Set(c,r,T_PEDRA);
}

static void Add_Inimigo(int tipo,float px,float py){
    for(int i=0;i<MAX_INIM;i++){
        if(g_inim[i].ativo) continue;
        g_inim[i].tipo=tipo;
        g_inim[i].x=px; g_inim[i].y=py;
        g_inim[i].vx=(tipo==I_PLANTA)?0:(-1.15f*Cfg_DifInimVel());
        g_inim[i].vy=0;
        g_inim[i].estado=0;
        g_inim[i].ativo=true;
        g_inim[i].anim=rand_int(30);
        g_inim[i].timer=0;
        g_inim[i].dir=-1;
        return;
    }
}

static void Add_Planta_Cano(int c){
    int topo=0;
    for(int r=0;r<GROUND_ROW;r++)
        if(g_mapa[r][c]==T_CANO_TL){ topo=r; break; }
    Add_Inimigo(I_PLANTA,(float)(c*TILE),(float)(topo*TILE));
}

static void Limpar_Mapa(void){
    for(int r=0;r<ROWS;r++)
        for(int c=0;c<WORLD_COLS;c++){
            g_mapa[r][c]=T_VAZIO;
            g_bloco_item[r][c]=BI_MOEDA;
        }
    for(int i=0;i<MAX_INIM;i++) g_inim[i].ativo=false;
}

static void Escada_Final(void){
    for(int k=0;k<8;k++)
        for(int r=GROUND_ROW-1-k;r<GROUND_ROW;r++)
            Set(192+k,r,T_PEDRA);
    bandeira_x=203;
    Set(203,GROUND_ROW-1,T_PEDRA);
    for(int r=3;r<GROUND_ROW-1;r++) Set(203,r,T_MASTRO);
    Set(203,2,T_TOPO);
}

static void Montar_Fase(int f){
    Limpar_Mapa();

    if(f==0){
        Chao(0,68); Chao(71,85); Chao(89,152); Chao(155,211);

        Q(16,9,BI_MOEDA);
        Set(20,9,T_TIJOLO); Q(21,9,BI_COGUMELO); Set(22,9,T_TIJOLO);
        Q(23,9,BI_MOEDA);   Set(24,9,T_TIJOLO);  Q(22,5,BI_MOEDA);

        Cano(28,2); Cano(38,3); Cano(46,4); Cano(57,4);
        Moedas_Linha(69,70,8); Moedas_Linha(86,88,8);

        Set(77,9,T_TIJOLO); Q(78,9,BI_COGUMELO); Set(79,9,T_TIJOLO);
        Moedas_Linha(80,83,5);
        Set(80,5,T_TIJOLO); Set(81,5,T_TIJOLO);
        Set(82,5,T_TIJOLO); Set(83,5,T_TIJOLO);

        Set(91,9,T_TIJOLO); Set(92,9,T_TIJOLO);
        Q(93,9,BI_FLOR);    Set(94,9,T_TIJOLO);
        Set(94,5,T_TIJOLO); Set(95,5,T_TIJOLO); Set(96,5,T_TIJOLO);
        Q(97,5,BI_MOEDA);   Set(98,5,T_TIJOLO);

        Plataforma_Pedra(100,106,7); Moedas_Linha(101,105,6);
        Cano(109,2);
        Set(112,9,T_TIJOLO); Q(113,9,BI_VIDA); Set(114,9,T_TIJOLO);
        Escada(118,4,1); Escada(125,4,-1); Moedas_Linha(122,124,7);

        Cano(130,3);
        Set(134,9,T_TIJOLO); Q(135,9,BI_MOEDA);
        Q(136,9,BI_COGUMELO); Set(137,9,T_TIJOLO);
        Plataforma_Pedra(140,146,6); Moedas_Linha(141,145,5);
        Cano(148,2);

        Set(158,9,T_TIJOLO); Q(159,9,BI_FLOR); Set(160,9,T_TIJOLO);
        Moedas_Linha(163,167,8);
        Escada(170,4,1); Escada(177,4,-1);
        Cano(182,3);
        Q(186,9,BI_MOEDA); Set(187,9,T_TIJOLO); Q(188,9,BI_MOEDA);

        static const int g[]={22,32,41,52,60,63,80,82,96,99,104,
                              114,116,133,138,143,160,165,185,190};
        for(unsigned k=0;k<sizeof(g)/sizeof(g[0]);k++)
            Add_Inimigo(I_GOOMBA,(float)(g[k]*TILE),(float)((GROUND_ROW-1)*TILE));
        static const int kk[]={48,74,107,127,151,175,196};
        for(unsigned k=0;k<sizeof(kk)/sizeof(kk[0]);k++)
            Add_Inimigo(I_KOOPA,(float)(kk[k]*TILE),(float)((GROUND_ROW-2)*TILE));
        Add_Planta_Cano(46); Add_Planta_Cano(57);
        Add_Planta_Cano(130); Add_Planta_Cano(182);
    }
    else if(f==1){
        Chao(0,40); Chao(45,78); Chao(84,120); Chao(126,164); Chao(170,211);

        Q(13,9,BI_COGUMELO);
        Set(17,9,T_TIJOLO); Q(18,9,BI_MOEDA); Set(19,9,T_TIJOLO);
        Moedas_Linha(22,26,7);
        Cano(29,2); Cano(36,3);
        Moedas_Linha(41,44,8);

        Plataforma_Pedra(48,54,8); Q(51,4,BI_FLOR);
        Moedas_Linha(49,53,7);
        Cano(60,3);
        Set(66,9,T_TIJOLO); Q(67,9,BI_MOEDA); Set(68,9,T_TIJOLO);
        Moedas_Linha(79,83,8);

        Escada(88,4,1); Escada(95,4,-1); Q(92,5,BI_COGUMELO);
        Cano(102,4);
        Plataforma_Pedra(108,115,6); Moedas_Linha(109,114,5);
        Moedas_Linha(121,125,8);

        Set(132,9,T_TIJOLO); Q(133,9,BI_VIDA); Set(134,9,T_TIJOLO);
        Cano(140,3);
        Plataforma_Pedra(146,153,7); Moedas_Linha(147,152,6);
        Moedas_Linha(165,169,8);
        Escada(174,4,1); Escada(181,4,-1); Q(178,5,BI_FLOR);
        Cano(186,2);

        static const int g[]={20,33,50,63,72,90,110,118,130,148,158,176,188};
        for(unsigned k=0;k<sizeof(g)/sizeof(g[0]);k++)
            Add_Inimigo(I_GOOMBA,(float)(g[k]*TILE),(float)((GROUND_ROW-1)*TILE));
        static const int kk[]={25,38,52,74,98,112,136,150,162,183,196};
        for(unsigned k=0;k<sizeof(kk)/sizeof(kk[0]);k++)
            Add_Inimigo(I_KOOPA,(float)(kk[k]*TILE),(float)((GROUND_ROW-2)*TILE));
        Add_Planta_Cano(29); Add_Planta_Cano(36);
        Add_Planta_Cano(102); Add_Planta_Cano(140);
    }
    else if(f==2){
        Chao(0,34); Chao(39,72); Chao(77,114); Chao(119,156); Chao(161,211);

        Q(11,9,BI_FLOR);
        Plataforma_Pedra(16,21,8); Moedas_Linha(17,20,7);
        Cano(25,3); Cano(31,4);
        Moedas_Linha(35,38,8);

        Set(44,9,T_TIJOLO); Q(45,9,BI_COGUMELO); Set(46,9,T_TIJOLO);
        Plataforma_Pedra(50,56,6); Plataforma_Pedra(59,65,5);
        Moedas_Linha(60,64,4);
        Moedas_Linha(73,76,8);

        Cano(82,3);
        Set(88,9,T_TIJOLO); Q(89,9,BI_MOEDA);
        Q(90,9,BI_VIDA);    Set(91,9,T_TIJOLO);
        Escada(98,4,1); Escada(105,4,-1);
        Moedas_Linha(115,118,8);

        Cano(124,4);
        Plataforma_Pedra(130,137,7); Q(133,4,BI_FLOR);
        Cano(143,2);
        Moedas_Linha(157,160,8);
        Plataforma_Pedra(166,173,6); Moedas_Linha(167,172,5);
        Escada(178,4,1); Escada(185,4,-1);

        static const int g[]={18,28,48,62,79,86,94,110,121,132,149,163,170,182,189};
        for(unsigned k=0;k<sizeof(g)/sizeof(g[0]);k++)
            Add_Inimigo(I_GOOMBA,(float)(g[k]*TILE),(float)((GROUND_ROW-1)*TILE));
        static const int kk[]={20,30,42,53,67,93,102,112,134,140,153,168,183,196};
        for(unsigned k=0;k<sizeof(kk)/sizeof(kk[0]);k++)
            Add_Inimigo(I_KOOPA,(float)(kk[k]*TILE),(float)((GROUND_ROW-2)*TILE));
        Add_Planta_Cano(25); Add_Planta_Cano(31); Add_Planta_Cano(82);
        Add_Planta_Cano(124); Add_Planta_Cano(143);
    }
    else if(f==3){
        Chao(0,30); Chao(34,66); Chao(70,104); Chao(108,144); Chao(148,211);

        Q(10,9,BI_COGUMELO);
        Set(14,9,T_TIJOLO); Q(15,9,BI_MOEDA); Set(16,9,T_TIJOLO);
        Cano(21,2); Cano(27,3);
        Moedas_Linha(31,33,8);

        Plataforma_Pedra(37,42,9);
        Plataforma_Pedra(45,50,7);
        Plataforma_Pedra(53,58,5);
        Moedas_Linha(54,57,4);
        Q(48,4,BI_FLOR);
        Cano(62,3);
        Moedas_Linha(67,69,8);

        Set(74,9,T_TIJOLO); Q(75,9,BI_VIDA); Set(76,9,T_TIJOLO);
        Escada(80,5,1); Escada(88,5,-1);
        Moedas_Linha(84,86,6);
        Cano(96,4);
        Moedas_Linha(105,107,8);

        Plataforma_Pedra(112,118,7);
        Plataforma_Pedra(121,127,5);
        Moedas_Linha(122,126,4);
        Q(124,2,BI_FLOR);
        Cano(134,3);
        Moedas_Linha(145,147,8);

        Set(152,9,T_TIJOLO); Q(153,9,BI_MOEDA);
        Q(154,9,BI_COGUMELO); Set(155,9,T_TIJOLO);
        Plataforma_Pedra(160,167,6); Moedas_Linha(161,166,5);
        Escada(172,5,1); Escada(180,5,-1);
        Cano(186,3);

        static const int g[]={17,25,40,48,56,72,78,92,110,116,124,138,150,158,174,188};
        for(unsigned k=0;k<sizeof(g)/sizeof(g[0]);k++)
            Add_Inimigo(I_GOOMBA,(float)(g[k]*TILE),(float)((GROUND_ROW-1)*TILE));
        static const int kk[]={19,29,43,52,64,79,90,100,114,128,136,152,170,184,196};
        for(unsigned k=0;k<sizeof(kk)/sizeof(kk[0]);k++)
            Add_Inimigo(I_KOOPA,(float)(kk[k]*TILE),(float)((GROUND_ROW-2)*TILE));
        Add_Planta_Cano(21); Add_Planta_Cano(27); Add_Planta_Cano(62);
        Add_Planta_Cano(96); Add_Planta_Cano(134); Add_Planta_Cano(186);
    }
    else if(f==4){
        Chao(0,28); Chao(32,62); Chao(66,98); Chao(102,136); Chao(140,211);

        Q(9,9,BI_FLOR);
        Escada(13,5,1);
        Plataforma_Pedra(19,25,7); Moedas_Linha(20,24,6);
        Cano(26,3);
        Moedas_Linha(29,31,8);

        Set(36,9,T_TIJOLO); Q(37,9,BI_COGUMELO); Set(38,9,T_TIJOLO);
        Escada(42,6,1);
        Plataforma_Pedra(49,55,6); Q(52,3,BI_MOEDA);
        Moedas_Linha(50,54,5);
        Cano(58,4);
        Moedas_Linha(63,65,8);

        Escada(70,5,-1);
        Set(78,9,T_TIJOLO); Q(79,9,BI_VIDA); Set(80,9,T_TIJOLO);
        Plataforma_Pedra(84,91,7); Moedas_Linha(85,90,6);
        Cano(94,3);
        Moedas_Linha(99,101,8);

        Escada(106,6,1);
        Plataforma_Pedra(113,120,5); Q(116,2,BI_FLOR);
        Moedas_Linha(114,119,4);
        Cano(126,4);
        Plataforma_Pedra(130,135,8);
        Moedas_Linha(137,139,8);

        Set(144,9,T_TIJOLO); Q(145,9,BI_MOEDA);
        Q(146,9,BI_COGUMELO); Set(147,9,T_TIJOLO);
        Escada(152,5,1); Escada(160,5,-1);
        Moedas_Linha(156,158,6);
        Cano(168,3);
        Plataforma_Pedra(174,181,6); Moedas_Linha(175,180,5);
        Cano(186,2);

        static const int g[]={16,24,34,46,54,68,76,86,92,108,118,132,142,156,166,178,190};
        for(unsigned k=0;k<sizeof(g)/sizeof(g[0]);k++)
            Add_Inimigo(I_GOOMBA,(float)(g[k]*TILE),(float)((GROUND_ROW-1)*TILE));
        static const int kk[]={18,27,39,50,60,72,82,88,96,110,122,134,146,158,172,184,196};
        for(unsigned k=0;k<sizeof(kk)/sizeof(kk[0]);k++)
            Add_Inimigo(I_KOOPA,(float)(kk[k]*TILE),(float)((GROUND_ROW-2)*TILE));
        Add_Planta_Cano(26); Add_Planta_Cano(58); Add_Planta_Cano(94);
        Add_Planta_Cano(126); Add_Planta_Cano(168);
    }
    else if(f==5){
        Chao(0,26); Chao(30,56); Chao(60,88); Chao(92,122);
        Chao(126,154); Chao(158,211);

        Q(8,9,BI_COGUMELO);
        Set(12,9,T_TIJOLO); Q(13,9,BI_MOEDA); Set(14,9,T_TIJOLO);
        Cano(19,3);
        Moedas_Linha(27,29,8);

        Plataforma_Pedra(33,38,8); Moedas_Linha(34,37,7);
        Q(36,5,BI_FLOR);
        Cano(44,4);
        Escada(48,4,1);
        Moedas_Linha(57,59,8);

        Set(64,9,T_TIJOLO); Q(65,9,BI_VIDA); Set(66,9,T_TIJOLO);
        Plataforma_Pedra(70,76,6); Moedas_Linha(71,75,5);
        Cano(80,3);
        Moedas_Linha(89,91,8);

        Escada(96,5,1);
        Plataforma_Pedra(103,109,5); Q(106,2,BI_FLOR);
        Moedas_Linha(104,108,4);
        Cano(114,4);
        Moedas_Linha(123,125,8);

        Set(130,9,T_TIJOLO); Q(131,9,BI_MOEDA);
        Q(132,9,BI_COGUMELO); Set(133,9,T_TIJOLO);
        Plataforma_Pedra(138,145,7); Moedas_Linha(139,144,6);
        Cano(148,3);
        Moedas_Linha(155,157,8);

        Escada(162,5,1); Escada(170,5,-1);
        Moedas_Linha(166,168,6);
        Cano(178,3);
        Q(184,9,BI_MOEDA); Set(185,9,T_TIJOLO); Q(186,9,BI_MOEDA);

        static const int g[]={15,22,35,42,52,62,72,84,94,104,116,128,140,150,164,176,188};
        for(unsigned k=0;k<sizeof(g)/sizeof(g[0]);k++)
            Add_Inimigo(I_GOOMBA,(float)(g[k]*TILE),(float)((GROUND_ROW-1)*TILE));
        static const int kk[]={17,25,37,46,54,68,78,86,98,110,120,134,144,152,168,182,196};
        for(unsigned k=0;k<sizeof(kk)/sizeof(kk[0]);k++)
            Add_Inimigo(I_KOOPA,(float)(kk[k]*TILE),(float)((GROUND_ROW-2)*TILE));
        Add_Planta_Cano(19); Add_Planta_Cano(44); Add_Planta_Cano(80);
        Add_Planta_Cano(114); Add_Planta_Cano(148); Add_Planta_Cano(178);
    }
    else if(f==6){
        Chao(0,32); Chao(38,70); Chao(76,110); Chao(116,150); Chao(156,211);

        Q(10,9,BI_FLOR);
        Set(14,9,T_TIJOLO); Q(15,9,BI_MOEDA); Set(16,9,T_TIJOLO);
        Cano(22,2); Cano(28,3);
        Moedas_Linha(33,37,8);

        Plataforma_Pedra(41,47,8); Moedas_Linha(42,46,7);
        Plataforma_Pedra(50,56,6); Q(53,3,BI_COGUMELO);
        Moedas_Linha(51,55,5);
        Cano(62,3);
        Moedas_Linha(71,75,8);

        Set(80,9,T_TIJOLO); Q(81,9,BI_VIDA); Set(82,9,T_TIJOLO);
        Plataforma_Pedra(86,93,7); Moedas_Linha(87,92,6);
        Cano(98,4);
        Plataforma_Pedra(102,107,5); Q(104,2,BI_FLOR);
        Moedas_Linha(111,115,8);

        Escada(120,4,1); Escada(127,4,-1);
        Moedas_Linha(123,125,7);
        Cano(134,3);
        Plataforma_Pedra(140,147,6); Moedas_Linha(141,146,5);
        Moedas_Linha(151,155,8);

        Set(160,9,T_TIJOLO); Q(161,9,BI_MOEDA);
        Q(162,9,BI_COGUMELO); Set(163,9,T_TIJOLO);
        Cano(170,3);
        Plataforma_Pedra(176,183,7); Moedas_Linha(177,182,6);
        Cano(187,2);

        static const int g[]={17,26,44,54,66,78,90,100,118,130,144,158,166,180,190};
        for(unsigned k=0;k<sizeof(g)/sizeof(g[0]);k++)
            Add_Inimigo(I_GOOMBA,(float)(g[k]*TILE),(float)((GROUND_ROW-1)*TILE));
        static const int kk[]={19,30,46,58,68,84,94,106,122,136,148,164,178,192,197};
        for(unsigned k=0;k<sizeof(kk)/sizeof(kk[0]);k++)
            Add_Inimigo(I_KOOPA,(float)(kk[k]*TILE),(float)((GROUND_ROW-2)*TILE));
        Add_Planta_Cano(22); Add_Planta_Cano(28); Add_Planta_Cano(62);
        Add_Planta_Cano(98); Add_Planta_Cano(134); Add_Planta_Cano(170);
    }
    else {
        Chao(0,24); Chao(28,54); Chao(58,86); Chao(90,118);
        Chao(122,150); Chao(154,211);

        Q(7,9,BI_FLOR);
        Set(11,9,T_TIJOLO); Q(12,9,BI_COGUMELO); Set(13,9,T_TIJOLO);
        Cano(18,3); Cano(22,4);
        Moedas_Linha(25,27,8);

        Plataforma_Pedra(31,36,8);
        Plataforma_Pedra(39,44,6);
        Plataforma_Pedra(47,52,4);
        Moedas_Linha(48,51,3);
        Q(41,3,BI_FLOR);
        Cano(53,3);
        Moedas_Linha(55,57,8);

        Set(62,9,T_TIJOLO); Q(63,9,BI_VIDA); Set(64,9,T_TIJOLO);
        Escada(68,6,1);
        Plataforma_Pedra(75,81,5); Q(78,2,BI_MOEDA);
        Moedas_Linha(76,80,4);
        Cano(84,4);
        Moedas_Linha(87,89,8);

        Escada(94,6,-1);
        Set(102,9,T_TIJOLO); Q(103,9,BI_COGUMELO);
        Q(104,9,BI_MOEDA); Set(105,9,T_TIJOLO);
        Plataforma_Pedra(109,115,6); Moedas_Linha(110,114,5);
        Cano(116,3);
        Moedas_Linha(119,121,8);

        Escada(126,5,1);
        Plataforma_Pedra(133,139,4); Q(136,1,BI_FLOR);
        Moedas_Linha(134,138,3);
        Cano(144,4);
        Moedas_Linha(151,153,8);

        Set(158,9,T_TIJOLO); Q(159,9,BI_VIDA);
        Q(160,9,BI_MOEDA); Set(161,9,T_TIJOLO);
        Escada(166,6,1); Escada(174,6,-1);
        Moedas_Linha(170,172,5);
        Cano(180,3);
        Q(185,9,BI_MOEDA); Set(186,9,T_TIJOLO); Q(187,9,BI_MOEDA);

        static const int g[]={14,20,33,42,50,60,66,77,82,96,106,112,124,135,146,156,168,182,190};
        for(unsigned k=0;k<sizeof(g)/sizeof(g[0]);k++)
            Add_Inimigo(I_GOOMBA,(float)(g[k]*TILE),(float)((GROUND_ROW-1)*TILE));
        static const int kk[]={16,23,35,44,52,64,72,80,88,98,108,114,128,138,148,160,172,184,196,198};
        for(unsigned k=0;k<sizeof(kk)/sizeof(kk[0]);k++)
            Add_Inimigo(I_KOOPA,(float)(kk[k]*TILE),(float)((GROUND_ROW-2)*TILE));
        Add_Planta_Cano(18); Add_Planta_Cano(22); Add_Planta_Cano(53);
        Add_Planta_Cano(84); Add_Planta_Cano(116); Add_Planta_Cano(144);
        Add_Planta_Cano(180);
    }

    Escada_Final();
}

/* ============================================================================
   [9] COLISAO
============================================================================ */

static bool Solida(int t){
    return (t==T_CHAO||t==T_TIJOLO||t==T_BLOCO_Q||t==T_BLOCO_USADO||
            t==T_PEDRA||t==T_CANO_TL||t==T_CANO_TR||t==T_CANO_BL||t==T_CANO_BR);
}

static int Cel(int c,int r){
    if(c<0||c>=WORLD_COLS) return T_VAZIO;
    if(r<0) return T_VAZIO;
    if(r>=ROWS) return T_VAZIO;
    return g_mapa[r][c];
}

static bool Ret_Solido(float x,float y,int w,int h,int* cc,int* cr){
    int c0=(int)(x/TILE);
    int c1=(int)((x+w-1)/TILE);
    int r0=(int)(y/TILE);
    int r1=(int)((y+h-1)/TILE);
    for(int r=r0;r<=r1;r++)
        for(int c=c0;c<=c1;c++)
            if(Solida(Cel(c,r))){ if(cc)*cc=c; if(cr)*cr=r; return true; }
    return false;
}

/* ============================================================================
   [10] BLOCOS E ITENS
============================================================================ */

static void Spawn_Item(int tipo,float x,float y){
    for(int i=0;i<MAX_ITENS;i++){
        if(g_itens[i].ativo) continue;
        g_itens[i].tipo=tipo;
        g_itens[i].x=x; g_itens[i].y=y;
        g_itens[i].vx=(tipo==IT_FLOR)?0:1.6f;
        g_itens[i].vy=0;
        g_itens[i].ativo=true;
        g_itens[i].saindo=(tipo==IT_FLOR)?24:20;
        g_itens[i].anim=0;
        return;
    }
}

static void Bater_Bloco(int c,int r){
    int t=Cel(c,r);
    if(t==T_BLOCO_Q){
        int item=g_bloco_item[r][c];
        g_mapa[r][c]=T_BLOCO_USADO;
        float bx=(float)(c*TILE), by=(float)(r*TILE);
        if(item==BI_MOEDA){
            moedas++; score+=200;
            Moeda_Pop(bx+TILE*0.5f,by-TILE*0.5f,200);
            Tocar(S_MOEDA,0);
        } else if(item==BI_COGUMELO){
            Spawn_Item(IT_COGUMELO,bx,by); Tocar(S_COGUMELO,1);
        } else if(item==BI_FLOR){
            Spawn_Item(IT_FLOR,bx,by); Tocar(S_COGUMELO,1);
        } else {
            Spawn_Item(IT_VIDA,bx,by); Tocar(S_COGUMELO,1);
        }
        Spawn_Parts(GX+bx-cam_x+TILE*0.5f,GY+by+TILE*0.5f,0xFFD040,6);
    }
    else if(t==T_TIJOLO){
        if(g_p.modo>M_PEQUENO){
            g_mapa[r][c]=T_VAZIO;
            score+=50;
            Tocar(S_QUEBRA,0);
            float bx=(float)(c*TILE), by=(float)(r*TILE);
            Spawn_Parts(GX+bx-cam_x+TILE*0.5f,GY+by+TILE*0.5f,
                        g_temas[fase_atual].terra_bloco,14);
            shake=3;
        } else Tocar(S_BATE,0);
    }
    else if(t==T_BLOCO_USADO||t==T_PEDRA||t==T_CHAO) Tocar(S_BATE,0);

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].ativo) continue;
        int ic=(int)((g_inim[i].x+TILE*0.5f)/TILE);
        int ir=(int)((g_inim[i].y+TILE)/TILE);
        if(ic==c && ir==r){
            g_inim[i].ativo=false;
            score+=100;
            Spawn_Parts(GX+g_inim[i].x-cam_x+TILE*0.5f,
                        GY+g_inim[i].y+TILE*0.5f,0xA06030,10);
            Tocar(S_PISAO,0);
        }
    }
}

static void Coletar_Moedas(void){
    int c0=(int)(g_p.x/TILE);
    int c1=(int)((g_p.x+g_p.w-1)/TILE);
    int r0=(int)(g_p.y/TILE);
    int r1=(int)((g_p.y+g_p.h-1)/TILE);
    for(int r=r0;r<=r1;r++)
        for(int c=c0;c<=c1;c++)
            if(Cel(c,r)==T_MOEDA){
                g_mapa[r][c]=T_VAZIO;
                moedas++; score+=200;
                Tocar(S_MOEDA,0);
                Moeda_Pop((float)(c*TILE+TILE*0.5f),(float)(r*TILE),200);
            }
}

/* ============================================================================
   [11] DANO E MORTE
============================================================================ */

static void Machucar(void){
    if(g_p.invenc>0 || morte_timer>0) return;
    flash=6;
    if(g_p.modo==M_FOGO){
        g_p.modo=M_GRANDE; g_p.invenc=INVENC_FRAMES;
        Tocar(S_CANO,1); Msg("PERDEU O FOGO"); return;
    }
    if(g_p.modo==M_GRANDE){
        g_p.modo=M_PEQUENO;
        Aplicar_Dimensoes();
        g_p.invenc=INVENC_FRAMES;
        Tocar(S_CANO,1); Msg("ENCOLHEU!");
        return;
    }
    Perder_Vida();
}

static void Perder_Vida(void){
    if(morte_timer>0) return;
    vidas--;
    morte_timer=MORTE_FRAMES;
    g_p.vy=-10.0f;
    g_p.vx=0;
    shake=12; flash=10;
    Parar_Celebracao();
    Tocar(S_MORTE,2);
}

/* ---------------------------------------------------------------------------
   [FIX v4.3] NASCIMENTO IDENTICO AO ORIGINAL v3.0
   
   y = (GROUND_ROW-1)*TILE, no_chao=false. A fisica aterra no primeiro
   frame. O jump_buf armado no main sobrevive a essa transicao.
--------------------------------------------------------------------------- */
static void Reiniciar_Posicao_Fase(void){
    g_p.x=3.0f*TILE;
    g_p.y=(float)((GROUND_ROW-1)*TILE);
    g_p.vx=0; g_p.vy=0;
    g_p.modo=M_PEQUENO;
    g_p.w=TILE-10; g_p.h=TILE-4;
    g_p.face=1;
    g_p.no_chao=false;
    g_p.invenc=60;
    g_p.vivo=true;
    cam_x=0;
    tempo_restante=Cfg_TempoFase(g_temas[fase_atual].tempo_inicial);
    tempo_cont=0;
    for(int i=0;i<MAX_ITENS;i++) g_itens[i].ativo=false;
    for(int i=0;i<MAX_TIROS;i++) g_tiros[i].vida=0;
    Montar_Fase(fase_atual);
    countdown=COUNT_FRAMES; count_num=3; count_vai_timer=0;
    Tocar(S_BIP,2);
}

static void Apos_Morte(void){
    if(vidas<=0){
        game_over=true;
        Tocar(S_GAMEOVER,2);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); Msg("NOVO RECORDE!"); }
        return;
    }
    Reiniciar_Posicao_Fase();
    Msg("VIDA PERDIDA");
}

/* ============================================================================
   [12] MOVIMENTO DO JOGADOR
   
   [FIX v4.3] IDENTICO AO ORIGINAL v3.0, linha a linha.
   Sem pulo_ant, sem deteccao interna. O jump_buf vem do main.
   A forca vem das CONSTANTES, nao da configuracao.
============================================================================ */

static void Aplicar_Dimensoes(void){
    int novo_h;
    if(g_p.modo==M_PEQUENO) novo_h=TILE-4;
    else if(k_agacha)       novo_h=TILE+6;
    else                    novo_h=TILE*2-6;

    if(novo_h!=g_p.h){
        float dif=(float)(novo_h-g_p.h);
        g_p.y -= dif;
        g_p.h=novo_h;
    }
    g_p.w=TILE-10;
}

static void Mover_Jogador(void){
    float alvo=0;
    if(k_esq) alvo-=1;
    if(k_dir) alvo+=1;
    if(alvo==0 && mouse_dir_frames>0) alvo=(float)mouse_dir;

    bool agachado_real = k_agacha && g_p.no_chao && g_p.modo!=M_PEQUENO;
    if(agachado_real) alvo=0;
    Aplicar_Dimensoes();

    float vmax = k_corre ? Cfg_VelCorrer() : Cfg_VelAndar();
    bool no_ar = !g_p.no_chao;
    float acel = no_ar ? ACEL*0.90f : ACEL;
    float grav = Cfg_Grav();

    float atrito_mul = (float)g_temas[fase_atual].atrito_pct / 100.0f;

    if(alvo!=0){
        g_p.vx += alvo*acel;
        if(g_p.vx> vmax) g_p.vx= vmax;
        if(g_p.vx<-vmax) g_p.vx=-vmax;
        g_p.face=(alvo>0)?1:-1;
        g_p.anim++;
    } else {
        float at = no_ar ? (ATRITO*0.35f) : (ATRITO*2.4f*atrito_mul);
        if(g_p.vx>0){ g_p.vx-=at; if(g_p.vx<0) g_p.vx=0; }
        if(g_p.vx<0){ g_p.vx+=at; if(g_p.vx>0) g_p.vx=0; }
    }

    if(g_p.no_chao) g_p.coyote=COYOTE;
    else if(g_p.coyote>0) g_p.coyote--;
    if(g_p.jump_buf>0) g_p.jump_buf--;

    /* ------------------------------------------------------------------
       PULO — constante sagrada do original, comparacao com VEL_ANDAR
       fixa (3.4f) para nao depender da configuracao.
    ------------------------------------------------------------------ */
    if(g_p.jump_buf>0 && g_p.coyote>0){
        float forca = (fabsf_(g_p.vx)>3.4f*0.9f) ? PULO_FORTE : PULO_FRACO;
        g_p.vy=forca;
        g_p.no_chao=false;
        g_p.pulando=true;
        g_p.coyote=0;
        g_p.jump_buf=0;
        Tocar(S_PULO,0);
    }

    if(g_p.pulando && !k_pulo && g_p.vy<0){
        g_p.vy*=PULO_CORTE;
        g_p.pulando=false;
    }
    if(g_p.vy>=0) g_p.pulando=false;

    g_p.vy+=grav;
    if(g_p.vy>QUEDA_MAX) g_p.vy=QUEDA_MAX;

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
    g_p.no_chao=false;
    if(Ret_Solido(g_p.x,ny,g_p.w,g_p.h,&cc,&cr)){
        if(g_p.vy>0){
            ny=(float)(cr*TILE-g_p.h);
            g_p.no_chao=true;
            g_p.vy=0;
        } else if(g_p.vy<0){
            ny=(float)((cr+1)*TILE);
            g_p.vy=0;
            Bater_Bloco(cc,cr);
        }
    }
    g_p.y=ny;

    if(g_p.y>ROWS*TILE+40) Perder_Vida();

    Coletar_Moedas();

    float alvo_cam=g_p.x-GW*0.38f;
    if(alvo_cam<cam_x) alvo_cam=cam_x;
    float max_cam=(float)(WORLD_COLS*TILE-GW);
    if(alvo_cam>max_cam) alvo_cam=max_cam;
    cam_x += (alvo_cam-cam_x)*0.22f;
    if(cam_x<0) cam_x=0;
    if(cam_x>max_cam) cam_x=max_cam;
}

/* ============================================================================
   [13] TIROS
============================================================================ */

static void Atirar(void){
    if(g_p.modo!=M_FOGO || g_p.tiro_cool>0) return;
    if(countdown>0) return;
    if(sm_no_menu) return;
    int ativos=0;
    for(int i=0;i<MAX_TIROS;i++) if(g_tiros[i].vida>0) ativos++;
    if(ativos>=2) return;

    for(int i=0;i<MAX_TIROS;i++){
        if(g_tiros[i].vida>0) continue;
        g_tiros[i].x=g_p.x+((g_p.face>0)?g_p.w:-6);
        g_tiros[i].y=g_p.y+g_p.h*0.35f;
        g_tiros[i].vx=g_p.face*6.4f;
        g_tiros[i].vy=-2.0f;
        g_tiros[i].vida=140;
        g_p.tiro_cool=16;
        Tocar(S_TIRO,0);
        return;
    }
}

static void Update_Tiros(void){
    if(g_p.tiro_cool>0) g_p.tiro_cool--;

    for(int i=0;i<MAX_TIROS;i++){
        if(g_tiros[i].vida<=0) continue;
        Tiro* t=&g_tiros[i];
        t->vida--;
        t->vy+=0.45f;
        if(t->vy>7.0f) t->vy=7.0f;

        float nx=t->x+t->vx;
        int cc,cr;
        if(Ret_Solido(nx,t->y,8,8,&cc,&cr)){ t->vida=0; continue; }
        t->x=nx;

        float ny=t->y+t->vy;
        if(Ret_Solido(t->x,ny,8,8,&cc,&cr)){
            if(t->vy>0){ t->y=(float)(cr*TILE-8); t->vy=-4.6f; }
            else { t->vida=0; continue; }
        } else t->y=ny;

        if(t->x<cam_x-40 || t->x>cam_x+GW+40) t->vida=0;

        for(int k=0;k<MAX_INIM;k++){
            Inimigo* e=&g_inim[k];
            if(!e->ativo || e->tipo==I_PLANTA) continue;
            if(fabsf_(e->x-t->x)<TILE*0.7f && fabsf_(e->y-t->y)<TILE*0.8f){
                e->ativo=false;
                t->vida=0;
                score+=200;
                Spawn_Parts(GX+e->x-cam_x+TILE*0.5f,GY+e->y+TILE*0.5f,0xFF8030,12);
                Tocar(S_PISAO,0);
                break;
            }
        }
    }
}

/* ============================================================================
   [14] INIMIGOS
============================================================================ */

static void Update_Inimigos(void){
    float grav=Cfg_Grav();

    for(int i=0;i<MAX_INIM;i++){
        Inimigo* e=&g_inim[i];
        if(!e->ativo) continue;
        if(e->x<cam_x-TILE*3 || e->x>cam_x+GW+TILE*6) continue;

        e->anim++;

        if(e->tipo==I_PLANTA){
            e->timer++;
            int c=(int)(e->x/TILE);
            int topo=0;
            for(int r=0;r<GROUND_ROW;r++)
                if(g_mapa[r][c]==T_CANO_TL){ topo=r; break; }

            float y_base=(float)(topo*TILE);
            float fase=(float)(e->timer%200);
            float off;
            if(fase<60)       off=-(fase/60.0f)*TILE;
            else if(fase<110) off=-TILE;
            else if(fase<170) off=-TILE+((fase-110)/60.0f)*TILE;
            else              off=0;

            if(fabsf_(g_p.x-e->x)<TILE*1.2f && off>-TILE*0.4f) off=0;
            e->y=y_base+off;

            if(morte_timer==0 && g_p.invenc==0){
                if(fabsf_((e->x+TILE*0.5f)-(g_p.x+g_p.w*0.5f)) < TILE*0.75f &&
                   fabsf_((e->y+TILE*0.5f)-(g_p.y+g_p.h*0.5f)) < (TILE+g_p.h)*0.45f)
                    Machucar();
            }
            continue;
        }

        e->vy+=grav;
        if(e->vy>QUEDA_MAX) e->vy=QUEDA_MAX;

        int eh=(e->tipo==I_KOOPA && e->estado>0)?(TILE-6):(TILE-2);
        int ew=TILE-6;

        float nx=e->x+e->vx;
        int cc,cr;
        if(Ret_Solido(nx,e->y,ew,eh,&cc,&cr)){
            if(e->vx>0) nx=(float)(cc*TILE-ew);
            else        nx=(float)((cc+1)*TILE);
            e->vx=-e->vx;
            e->dir=-e->dir;
            if(e->estado==2){ Tocar(S_BATE,0); shake=2; }
        }
        e->x=nx;

        float ny=e->y+e->vy;
        if(Ret_Solido(e->x,ny,ew,eh,&cc,&cr)){
            if(e->vy>0){ ny=(float)(cr*TILE-eh); e->vy=0; }
            else       { ny=(float)((cr+1)*TILE); e->vy=0; }
        }
        e->y=ny;

        if(e->y>ROWS*TILE+40){ e->ativo=false; continue; }

        if(e->estado==2){
            for(int k=0;k<MAX_INIM;k++){
                if(k==i||!g_inim[k].ativo) continue;
                Inimigo* o=&g_inim[k];
                if(o->tipo==I_PLANTA) continue;
                if(fabsf_(o->x-e->x)<TILE*0.7f && fabsf_(o->y-e->y)<TILE*0.8f){
                    o->ativo=false;
                    combo_casco++;
                    if(combo_casco>combo_max) combo_max=combo_casco;
                    int mult=combo_casco>4?4:combo_casco;
                    score+=100*(1<<mult);
                    Spawn_Parts(GX+o->x-cam_x+TILE*0.5f,GY+o->y+TILE*0.5f,0x40C060,12);
                    Tocar(S_CASCO,1);
                    if(combo_casco>1) Tocar(S_COMBO,1);
                }
            }
        }

        if(morte_timer>0 || g_p.invenc>0) continue;

        if(fabsf_((e->x+ew*0.5f)-(g_p.x+g_p.w*0.5f)) < (ew+g_p.w)*0.45f &&
           fabsf_((e->y+eh*0.5f)-(g_p.y+g_p.h*0.5f)) < (eh+g_p.h)*0.45f){

            bool pisando = (g_p.vy>0.8f) && ((g_p.y+g_p.h) - e->y < TILE*0.55f);

            if(pisando){
                g_p.vy = k_pulo ? -10.6f : -7.6f;
                if(e->tipo==I_GOOMBA){
                    e->ativo=false;
                    score+=100;
                    Spawn_Parts(GX+e->x-cam_x+TILE*0.5f,GY+e->y+TILE*0.5f,0xA06030,10);
                    Tocar(S_PISAO,0);
                } else {
                    if(e->estado==0){
                        e->estado=1; e->vx=0; e->timer=0;
                        e->y += TILE*0.5f;
                        Tocar(S_CASCO,0); score+=100;
                    } else if(e->estado==2){
                        e->estado=1; e->vx=0; e->timer=0;
                        Tocar(S_CASCO,0);
                    } else {
                        e->estado=2; combo_casco=0;
                        e->vx=(g_p.x+g_p.w*0.5f < e->x+ew*0.5f)?5.4f:-5.4f;
                        Tocar(S_CHUTE,0); score+=50;
                    }
                }
            }
            else if(e->estado==1){
                e->estado=2; combo_casco=0;
                e->vx=(g_p.x+g_p.w*0.5f < e->x+ew*0.5f)?5.4f:-5.4f;
                Tocar(S_CHUTE,0);
            }
            else Machucar();
        }

        if(e->estado==1){
            e->timer++;
            if(e->timer>360){
                e->estado=0;
                e->vx=-1.15f*Cfg_DifInimVel();
                e->dir=-1;
                e->y -= TILE*0.5f;
            }
        }
    }
}

/* ============================================================================
   [15] ITENS
============================================================================ */

static void Update_Itens(void){
    float grav=Cfg_Grav();

    for(int i=0;i<MAX_ITENS;i++){
        Item* it=&g_itens[i];
        if(!it->ativo) continue;
        it->anim++;

        if(it->saindo>0){
            it->saindo--;
            it->y -= (float)TILE/20.0f;
            continue;
        }

        if(it->tipo!=IT_FLOR){
            it->vy+=grav;
            if(it->vy>QUEDA_MAX) it->vy=QUEDA_MAX;

            int cc,cr;
            float nx=it->x+it->vx;
            if(Ret_Solido(nx,it->y,TILE-8,TILE-6,&cc,&cr)){
                if(it->vx>0) nx=(float)(cc*TILE-(TILE-8));
                else         nx=(float)((cc+1)*TILE);
                it->vx=-it->vx;
            }
            it->x=nx;

            float ny=it->y+it->vy;
            if(Ret_Solido(it->x,ny,TILE-8,TILE-6,&cc,&cr)){
                if(it->vy>0){ ny=(float)(cr*TILE-(TILE-6)); it->vy=0; }
                else        { ny=(float)((cr+1)*TILE); it->vy=0; }
            }
            it->y=ny;

            if(it->y>ROWS*TILE+40){ it->ativo=false; continue; }
        }

        if(fabsf_((it->x+TILE*0.5f)-(g_p.x+g_p.w*0.5f))<(TILE+g_p.w)*0.45f &&
           fabsf_((it->y+TILE*0.5f)-(g_p.y+g_p.h*0.5f))<(TILE+g_p.h)*0.45f){
            it->ativo=false;
            if(it->tipo==IT_COGUMELO){
                if(g_p.modo==M_PEQUENO){
                    g_p.modo=M_GRANDE; Aplicar_Dimensoes();
                    Tocar(S_CRESCER,1); Msg("CRESCEU!");
                } else {
                    Tocar(S_MOEDA,1);
                }
                score+=1000;
            } else if(it->tipo==IT_FLOR){
                g_p.modo=M_FOGO; Aplicar_Dimensoes();
                score+=1000; Tocar(S_FLOR,1); Msg("PODER DE FOGO!");
            } else {
                vidas++; if(vidas>CFG_VIDAS_MAX) vidas=CFG_VIDAS_MAX;
                Tocar(S_VIDA,2); Msg("VIDA EXTRA!");
            }
            Spawn_Parts(GX+it->x-cam_x+TILE*0.5f,GY+it->y+TILE*0.5f,0xFFFFFF,12);
            if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
        }
    }
}

/* ============================================================================
   [16] UPDATE GERAL
============================================================================ */

static void Update_Parts(void){
    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        p->x+=p->dx; p->y+=p->dy;
        p->dy+=0.22f; p->dx*=0.98f;
        p->vida--;
    }
    for(int i=0;i<MAX_MOEDAS_FX;i++){
        MoedaFX* m=&g_mfx[i];
        if(m->vida<=0) continue;
        m->y+=m->vy; m->vy+=0.42f;
        m->vida--;
    }
}

static void Checar_Bandeira(void){
    float bx=(float)(bandeira_x*TILE);
    if(g_p.x+g_p.w > bx && g_p.x < bx+TILE){
        fase_limpa=true;
        int bonus=(int)((GROUND_ROW*TILE - g_p.y)/TILE)*100;
        if(bonus<100) bonus=100;
        if(bonus>2000) bonus=2000;
        score += bonus + tempo_restante*50;
        fim_timer=FIM_FRAMES;
        if(fase_atual >= NUM_FASES-1){
            jogo_vencido=true;
            Iniciar_Celebracao();
            Msg("CAMPEAO DAS 8 FASES!");
        } else {
            jogo_vencido=false;
            Tocar(S_BANDEIRA,2);
            Msg("FASE CONCLUIDA!");
        }
        Spawn_Parts(GX+bx-cam_x+TILE*0.5f,GY+3*TILE,0xFFD700,24);
        if(score>hiscore){ hiscore=score; Salvar_Hiscore(); }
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

    if(mouse_dir_frames>0) mouse_dir_frames--;
    if(mouse_pulo_frames>0) mouse_pulo_frames--;
    if(count_vai_timer>0) count_vai_timer--;

    if(game_over||esperando||pausado) return;

    if(fase_limpa){
        if(fim_timer>0){
            fim_timer--;
            if(fim_timer%25==0 && !jogo_vencido){
                Spawn_Parts(GX+(bandeira_x*TILE)-cam_x+16,GY+4*TILE,0x50E080,8);
            }
            if(fim_timer==0 && !jogo_vencido && fase_atual<NUM_FASES-1){
                Iniciar_Fase(fase_atual+1);
                return;
            }
        }
        g_p.x += 2.0f;
        g_p.vy += Cfg_Grav();
        float ny=g_p.y+g_p.vy;
        int cc,cr;
        if(Ret_Solido(g_p.x,ny,g_p.w,g_p.h,&cc,&cr)){
            g_p.y=(float)(cr*TILE-g_p.h); g_p.vy=0;
        } else g_p.y=ny;
        float alvo=g_p.x-GW*0.38f;
        float mx=(float)(WORLD_COLS*TILE-GW);
        if(alvo>mx) alvo=mx;
        if(alvo>cam_x) cam_x+=(alvo-cam_x)*0.2f;
        return;
    }

    if(morte_timer>0){
        morte_timer--;
        g_p.vy+=Cfg_Grav()*0.7f;
        g_p.y+=g_p.vy;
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

    tempo_cont++;
    if(tempo_cont>=24){
        tempo_cont=0;
        tempo_restante--;
        if(tempo_restante<=0){ tempo_restante=0; Perder_Vida(); }
        else if(tempo_restante==100) Msg("TEMPO ACABANDO!");
    }

    Mover_Jogador();
    Update_Tiros();
    Update_Inimigos();
    Update_Itens();
    Checar_Bandeira();

    if(moedas>=100){
        moedas-=100;
        vidas++; if(vidas>CFG_VIDAS_MAX) vidas=CFG_VIDAS_MAX;
        Tocar(S_VIDA,2);
        Msg("100 MOEDAS: VIDA EXTRA!");
    }
}

/* ============================================================================
   [17] CENARIO — CEU COM ATMOSFERA
============================================================================ */

static void Draw_Nuvem(int bx,int by,int w,uint32_t cor,uint32_t sombra,int tipo){
    int h=w*30/100; if(h<5) h=5;
    int limite = GY + GROUND_ROW*TILE - 30;
    /* [v4.4] a nuvem so aparece quando cabe inteira na arena:
       nunca fica cortada pela moldura. */
    if(bx<GX || bx+w>GX+GW || by<GY || by+h>limite) return;

    #define NB(x,y,ww,hh,c) do{ \
        int _x=(x),_y=(y),_w=(ww),_h=(hh); \
        if(_w<1)_w=1; if(_h<1)_h=1; \
        if(_x<GX){_w-=(GX-_x);_x=GX;} \
        if(_y<GY){_h-=(GY-_y);_y=GY;} \
        if(_x+_w>GX+GW)_w=(GX+GW)-_x; \
        if(_y+_h>limite)_h=limite-_y; \
        if(_w>0&&_h>0) graphics_fill_rect(_x,_y,_w,_h,(c)); \
    }while(0)

    if(tipo==0){
        NB(bx,          by+h*55/100, w,        h*45/100, cor);
        NB(bx+w*12/100, by+h*25/100, w*32/100, h*45/100, cor);
        NB(bx+w*48/100, by,          w*36/100, h*70/100, cor);
        NB(bx+w*6/100,  by+h*88/100, w*88/100, h*14/100, sombra);
    } else if(tipo==1){
        NB(bx,          by+h*50/100, w,        h*50/100, cor);
        NB(bx+w*8/100,  by+h*20/100, w*24/100, h*45/100, cor);
        NB(bx+w*36/100, by,          w*28/100, h*65/100, cor);
        NB(bx+w*66/100, by+h*22/100, w*26/100, h*45/100, cor);
        NB(bx+w*5/100,  by+h*90/100, w*90/100, h*12/100, sombra);
    } else {
        NB(bx,          by+h*45/100, w,        h*55/100, cor);
        NB(bx+w*22/100, by,          w*52/100, h*65/100, cor);
        NB(bx+w*10/100, by+h*88/100, w*80/100, h*14/100, sombra);
    }
    #undef NB
}

static void Draw_Sol(int cx,int cy,int raio,uint32_t nucleo,uint32_t halo,int raios){
    int limite = GY + GROUND_ROW*TILE - 40;
    for(int k=4;k>=1;k--){
        int rr=raio+k*raio/3;
        int pct=12+(4-k)*10;
        uint32_t hc=Mistura(halo,nucleo,pct);
        for(int yy=-rr;yy<=rr;yy++){
            int dy=yy<0?-yy:yy;
            int t=(rr>0)?(dy*100/rr):0;
            int hw=rr-(t*t*rr)/10000;
            if(hw<1) continue;
            int py=cy+yy;
            if(py<GY||py>=limite) continue;
            int xa=cx-hw,xb=cx+hw;
            if(xb<GX||xa>GX+GW) continue;
            if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
            if(xb>xa) graphics_fill_rect(xa,py,xb-xa,1,hc);
        }
    }
    for(int yy=-raio;yy<=raio;yy++){
        int dy=yy<0?-yy:yy;
        int t=(raio>0)?(dy*100/raio):0;
        int hw=raio-(t*t*raio)/10000;
        if(hw<1) continue;
        int py=cy+yy;
        if(py<GY||py>=limite) continue;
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
            if(px<GX||px>=GX+GW||py<GY||py>=limite) continue;
            graphics_fill_rect(px-1,py-1,3,3,Mistura(nucleo,halo,40));
        }
    }
}

static void Draw_Lua(int cx,int cy,int raio){
    int limite = GY + GROUND_ROW*TILE - 40;
    for(int yy=-raio;yy<=raio;yy++){
        int dy=yy<0?-yy:yy;
        int t=(raio>0)?(dy*100/raio):0;
        int hw=raio-(t*t*raio)/10000;
        if(hw<1) continue;
        int py=cy+yy;
        if(py<GY||py>=limite) continue;
        int xa=cx-hw,xb=cx+hw;
        if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
        if(xb>xa) graphics_fill_rect(xa,py,xb-xa,1,0xE8E8DC);
    }
    graphics_fill_rect(cx-raio/3,cy-raio/4,raio/4,raio/4,0xC8C8BC);
    graphics_fill_rect(cx+raio/5,cy+raio/6,raio/3,raio/5,0xD0D0C4);
    graphics_fill_rect(cx-raio/6,cy+raio/3,raio/5,raio/6,0xC4C4B8);
}

static void Draw_Ave(int bx,int by,int tam,uint32_t cor,float fase){
    if(bx<GX-20||bx>GX+GW+20) return;
    int limite = GY + GROUND_ROW*TILE - 40;
    int flap=(int)(msin(fase)*3.0f);
    for(int k=0;k<tam;k++){
        int px=bx-k, py=by-(k*flap)/(tam>0?tam:1);
        if(px<GX||px>=GX+GW||py<GY||py>=limite) continue;
        graphics_fill_rect(px,py,2,1,cor);
    }
    for(int k=0;k<tam;k++){
        int px=bx+k, py=by-(k*flap)/(tam>0?tam:1);
        if(px<GX||px>=GX+GW||py<GY||py>=limite) continue;
        graphics_fill_rect(px,py,2,1,cor);
    }
    if(bx>=GX&&bx<GX+GW&&by>=GY&&by<limite)
        graphics_fill_rect(bx,by,2,2,cor);
}

static void Draw_Prop_Fundo(int bx,int by,int tipo,uint32_t cor_base){
    if(bx<GX-60||bx>GX+GW+60) return;
    int limite = GY+GROUND_ROW*TILE;

    #define PF(x,y,w,h,c) do{ \
        int _x=(x),_y=(y),_w=(w),_h=(h); \
        if(_w<1)_w=1; if(_h<1)_h=1; \
        if(_x<GX){_w-=(GX-_x);_x=GX;} \
        if(_y<GY){_h-=(GY-_y);_y=GY;} \
        if(_x+_w>GX+GW)_w=(GX+GW)-_x; \
        if(_y+_h>limite+4)_h=(limite+4)-_y; \
        if(_w>0&&_h>0) graphics_fill_rect(_x,_y,_w,_h,(c)); \
    }while(0)

    if(tipo==0){
        PF(bx+18,by-22,8,22,0x584030);
        PF(bx+18,by-22,4,22,0x785844);
        PF(bx+4, by-40,40,14,Shade(cor_base,-10));
        PF(bx+8, by-48,32,12,cor_base);
        PF(bx+14,by-54,20,10,Shade(cor_base,20));
        PF(bx+8, by-46,12,6,Shade(cor_base,32));
    }
    else if(tipo==1){
        PF(bx+18,by-40,10,40,0x2C7838);
        PF(bx+19,by-40,4,38,0x48A054);
        PF(bx+8, by-28,10,6,0x2C7838);
        PF(bx+8, by-34,6,10,0x348C44);
        PF(bx+28,by-32,10,6,0x2C7838);
        PF(bx+32,by-40,6,14,0x20642C);
    }
    else if(tipo==2){
        PF(bx+20,by-14,7,14,0x503828);
        for(int k=0;k<5;k++){
            int w=8+k*7;
            int yy=by-46+k*7;
            uint32_t pc=(k%2==0)?0x1C5830:0x287440;
            PF(bx+24-w/2,yy,w,7,pc);
            if(g_temas[fase_atual].cume_nevado && k<2)
                PF(bx+24-w/2,yy,w,2,0xE8F4FF);
        }
    }
    else if(tipo==3){
        for(int s=0;s<7;s++){
            int sx=bx+20+s*2;
            int sy=by-8-s*7;
            PF(sx,sy,6,8,(s%2==0)?0x6E5640:0x886C52);
        }
        int tx=bx+34, ty=by-56;
        PF(tx-4,ty-2,12,5,0x483820);
        PF(tx-22,ty+2,20,4,0x389840);
        PF(tx+4, ty+2,20,4,0x389840);
        PF(tx-18,ty-3,16,4,0x4CB050);
        PF(tx+4, ty-3,16,4,0x4CB050);
        PF(tx-6, ty-8,14,6,0x58C860);
    }
    else {
        PF(bx+22,by-52,5,52,0x708098);
        PF(bx+22,by-52,16,4,0x90A0B8);
        PF(bx+34,by-48,7,4,0xFFE880);
        if(g_temas[fase_atual].ceu_tipo==CEU_NOITE ||
           g_temas[fase_atual].ceu_tipo==CEU_CHUVA){
            PF(bx+32,by-50,11,8,0x605830);
            PF(bx+34,by-48,7,4,0xFFF0A0);
        }
    }
    #undef PF
}

/* [v4.4] ceu e precipitacao: recorte total (faiscas, relampago, flocos) */
#define graphics_fill_rect ClipRect
static void Draw_Ceu(void){
    const TemaFase* T=&g_temas[fase_atual];
    int ct=T->ceu_tipo;
    int linha_chao = GY + GROUND_ROW*TILE;
    int ceu_h = linha_chao - GY;

    /* engine: gradiente continuo com dither Bayer — acabaram as 10 faixas */
    gfx_vgrad3(GX,GY,GW,ceu_h, T->ceu_topo,
           Mistura(T->ceu_topo,T->ceu_base,50), T->ceu_base);

    if(!Cfg.atmosfera){
        /* so montanhas e vegetacao estaticas */
    }
    else if(ct==CEU_NOITE){
        for(int i=0;i<g_n_est;i++){
            int f=g_est[i].fase;
            int b=g_est[i].brilho+(int)(msin((float)f*2.0f*M_PI_F/240.0f)*35.0f);
            if(b<20)b=20; if(b>100)b=100;
            uint32_t ec=Mistura(0x101828,0xFFFFFF,b);
            int px=GX+(int)g_est[i].x, py=GY+(int)g_est[i].y;
            if(px<GX||px>=GX+GW||py<GY||py>=linha_chao-30) continue;
            int sz=(b>75)?2:1;
            graphics_fill_rect(px,py,sz,sz,ec);
            if(b>88 && px+2<GX+GW && py+2<linha_chao-30){
                uint32_t fr=Mistura(ec,0x101828,50);
                graphics_fill_rect(px-1,py,1,1,fr);
                graphics_fill_rect(px+2,py,1,1,fr);
                graphics_fill_rect(px,py-1,1,1,fr);
                graphics_fill_rect(px,py+2,1,1,fr);
            }
        }
        Draw_Lua(GX+GW*78/100, GY+50, 20);
    }
    else if(ct==CEU_SOL){
        Draw_Sol(GX+GW*72/100, GY+56, 26, 0xFFF4C0, 0xFFD060, 1);
        for(int i=0;i<g_n_nuv;i++){
            uint32_t nc=Mistura(T->nuvem_cor,T->ceu_base,35);
            Draw_Nuvem(GX+(int)g_nuv[i].x, GY+(int)g_nuv[i].y,
                       (int)(g_nuv[i].w*0.7f), nc,
                       Mistura(nc,T->ceu_base,45), g_nuv[i].tipo);
        }
    }
    else if(ct==CEU_POEIRA){
        Draw_Sol(GX+GW*26/100, GY+100, 22, 0xFFC878, 0xE07838, 0);
        for(int k=0;k<5;k++){
            int yy=GY+130+k*13;
            if(yy>=linha_chao-20) break;
            uint32_t pc=Mistura(T->ceu_base,0xD8A060,22+k*6);
            int off=(int)(cam_x*0.05f+(float)k*40.0f)%90;
            for(int bx=GX-off;bx<GX+GW;bx+=90){
                int xa=bx,xb=bx+54;
                if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
                if(xb>xa) graphics_fill_rect(xa,yy,xb-xa,3,pc);
            }
        }
        for(int i=0;i<g_n_ave;i++)
            Draw_Ave(GX+(int)g_ave[i].x,GY+(int)g_ave[i].y,
                     g_ave[i].tam,0x40281C,g_ave[i].fase);
    }
    else if(ct==CEU_TROPICAL){
        Draw_Sol(GX+GW*80/100, GY+44, 20, 0xFFFFD8, 0xFFE890, 1);
        for(int i=0;i<g_n_nuv;i++)
            Draw_Nuvem(GX+(int)g_nuv[i].x, GY+(int)g_nuv[i].y,
                       (int)(g_nuv[i].w*0.85f), T->nuvem_cor,
                       T->nuvem_sombra, g_nuv[i].tipo);
        for(int i=0;i<g_n_ave;i++)
            Draw_Ave(GX+(int)g_ave[i].x,GY+(int)g_ave[i].y,
                     g_ave[i].tam,0xF8F8FF,g_ave[i].fase);
    }
    else if(ct==CEU_NEVE){
        for(int i=0;i<6;i++){
            int bx=GX+((i*128-(int)(cam_x*0.20f))%(GW+180));
            if(bx<GX-100) bx+=GW+180;
            int by=GY+12+(i*23)%60;
            uint32_t nc=Mistura(T->nuvem_cor,T->ceu_topo,25);
            Draw_Nuvem(bx,by,72+(i%3)*18,nc,
                       Mistura(nc,T->ceu_topo,40),i%3);
        }
    }
    else if(ct==CEU_CHUVA){
        for(int i=0;i<8;i++){
            int bx=GX+((i*104-(int)(cam_x*0.24f))%(GW+200));
            if(bx<GX-110) bx+=GW+200;
            int by=GY+6+(i*17)%54;
            uint32_t nc=Mistura(T->nuvem_cor,T->ceu_topo,30);
            Draw_Nuvem(bx,by,86+(i%3)*22,nc,
                       Mistura(nc,0x100818,45),i%3);
        }
        if(g_relampago>0){
            uint32_t fc=(g_relampago%2)?0x6058A0:0x8880C8;
            int fh=ceu_h*45/100;
            graphics_fill_rect(GX,GY,GW,fh,Mistura(T->ceu_topo,fc,55));
            int rx=GX+GW*30/100+(tick*7)%200;
            int ry=GY+10;
            for(int k=0;k<7;k++){
                int sy=ry+k*11;
                if(sy>=linha_chao-30) break;
                int sx=rx+((k%2)?7:-7);
                if(sx>=GX&&sx<GX+GW) graphics_fill_rect(sx,sy,3,11,0xF0F0FF);
                rx=sx;
            }
        }
    }
    else {
        for(int i=0;i<g_n_nuv;i++)
            Draw_Nuvem(GX+(int)g_nuv[i].x, GY+(int)g_nuv[i].y,
                       (int)g_nuv[i].w, T->nuvem_cor, T->nuvem_sombra,
                       g_nuv[i].tipo);
        if(ct==CEU_ALPINO){
            for(int i=0;i<g_n_ave;i++)
                Draw_Ave(GX+(int)g_ave[i].x,GY+(int)g_ave[i].y,
                         g_ave[i].tam,0x28303C,g_ave[i].fase);
        }
    }

    /* montanhas ao fundo */
    {
        int off2=(int)(cam_x*0.45f);
        int degraus=7+(fase_atual%2)*2;
        for(int k=0;k<8;k++){
            int bx=GX+((k*300-off2)%(GW+320));
            if(bx<GX-140) bx+=GW+320;
            int alt_base=8+(k%3)*2;
            int w_topo=24, w_base=128;
            int denom=(degraus>1)?(degraus-1):1;
            for(int s=0;s<degraus;s++){
                int w=w_topo+((w_base-w_topo)*s)/denom;
                int dx=(w_base-w)/2;
                int yy=linha_chao-(degraus-s)*alt_base;
                if(yy<GY) continue;
                uint32_t cc=(s==0)?Shade(T->colina_cor,18)
                                  :Shade(T->colina_cor,-s*4);
                int xa=bx+dx, xb=xa+w;
                if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
                if(xb>xa) graphics_fill_rect(xa,yy,xb-xa,alt_base,cc);
                if(T->cume_nevado && s==0){
                    int na=bx+dx, nb=na+w;
                    if(na<GX)na=GX; if(nb>GX+GW)nb=GX+GW;
                    if(nb>na) graphics_fill_rect(na,yy,nb-na,3,0xF0F8FF);
                }
            }
        }
        if(Cfg.atmosfera && (ct==CEU_ALPINO || ct==CEU_POEIRA)){
            uint32_t nc=Mistura(T->colina_cor,T->ceu_base,45);
            for(int k=0;k<3;k++){
                int yy=linha_chao-16-k*9;
                if(yy<GY) continue;
                int off=(int)(cam_x*0.30f+(float)k*30.0f)%70;
                for(int bx=GX-off;bx<GX+GW;bx+=70){
                    int xa=bx,xb=bx+44;
                    if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
                    if(xb>xa) graphics_fill_rect(xa,yy,xb-xa,3,nc);
                }
            }
        }
    }

    /* vegetacao de fundo */
    {
        int off3=(int)(cam_x*0.70f);
        int spacing = (T->prop_tipo==3)?200:170;
        for(int k=0;k<12;k++){
            int bx=GX+((k*spacing-off3)%(GW+spacing+40));
            if(bx<GX-70) bx+=GW+spacing+40;
            Draw_Prop_Fundo(bx, linha_chao, T->prop_tipo, T->arbusto_cor);
        }
        for(int k=0;k<14;k++){
            int bx=GX+((k*130-off3)%(GW+180));
            if(bx<GX-60) bx+=GW+180;
            int by=linha_chao-12;
            uint32_t vc=T->arbusto_cor;
            int xa,xb;
            xa=bx; xb=bx+46;
            if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
            if(xb>xa){
                graphics_fill_rect(xa,by+6,xb-xa,6,vc);
                graphics_fill_rect(xa,by+11,xb-xa,2,Shade(vc,-40));
            }
            xa=bx+8; xb=bx+34;
            if(xa<GX)xa=GX; if(xb>GX+GW)xb=GX+GW;
            if(xb>xa) graphics_fill_rect(xa,by+1,xb-xa,6,Shade(vc,20));
        }
    }
}

static void Render_Precipitacao(void){
    if(!Cfg.atmosfera) return;
    int ct=g_temas[fase_atual].ceu_tipo;

    if(ct==CEU_NEVE){
        for(int i=0;i<g_n_flo;i++){
            int px=GX+(int)g_flo[i].x, py=GY+(int)g_flo[i].y;
            if(px<GX||px>=GX+GW||py<GY||py>=GY+GH) continue;
            int t=g_flo[i].tam;
            uint32_t fc=(g_flo[i].camada==0)?0xC8D8E8:
                        (g_flo[i].camada==1)?0xE8F0F8:0xFFFFFF;
            graphics_fill_rect(px,py,t,t,fc);
            if(t>=3 && px+1<GX+GW && py+1<GY+GH){
                graphics_fill_rect(px-1,py+1,1,1,fc);
                graphics_fill_rect(px+t,py+1,1,1,fc);
                graphics_fill_rect(px+1,py-1,1,1,fc);
                graphics_fill_rect(px+1,py+t,1,1,fc);
            }
        }
    }
    else if(ct==CEU_CHUVA){
        uint32_t pc=0xA8B8D8;
        for(int i=0;i<g_n_pin;i++){
            int px=GX+(int)g_pin[i].x, py=GY+(int)g_pin[i].y;
            int comp=g_pin[i].comp;
            for(int k=0;k<comp;k++){
                int sx=px-k/3, sy=py+k;
                if(sx<GX||sx>=GX+GW||sy<GY||sy>=GY+GH) continue;
                graphics_fill_rect(sx,sy,1,1,pc);
            }
        }
        for(int k=0;k<10;k++){
            int sx=GX+((tick*13+k*67)%GW);
            int sy=GY+GH-8-(k%4)*3;
            if((tick+k)%7<3) graphics_fill_rect(sx,sy,2,1,0xC0CCE0);
        }
    }
}
#undef graphics_fill_rect

/* [v4.4] tiles e relva: todo o desenho passa pelo recorte da arena */
#define graphics_fill_rect ClipRect
#define Borda ClipBorda
static void Draw_Grama(int px,int py,int c){
    if(Solida(Cel(c,GROUND_ROW-1))) return;
    const TemaFase* T=&g_temas[fase_atual];

    graphics_fill_rect(px,py,TILE,GRAMA_H,T->grama_topo);
    graphics_fill_rect(px,py,TILE,2,T->grama_clara);
    graphics_fill_rect(px,py+GRAMA_H-1,TILE,1,T->grama_borda);

    if(T->ceu_tipo==CEU_NEVE) return;

    unsigned h=(unsigned)c*2654435761u;
    for(int k=0;k<4;k++){
        int ox=(int)((h>>(k*5))&0x7);
        int tx=px+3+k*7+(ox%3);
        int th=2+(int)((h>>(k*3+2))&0x3);
        if(tx+2>px+TILE) continue;
        graphics_fill_rect(tx,py-th,2,th,T->grama_clara);
    }
}

static void Draw_Tile(int t,int px,int py,int c,int r){
    const TemaFase* T=&g_temas[fase_atual];
    bool molhado = (T->ceu_tipo==CEU_CHUVA);

    switch(t){
        case T_CHAO:
            graphics_fill_rect(px,py,TILE,TILE,T->terra_base);
            graphics_fill_rect(px,py,TILE,4,T->terra_clara);
            graphics_fill_rect(px,py+TILE-4,TILE,4,T->terra_escura);
            graphics_fill_rect(px+2,py+6,12,10,T->terra_bloco);
            graphics_fill_rect(px+18,py+6,12,10,T->terra_bloco);
            graphics_fill_rect(px+2,py+20,12,8,T->terra_bloco);
            graphics_fill_rect(px+18,py+20,12,8,T->terra_bloco);
            if(r==GROUND_ROW) Draw_Grama(px,py,c);
            break;
        case T_TIJOLO:{
            uint32_t base = molhado? 0x904828 : 0xC05828;
            graphics_fill_rect(px,py,TILE,TILE,base);
            graphics_fill_rect(px,py,TILE,3,Shade(base,32));
            graphics_fill_rect(px,py+14,TILE,2,Shade(base,-40));
            graphics_fill_rect(px+15,py+2,2,12,Shade(base,-40));
            graphics_fill_rect(px+7,py+17,2,13,Shade(base,-40));
            graphics_fill_rect(px+23,py+17,2,13,Shade(base,-40));
            break;}
        case T_BLOCO_Q:{
            int pulso=(tick/12)%3;
            uint32_t base=(pulso==0)?0xE0A020:((pulso==1)?0xF0B830:0xD09018);
            graphics_fill_rect(px,py,TILE,TILE,base);
            graphics_fill_rect(px,py,TILE,3,Shade(base,50));
            graphics_fill_rect(px,py+TILE-3,TILE,3,Shade(base,-50));
            Borda(px,py,TILE,TILE,0x603010);
            graphics_fill_rect(px+12,py+8,8,3,0x603010);
            graphics_fill_rect(px+18,py+11,3,5,0x603010);
            graphics_fill_rect(px+14,py+15,5,3,0x603010);
            graphics_fill_rect(px+14,py+21,4,4,0x603010);
            break;}
        case T_BLOCO_USADO:
            graphics_fill_rect(px,py,TILE,TILE,0x906030);
            graphics_fill_rect(px,py,TILE,3,0xB08050);
            graphics_fill_rect(px,py+TILE-3,TILE,3,0x604020);
            Borda(px,py,TILE,TILE,0x503010);
            break;
        case T_PEDRA:
            graphics_fill_rect(px,py,TILE,TILE,T->pedra_base);
            graphics_fill_rect(px,py,TILE,3,T->pedra_clara);
            graphics_fill_rect(px,py+TILE-3,TILE,3,T->pedra_escura);
            graphics_fill_rect(px+4,py+6,8,8,Shade(T->pedra_base,-18));
            graphics_fill_rect(px+20,py+18,8,8,Shade(T->pedra_base,-18));
            if(T->ceu_tipo==CEU_NEVE)
                graphics_fill_rect(px+2,py+3,TILE-4,1,0xF0F8FF);
            break;
        case T_CANO_TL:
            graphics_fill_rect(px,py,TILE,TILE,T->cano_base);
            graphics_fill_rect(px,py,TILE,6,Shade(T->cano_base,32));
            graphics_fill_rect(px,py,4,TILE,T->cano_claro);
            graphics_fill_rect(px,py+6,TILE,2,T->cano_escuro);
            break;
        case T_CANO_TR:
            graphics_fill_rect(px,py,TILE,TILE,T->cano_base);
            graphics_fill_rect(px,py,TILE,6,Shade(T->cano_base,32));
            graphics_fill_rect(px+TILE-4,py,4,TILE,T->cano_escuro);
            graphics_fill_rect(px,py+6,TILE,2,T->cano_escuro);
            break;
        case T_CANO_BL:
            graphics_fill_rect(px+3,py,TILE-3,TILE,T->cano_base);
            graphics_fill_rect(px+3,py,4,TILE,T->cano_claro);
            break;
        case T_CANO_BR:
            graphics_fill_rect(px,py,TILE-3,TILE,T->cano_base);
            graphics_fill_rect(px+TILE-7,py,4,TILE,T->cano_escuro);
            break;
        case T_MOEDA:{
            int f=(tick/8)%4;
            int w=(f==0)?10:((f==2)?4:7);
            int ox=(TILE-w)/2;
            graphics_fill_rect(px+ox,py+8,w,16,0xFFD020);
            graphics_fill_rect(px+ox,py+8,w,3,0xFFF080);
            if(w>5) graphics_fill_rect(px+ox+2,py+12,w-4,8,0xC09010);
            break;}
        case T_MASTRO:
            graphics_fill_rect(px+TILE/2-2,py,4,TILE,0xC0C0C8);
            graphics_fill_rect(px+TILE/2-2,py,2,TILE,0xE8E8F0);
            break;
        case T_TOPO:
            graphics_fill_rect(px+TILE/2-5,py+8,10,10,0x40E040);
            graphics_fill_rect(px+TILE/2-2,py+18,4,TILE-18,0xC0C0C8);
            break;
        default: break;
    }
}
#undef Borda
#undef graphics_fill_rect

/* ============================================================================
   [18] SPRITES
============================================================================ */

/* [v4.4] sprites recortados pela arena */
#define graphics_fill_rect ClipRect
static void Draw_Mario(int px,int py){
    if(g_p.invenc>0 && (tick/3)%2==0) return;

    bool grande=(g_p.modo!=M_PEQUENO);
    bool agachado = grande && k_agacha && g_p.no_chao;

    uint32_t roupa   = (g_p.modo==M_FOGO)?0xF0F0F0:Cfg_CorRoupa();
    uint32_t macacao = (g_p.modo==M_FOGO)?0xE02020:Cfg_CorMacacao();
    uint32_t pele=0xFFC090;
    uint32_t sapato=0x603010;

    int passo=(g_p.anim/5)%2;
    bool andando=(fabsf_(g_p.vx)>0.4f && g_p.no_chao);
    bool no_ar=!g_p.no_chao;

    if(!grande){
        int bx=px+4, by=py;
        graphics_fill_rect(bx+2,by+2,16,6,roupa);
        graphics_fill_rect(bx,by+5,20,3,roupa);
        graphics_fill_rect(bx+3,by+8,14,7,pele);
        int ex=(g_p.face>0)?bx+11:bx+5;
        graphics_fill_rect(ex,by+10,3,3,0x201010);
        graphics_fill_rect(bx+4,by+13,12,2,0x603010);
        graphics_fill_rect(bx+2,by+15,16,7,roupa);
        graphics_fill_rect(bx+4,by+18,12,5,macacao);
        graphics_fill_rect(bx+6,by+17,2,2,0xFFD020);
        graphics_fill_rect(bx+12,by+17,2,2,0xFFD020);
        if(no_ar){
            graphics_fill_rect(bx-1,by+14,4,5,pele);
            graphics_fill_rect(bx+17,by+14,4,5,pele);
            graphics_fill_rect(bx+2,by+22,7,4,sapato);
            graphics_fill_rect(bx+11,by+22,7,4,sapato);
        } else if(andando&&passo){
            graphics_fill_rect(bx,by+22,8,4,sapato);
            graphics_fill_rect(bx+12,by+21,7,4,sapato);
        } else {
            graphics_fill_rect(bx+2,by+22,7,4,sapato);
            graphics_fill_rect(bx+11,by+22,7,4,sapato);
        }
    }
    else if(agachado){
        int bx=px+4, by=py+4;
        graphics_fill_rect(bx+2,by,16,6,roupa);
        graphics_fill_rect(bx,by+4,20,3,roupa);
        graphics_fill_rect(bx+3,by+7,14,8,pele);
        int ex=(g_p.face>0)?bx+11:bx+5;
        graphics_fill_rect(ex,by+9,3,3,0x201010);
        graphics_fill_rect(bx+2,by+15,16,10,macacao);
        graphics_fill_rect(bx-2,by+16,5,7,pele);
        graphics_fill_rect(bx+17,by+16,5,7,pele);
        graphics_fill_rect(bx,by+25,9,5,sapato);
        graphics_fill_rect(bx+11,by+25,9,5,sapato);
    }
    else {
        int bx=px+4, by=py;
        graphics_fill_rect(bx+2,by+2,16,7,roupa);
        graphics_fill_rect(bx,by+6,20,4,roupa);
        graphics_fill_rect(bx+3,by+10,14,10,pele);
        int ex=(g_p.face>0)?bx+11:bx+5;
        graphics_fill_rect(ex,by+13,3,4,0x201010);
        graphics_fill_rect(bx+4,by+18,12,2,0x603010);
        graphics_fill_rect(bx+2,by+21,16,14,roupa);
        graphics_fill_rect(bx+4,by+26,12,12,macacao);
        graphics_fill_rect(bx+5,by+24,3,3,0xFFD020);
        graphics_fill_rect(bx+12,by+24,3,3,0xFFD020);
        graphics_fill_rect(bx+4,by+38,12,10,macacao);
        if(no_ar){
            graphics_fill_rect(bx-2,by+22,5,9,pele);
            graphics_fill_rect(bx+17,by+22,5,9,pele);
            graphics_fill_rect(bx+1,by+48,8,6,sapato);
            graphics_fill_rect(bx+11,by+46,8,6,sapato);
        } else if(andando&&passo){
            graphics_fill_rect(bx-1,by+24,5,9,pele);
            graphics_fill_rect(bx+16,by+26,5,9,pele);
            graphics_fill_rect(bx,by+48,9,6,sapato);
            graphics_fill_rect(bx+12,by+46,8,6,sapato);
        } else {
            graphics_fill_rect(bx-1,by+26,5,9,pele);
            graphics_fill_rect(bx+16,by+26,5,9,pele);
            graphics_fill_rect(bx+1,by+48,8,6,sapato);
            graphics_fill_rect(bx+11,by+48,8,6,sapato);
        }
    }
}

static void Draw_Inimigo(Inimigo* e,int px,int py){
    int ct=g_temas[fase_atual].ceu_tipo;

    if(e->tipo==I_GOOMBA){
        int bal=(e->anim/8)%2;
        uint32_t corpo = (ct==CEU_NEVE)? 0x706878 :
                         (ct==CEU_POEIRA)? 0x985830 : 0x905020;
        graphics_fill_rect(px+3,py+6,26,18,corpo);
        graphics_fill_rect(px+6,py+3,20,6,Shade(corpo,16));
        graphics_fill_rect(px+3,py+6,26,3,Shade(corpo,32));
        graphics_fill_rect(px+7,py+11,6,6,0xFFFFFF);
        graphics_fill_rect(px+19,py+11,6,6,0xFFFFFF);
        graphics_fill_rect(px+9,py+13,3,4,0x101010);
        graphics_fill_rect(px+21,py+13,3,4,0x101010);
        graphics_fill_rect(px+8,py+20,16,2,Shade(corpo,-40));
        if(bal){
            graphics_fill_rect(px+2,py+24,10,6,Shade(corpo,-40));
            graphics_fill_rect(px+20,py+24,10,6,Shade(corpo,-40));
        } else {
            graphics_fill_rect(px+4,py+24,10,6,Shade(corpo,-40));
            graphics_fill_rect(px+18,py+24,10,6,Shade(corpo,-40));
        }
    }
    else if(e->tipo==I_KOOPA){
        uint32_t cc = (ct==CEU_NEVE)? 0x3898B0 :
                      (ct==CEU_NOITE)? 0x2878A0 :
                      (ct==CEU_POEIRA)? 0xB07830 : 0x30B040;
        if(e->estado>0){
            int giro=(e->estado==2)?((e->anim/3)%4):0;
            graphics_fill_rect(px+3,py+8,26,18,cc);
            graphics_fill_rect(px+6,py+5,20,6,cc);
            graphics_fill_rect(px+3,py+8,26,3,Shade(cc,50));
            graphics_fill_rect(px+5,py+22,22,4,0xE0E0A0);
            for(int k=0;k<3;k++){
                int ox=6+((k+giro)%3)*8;
                graphics_fill_rect(px+ox,py+12,5,6,Shade(cc,-45));
            }
        } else {
            int bal=(e->anim/8)%2;
            uint32_t pele=0xF0E060;
            int fx=(e->dir>0)?1:-1;
            graphics_fill_rect(px+8+(fx>0?6:0),py+1,12,10,pele);
            graphics_fill_rect(px+10+(fx>0?6:0),py+4,3,3,0x101010);
            graphics_fill_rect(px+4,py+10,24,16,cc);
            graphics_fill_rect(px+4,py+10,24,3,Shade(cc,50));
            graphics_fill_rect(px+7,py+14,18,9,Shade(cc,-35));
            graphics_fill_rect(px+6,py+26,8,5,pele);
            graphics_fill_rect(px+18,py+26,8,5,pele);
            if(bal) graphics_fill_rect(px+16,py+27,8,4,pele);
        }
    }
    else {
        uint32_t cc=(ct==CEU_NOITE)?0xC02868:0xE03050;
        graphics_fill_rect(px+6,py+2,20,14,cc);
        graphics_fill_rect(px+6,py+2,20,3,Shade(cc,50));
        graphics_fill_rect(px+8,py+6,5,4,0xFFFFFF);
        graphics_fill_rect(px+19,py+6,5,4,0xFFFFFF);
        graphics_fill_rect(px+9,py+12,14,3,0xFFFFFF);
        graphics_fill_rect(px+12,py+16,8,14,g_temas[fase_atual].cano_base);
        graphics_fill_rect(px+4,py+20,8,4,g_temas[fase_atual].cano_claro);
        graphics_fill_rect(px+20,py+24,8,4,g_temas[fase_atual].cano_claro);
    }
}

static void Draw_Item(Item* it,int px,int py){
    if(it->tipo==IT_COGUMELO||it->tipo==IT_VIDA){
        uint32_t cc=(it->tipo==IT_VIDA)?0x30C040:0xE03020;
        graphics_fill_rect(px+3,py+4,22,12,cc);
        graphics_fill_rect(px+6,py+1,16,6,cc);
        graphics_fill_rect(px+6,py+5,5,5,0xFFFFFF);
        graphics_fill_rect(px+17,py+5,5,5,0xFFFFFF);
        graphics_fill_rect(px+11,py+2,6,4,0xFFFFFF);
        graphics_fill_rect(px+6,py+16,16,10,0xF0E0B0);
        graphics_fill_rect(px+9,py+19,3,4,0x402010);
        graphics_fill_rect(px+16,py+19,3,4,0x402010);
    } else {
        int f=(it->anim/8)%2;
        uint32_t pc=f?0xFF6020:0xFFA030;
        graphics_fill_rect(px+6,py+3,16,12,pc);
        graphics_fill_rect(px+9,py+6,10,6,0xFFE060);
        graphics_fill_rect(px+11,py+15,6,10,0x30A030);
        graphics_fill_rect(px+4,py+18,7,4,0x40C050);
        graphics_fill_rect(px+17,py+21,7,4,0x40C050);
    }
}
#undef graphics_fill_rect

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
        Borda(cx-bw/2,cy-bh/2,bw,bh,0xE02020);
        Borda(cx-bw/2+2,cy-bh/2+2,bw-4,bh-4,0x601818);

        for(int k=0;k<3;k++){
            int lx=cx-34+k*34, ly=cy-bh/2+12;
            bool acesa=(k>=count_num-1);
            graphics_fill_rect(lx-7,ly-7,14,14,acesa?0xFF3020:0x301818);
            Borda(lx-8,ly-8,16,16,0x402020);
        }

        char nb[8]; nb[0]='\0'; num_cat(nb,sizeof(nb),count_num);
        int tw=(int)strlen(nb)*8*escala;
        int th=8*escala;
        sys_draw_string(cx-tw/2,cy-th/2+14,nb,
                        (count_num==1)?0xFFE040:0xFFFFFF,escala);
        sys_draw_string(cx-48,cy+bh/2-18,"PREPARADO...",0x8090A0,1);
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
   [20] PAINEL
============================================================================ */

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"SUPER MARIO",0xE02020,1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,0x607090,1);
    graphics_fill_rect(PX+PW-46,y-1,14,10,Cfg_CorRoupa());
    graphics_fill_rect(PX+PW-32,y-1,14,10,Cfg_CorMacacao());
    Borda(PX+PW-47,y-2,30,12,0x506878);
    y+=18;

    sys_draw_string(PX+12,y,"FASE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),fase_atual+1);
    s_cat(b,sizeof(b),"/"); num_cat(b,sizeof(b),NUM_FASES);
    s_cat(b,sizeof(b),"  "); s_cat(b,sizeof(b),Cfg_DifNome());
    sys_draw_string(PX+12,y,b,0x40D0FF,1); y+=12;
    sys_draw_string(PX+12,y,g_temas[fase_atual].nome,0xA0C0E0,1); y+=18;

    sys_draw_string(PX+12,y,"PONTOS",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),score);
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"RECORDE",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),hiscore);
    sys_draw_string(PX+12,y,b,0xFFD700,1); y+=16;

    sys_draw_string(PX+12,y,"MOEDAS",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y+1,8,10,0xFFD020);
    b[0]='\0'; s_copy(b,sizeof(b),"x "); num_cat(b,sizeof(b),moedas);
    sys_draw_string(PX+26,y,b,0xFFD020,1); y+=16;

    sys_draw_string(PX+12,y,"VIDAS",0x8090A0,1); y+=12;
    for(int i=0;i<vidas&&i<6;i++){
        int nx=PX+12+i*16;
        graphics_fill_rect(nx+2,y,10,4,Cfg_CorRoupa());
        graphics_fill_rect(nx+3,y+4,8,5,0xFFC090);
        graphics_fill_rect(nx+2,y+9,10,4,Cfg_CorMacacao());
    }
    y+=17;

    sys_draw_string(PX+12,y,"TEMPO",0x8090A0,1); y+=11;
    b[0]='\0'; num_cat(b,sizeof(b),tempo_restante);
    sys_draw_string(PX+12,y,b,tempo_restante<100?0xE04040:0xFFFFFF,1); y+=16;

    sys_draw_string(PX+12,y,"ESTADO",0x8090A0,1); y+=12;
    const char* mn[]={"PEQUENO","GRANDE","FOGO"};
    uint32_t mc[]={0xE0A040,0x40C060,0xFF6020};
    sys_draw_string(PX+12,y,mn[g_p.modo],mc[g_p.modo],1); y+=16;

    {
        int ap=g_temas[fase_atual].atrito_pct;
        const char* pn = (ap<50)? "GELO!" : (ap<100? "MOLHADO" : "NORMAL");
        uint32_t pc2   = (ap<50)? 0x80D8FF : (ap<100? 0x90A8C8 : 0x607080);
        sys_draw_string(PX+12,y,"PISO",0x8090A0,1);
        sys_draw_string(PX+60,y,pn,pc2,1);
        y+=16;
    }

    sys_draw_string(PX+12,y,"PERCURSO",0x8090A0,1); y+=11;
    graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
    {
        int total=WORLD_COLS*TILE;
        int w=(int)((PW-24)*(g_p.x/(float)total));
        if(w>PW-24) w=PW-24;
        graphics_fill_rect(PX+12,y,w,6,0x40C0E0);
    }
    y+=13;
    b[0]='\0';
    num_cat(b,sizeof(b),(int)(g_p.x/(float)(WORLD_COLS*TILE)*100.0f));
    s_cat(b,sizeof(b),"%");
    sys_draw_string(PX+12,y,b,0x8090A0,1); y+=18;

    if(combo_casco>1){
        b[0]='\0'; s_copy(b,sizeof(b),"CASCO x"); num_cat(b,sizeof(b),combo_casco);
        sys_draw_string(PX+12,y,b,0xFF8000,1); y+=14;
    }

    sys_draw_string(PX+12,y,"CONTROLES",0x8090A0,1); y+=13;
    sys_draw_string(PX+12,y,"A/D  mover",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"W/ESP pular",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"S    agachar",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"SHIFT correr",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"F    atirar",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC pause M som",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"R    reiniciar",0x607080,1); y+=15;

    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
}

/* ============================================================================
   [21] RENDER DO CENARIO
============================================================================ */

/* [v4.4] o cenario recorta os seus fills; as Borda da moldura ficam intactas */
#define graphics_fill_rect ClipRect
static void Render_Cenario(void){
    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    Draw_Ceu();

    int c0=(int)(cam_x/TILE)-1;
    int c1=c0+VIEW_COLS+3;
    if(c0<0) c0=0;
    if(c1>WORLD_COLS) c1=WORLD_COLS;

    for(int r=0;r<ROWS;r++)
        for(int c=c0;c<c1;c++){
            int t=g_mapa[r][c];
            if(t==T_VAZIO) continue;
            int px=GX+(int)(c*TILE-cam_x)+sx;
            int py=GY+r*TILE+sy;
            if(px<GX-TILE||px>GX+GW) continue;
            Draw_Tile(t,px,py,c,r);
        }

    {
        int bx=GX+(int)(bandeira_x*TILE-cam_x)+sx;
        if(bx>GX-40&&bx<GX+GW){
            int fy=GY+3*TILE;
            if(fase_limpa&&fim_timer>0){
                int desc=(FIM_FRAMES-fim_timer)*2;
                if(desc>TILE*8) desc=TILE*8;
                fy+=desc;
            }
            graphics_fill_rect(bx+TILE/2-16,fy,14,12,0xF0F0F0);
            graphics_fill_rect(bx+TILE/2-14,fy+3,10,6,0xE02020);
        }
    }

    for(int i=0;i<MAX_ITENS;i++){
        if(!g_itens[i].ativo) continue;
        int px=GX+(int)(g_itens[i].x-cam_x)+sx;
        int py=GY+(int)g_itens[i].y+sy;
        if(px<GX-TILE||px>GX+GW) continue;
        Draw_Item(&g_itens[i],px,py);
    }

    for(int i=0;i<MAX_INIM;i++){
        if(!g_inim[i].ativo) continue;
        int px=GX+(int)(g_inim[i].x-cam_x)+sx;
        int py=GY+(int)g_inim[i].y+sy;
        if(px<GX-TILE*2||px>GX+GW+TILE) continue;
        Draw_Inimigo(&g_inim[i],px,py);
    }

    for(int i=0;i<MAX_TIROS;i++){
        if(g_tiros[i].vida<=0) continue;
        int px=GX+(int)(g_tiros[i].x-cam_x)+sx;
        int py=GY+(int)g_tiros[i].y+sy;
        int f=(tick/3)%2;
        graphics_fill_rect(px,py,8,8,f?0xFF6020:0xFFC040);
        graphics_fill_rect(px+2,py+2,4,4,0xFFFFC0);
        gfx_glow(px+4,py+4,18,0xFF8030,30);   /* engine: halo aditivo */
    }

    if(!game_over)
        Draw_Mario(GX+(int)(g_p.x-cam_x)+sx, GY+(int)g_p.y+sy);

    for(int i=0;i<MAX_MOEDAS_FX;i++){
        if(g_mfx[i].vida<=0) continue;
        int px=GX+(int)(g_mfx[i].x-cam_x)+sx;
        int py=GY+(int)g_mfx[i].y+sy;
        int w=((g_mfx[i].vida/4)%2)?8:4;
        graphics_fill_rect(px-w/2,py,w,12,0xFFD020);
    }

    for(int i=0;i<MAX_PARTS;i++){
        Particula* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        ArenaRect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    Render_Precipitacao();
    Render_Celebracao();

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
        Borda(GX+1,GY+1,GW-2,GH-2,fc);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);
}
#undef graphics_fill_rect

/* ============================================================================
   [22] RENDER DO JOGO
============================================================================ */

static void Render_Game(void){
    Render_Cenario();

    if(msg_timer>0 && countdown==0 && count_vai_timer==0 && !sm_no_menu){
        int tw=(int)strlen(msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+8,tw+16,16,0x000000);
        sys_draw_string(mx,GY+12,msg,0xFFD700,1);
    }

    int cx=GX+GW/2, cy=GY+GH/2;

    if(sm_no_menu){
        /* nada — o menu trata do seu proprio desenho */
    }
    else if(pausado){
        graphics_fill_rect(cx-110,cy-30,220,60,0x101830);
        Borda(cx-110,cy-30,220,60,0x4080D0);
        sys_draw_string(cx-28,cy-16,"PAUSADO",0xFFFFFF,1);
        sys_draw_string(cx-72,cy+6,"ESC para continuar",0xFFD700,1);
    }
    else if(game_over){
        graphics_fill_rect(cx-150,cy-62,300,124,0x301010);
        Borda(cx-150,cy-62,300,124,0xA03030);
        sys_draw_string(cx-36,cy-46,"GAME OVER",0xFFFFFF,1);
        char b[64];
        b[0]='\0';
        s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
        sys_draw_string(cx-60,cy-20,b,0xFFD700,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"MOEDAS: "); num_cat(b,sizeof(b),moedas);
        sys_draw_string(cx-56,cy-4,b,0xFFD020,1);
        b[0]='\0';
        s_copy(b,sizeof(b),"COMBO CASCO: x"); num_cat(b,sizeof(b),combo_max);
        sys_draw_string(cx-76,cy+12,b,0xFF8000,1);
        sys_draw_string(cx-88,cy+38,"ESPACO ou R recomecar",0xFFFF00,1);
    }
    else if(fase_limpa&&fim_timer<=0){
        char b[80];

        if(jogo_vencido && Cfg.final_rico){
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
            sys_draw_string(cx-96,by+48,"MUNDIAL DE MARIO",0xFFD020,1);
            sys_draw_string(cx-108,by+64,"Os 8 mundos conquistados!",0x80E0A0,1);

            int ly=by+88;
            b[0]='\0'; s_copy(b,sizeof(b),"PONTOS FINAIS: ");
            num_cat(b,sizeof(b),score);
            sys_draw_string(cx-88,ly,b,0xFFFFFF,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"RECORDE: ");
            num_cat(b,sizeof(b),hiscore);
            sys_draw_string(cx-72,ly,b,0xFFD700,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"MOEDAS: ");
            num_cat(b,sizeof(b),moedas);
            sys_draw_string(cx-64,ly,b,0xFFD020,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"COMBO CASCO: x");
            num_cat(b,sizeof(b),combo_max);
            sys_draw_string(cx-80,ly,b,0xFF8000,1); ly+=16;

            b[0]='\0'; s_copy(b,sizeof(b),"VIDAS RESTANTES: ");
            num_cat(b,sizeof(b),vidas);
            sys_draw_string(cx-88,ly,b,0xFF6090,1); ly+=22;

            if((tick/16)%2==0)
                sys_draw_string(cx-100,ly,"ESPACO para jogar de novo",0xFFFF00,1);
        }
        else if(jogo_vencido){
            graphics_fill_rect(cx-160,cy-62,320,124,0x103010);
            Borda(cx-160,cy-62,320,124,0x30A030);
            sys_draw_string(cx-88,cy-42,"VOCE VENCEU AS 8 FASES!",0xFFD700,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"PONTOS FINAIS: "); num_cat(b,sizeof(b),score);
            sys_draw_string(cx-72,cy-14,b,0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"RECORDE: "); num_cat(b,sizeof(b),hiscore);
            sys_draw_string(cx-56,cy+4,b,0xFFD020,1);
            sys_draw_string(cx-100,cy+34,"ESPACO para jogar de novo",0xFFFF00,1);
        }
        else {
            graphics_fill_rect(cx-160,cy-62,320,124,0x103010);
            Borda(cx-160,cy-62,320,124,0x30A030);
            sys_draw_string(cx-56,cy-40,"FASE CONCLUIDA",0xFFFFFF,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"PONTOS: "); num_cat(b,sizeof(b),score);
            sys_draw_string(cx-60,cy-14,b,0xFFD700,1);
            b[0]='\0';
            s_copy(b,sizeof(b),"PROXIMA: ");
            if(fase_atual+1<NUM_FASES)
                s_cat(b,sizeof(b),g_temas[fase_atual+1].nome);
            sys_draw_string(cx-100,cy+6,b,0x80C0E0,1);
            sys_draw_string(cx-96,cy+34,"ESPACO para a proxima fase",0xFFFF00,1);
        }
    }

    if(!pausado && !game_over && !fase_limpa && !sm_no_menu)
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
   [23] IPC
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
   [24] MENUS
============================================================================ */
#include "SM_MENU.H"

/* ============================================================================
   [25] COMANDOS DE UM DISPARO
============================================================================ */

static void Ir_Para_Menu(void){
    Audio_Stop();
    Cfg_Salvar();
    tela_actual=TELA_MENU;
    menu_sel=1;
    sm_no_menu=1;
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
        if(fase_limpa&&fim_timer<=0){
            if(jogo_vencido){ Audio_Stop(); Novo_Jogo(); return; }
            if(fase_atual<NUM_FASES-1){
                Audio_Stop();
                Iniciar_Fase(fase_atual+1);
                return;
            }
        }
        if(pausado){ pausado=false; Msg("CONTINUANDO"); return; }
        return;
    }
}

/* ============================================================================
   [26] INIT
   
   [FIX v4.3] Nascimento identico ao original v3.0.
============================================================================ */

static void Iniciar_Fase(int f){
    if(f<0) f=0;
    if(f>=NUM_FASES) f=NUM_FASES-1;
    fase_atual=f;
    fase_limpa=false;
    jogo_vencido=false;
    fim_timer=0;
    morte_timer=0;
    shake=0; flash=0;

    Parar_Celebracao();

    for(int i=0;i<MAX_ITENS;i++) g_itens[i].ativo=false;
    for(int i=0;i<MAX_TIROS;i++) g_tiros[i].vida=0;
    for(int i=0;i<MAX_PARTS;i++) g_parts[i].vida=0;
    for(int i=0;i<MAX_MOEDAS_FX;i++) g_mfx[i].vida=0;

    int modo_ant = g_p.modo;
    g_p.x=3.0f*TILE;
    g_p.y=(float)((GROUND_ROW-1)*TILE);
    g_p.vx=0; g_p.vy=0;
    g_p.modo=modo_ant;
    g_p.w=TILE-10;
    g_p.h=(modo_ant==M_PEQUENO)?(TILE-4):(TILE*2-6);
    if(g_p.modo!=M_PEQUENO) g_p.y=(float)((GROUND_ROW*TILE)-g_p.h);
    g_p.face=1;
    g_p.no_chao=false;
    g_p.invenc=60;
    g_p.vivo=true;
    cam_x=0;
    tempo_restante=Cfg_TempoFase(g_temas[fase_atual].tempo_inicial);
    tempo_cont=0;

    Montar_Fase(fase_atual);
    Init_Atmosfera(fase_atual);
    Gerar_Musica(fase_atual);
    aud_iniciado=0;

    countdown=COUNT_FRAMES; count_num=3; count_vai_timer=0;
    Tocar(S_BIP,2);

    Msg(g_temas[fase_atual].nome);
}

static void Novo_Jogo(void){
    vidas=Cfg.vidas_ini;
    score=0; moedas=0;
    combo_casco=0; combo_max=0;
    game_over=false; pausado=false;
    msg_timer=0;
    k_esq=k_dir=k_pulo=k_corre=k_agacha=false;
    mouse_dir=0; mouse_dir_frames=0; mouse_pulo_frames=0;

    g_p.modo=M_PEQUENO;
    g_p.w=TILE-10; g_p.h=TILE-4;
    Iniciar_Fase(Cfg.fase_ini-1);
}

/* ============================================================================
   [27] MAIN
   
   [FIX v4.3] Input do pulo IDENTICO ao original v3.0:
   arma o jump_buf na borda de subida, SEM condicao de countdown.
============================================================================ */

int main(int argc,char** argv){
    (void)argc; (void)argv;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();

    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1) return -1;

    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    gfx_bind_arena(GX,GY,GW,GH);   /* engine: superficie com clip na arena */
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,0x0A0E18);

    Cfg_Carregar();
    Gerar_SFX();
    hda_abrir();
    Carregar_Hiscore();

    Novo_Jogo();
    esperando=true;
    countdown=0; count_num=0; count_vai_timer=0;
    tick=0;
    msg_timer=0;

    tela_actual=TELA_MENU;
    menu_sel=0;
    sm_no_menu=1;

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
                k_esq=k_dir=k_pulo=k_corre=k_agacha=false;
                mouse_dir_frames=0; mouse_pulo_frames=0;
                kb_ant=0;
            }
        }

        uint64_t kb=0;
        if(focado) kb=sys_key_state();

        /* ---------------- MENUS ---------------- */
        if(tela_actual!=TELA_JOGO){
            sm_no_menu=1;

            if(focado){
                Menu_Input(kb,kb_ant);
                kb_ant=kb;
            }

            if(IPC_WINDOW_LIST[my_app_slot].is_active==0){
                Tratar_Fechamento_Software();
                break;
            }
            sm_no_menu=(tela_actual!=TELA_JOGO)?1:0;

            Audio_Tick();
            tick++;
            Update_Atmosfera();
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

        sm_no_menu=0;

        /* ---------------- JOGO ---------------- */
        if(focado){
            k_esq    = (kb & KB_LEFT)  != 0;
            k_dir    = (kb & KB_RIGHT) != 0;
            k_corre  = (kb & KB_SHIFT) != 0 || (kb & KB_J) != 0;
            k_agacha = (kb & KB_DOWN)  != 0;

            /* ----------------------------------------------------------
               [FIX v4.3] PULO — IDENTICO AO ORIGINAL v3.0
               
               Arma o buffer na borda de subida, SEM condicao de
               countdown. O buffer de 7 frames sobrevive ate a
               fisica poder processar o salto.
            ---------------------------------------------------------- */
            uint64_t mask_pulo = KB_SPACE|KB_UP;
            bool pulo_agora = (kb & mask_pulo)!=0 || mouse_pulo_frames>0;
            bool pulo_subiu = pulo_agora && !(kb_ant & mask_pulo);
            if(pulo_subiu && !game_over && !esperando && !pausado && !fase_limpa)
                g_p.jump_buf = JUMP_BUF;
            k_pulo = pulo_agora;

            uint64_t mask_tiro = KB_F|KB_ENTER;
            if((kb & mask_tiro) && !(kb_ant & mask_tiro)) Atirar();

            if((kb & KB_ESC) && !(kb_ant & KB_ESC)){
                if(!game_over&&!esperando&&!fase_limpa){
                    pausado=!pausado;
                    if(pausado) Audio_Stop(); else aud_iniciado=0;
                    Msg(pausado?"PAUSADO":"CONTINUANDO");
                }
            }

            kb_ant = kb;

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
                if(rx>=GX&&rx<GX+GW&&ry>=GY&&ry<GY+GH){
                    if(game_over||(fase_limpa&&fim_timer<=0&&jogo_vencido)){
                        Audio_Stop(); Novo_Jogo();
                    }
                    else if(!pausado && countdown==0){
                        int pcx=GX+(int)(g_p.x-cam_x)+g_p.w/2;
                        if(rx<pcx-30){ mouse_dir=-1; mouse_dir_frames=14; }
                        else if(rx>pcx+30){ mouse_dir=1; mouse_dir_frames=14; }
                        else { g_p.jump_buf=JUMP_BUF; mouse_pulo_frames=12; }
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
