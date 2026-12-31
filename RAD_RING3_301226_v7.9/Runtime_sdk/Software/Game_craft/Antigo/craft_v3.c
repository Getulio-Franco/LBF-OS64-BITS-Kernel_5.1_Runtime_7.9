/* ============================================================================
   LBF-CRAFT v1.2 — MINECRAFT DE LADO PARA O LBF-OS
   
   Mundo procedural 512x128 blocos, oito biomas, cavernas, minerios,
   agua, ciclo dia/noite. Fisica do Mario v4.3 adaptada ao TILE=24.
   Dois modos: CRIATIVO (voar, blocos infinitos) e SOBREVIVENCIA.
   
   ---------------------------------------------------------------------------
   [FIX v1.2] MIRA POR MARCACAO — DOIS CLIQUES
   
   O get_mouse() devolve coordenadas globais cuja origem nao coincide
   com a do IPC da janela (barra de titulo/moldura). Tentar desenhar
   um cursor proprio a seguir o rato dava sempre desvio.
   
   Solucao: o cursor do SISTEMA e a unica mira. Nos so marcamos.
   
     1o clique numa celula  -> MARCA (nao altera nada)
     2o clique na mesma     -> EXECUTA
                               vazia -> coloca o bloco do slot
                               bloco -> escava (segurar continua)
     clique noutra celula   -> move a marca
   
   A marca persiste enquanto andas, o que permite marcar um sitio,
   aproximar-te, e agir com X/C sem voltar a clicar.
   
   ---------------------------------------------------------------------------
   NASCIMENTO — licao do Mario v4.3
   no_chao=false, um bloco acima do solo. A fisica aterra no primeiro
   frame. Nunca forcamos estado. PULO vem de constantes sagradas.
   
   MORTE — nao perde nada. Volta ao nascimento e continua.
   
   ---------------------------------------------------------------------------
   CONTROLOS
     A/D ou setas      andar        ESPACO/cima    pular, nadar, subir
     SHIFT             correr       baixo          descer (voo)
     F                 voar (criativo)
     G                 alternar criativo/sobrevivencia
     Q / E / 1..9      escolher bloco
     clique 1          marcar celula
     clique 2          executar (colocar ou escavar)
     X / C             partir / colocar na marca
     N                 novo mundo   P pausa   ESC sair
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

#define APP_TITLE   CFG_NOME_JOGO " " CFG_VERSAO
#define M_PI_F      3.14159265358979f

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [1] TIPOS DE BLOCO
============================================================================ */

enum {
    B_AR=0, B_RELVA, B_TERRA, B_PEDRA, B_AREIA, B_MADEIRA, B_FOLHA,
    B_AGUA, B_CARVAO, B_FERRO, B_OURO, B_DIAMANTE, B_TIJOLO,
    B_TOCHA, B_BEDROCK, B_VIDRO,
    N_BLOCOS
};

typedef struct {
    const char* nome;
    uint32_t cor;
    uint32_t cor_luz;
    uint32_t cor_sombra;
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
  { "TOCHA",    0xFFC040, 0xFFFF80, 0xC08020,  2, 0,13, 14, 1 },
  { "BEDROCK",  0x303438, 0x484C50, 0x181C20,  0, 1,14,  0, 0 },
  { "VIDRO",    0xC8E8F0, 0xF0FFFF, 0x98B8C0,  6, 1,15,  0, 1 }
};

/* ============================================================================
   [2] BIOMAS
============================================================================ */

typedef struct {
    const char* nome;
    uint32_t ceu_topo, ceu_base;
    uint32_t nuvem, nuvem_sombra;
    uint32_t montanha;
    int      superficie;
    int      subsolo;
    int      amplitude;
    int      freq;
    int      arvores;
    int      agua;
    int      neve;
} Bioma;

static const Bioma g_biomas[CF_NUM_BIOMAS] = {
  { "PLANICIE",  0x2868D0,0x78B8F8, 0xFCFCFF,0xC4D4E8, 0x2A8C46,
    B_RELVA, B_TERRA,  6, 3, 26, 1, 0 },
  { "DESERTO",   0x5838A0,0xE8A060, 0xFFE8C0,0xD89870, 0x984438,
    B_AREIA, B_AREIA,  8, 2,  4, 0, 0 },
  { "NEVE",      0x506888,0xA8C0D8, 0xD8E0EC,0xB0BCD0, 0x8098B8,
    B_RELVA, B_TERRA,  7, 3, 18, 1, 1 },
  { "MONTANHA",  0x1C4878,0x68A8D8, 0xF4F8FF,0xBCCCE0, 0x305878,
    B_PEDRA, B_PEDRA, 22, 5, 10, 0, 1 },
  { "CANYON",    0x704028,0xD08850, 0xE8B878,0xC08850, 0x884838,
    B_AREIA, B_PEDRA, 16, 4,  6, 0, 0 },
  { "LITORAL",   0x1858A8,0x50C8E8, 0xFFFFFF,0xC0DCEC, 0x206088,
    B_AREIA, B_AREIA,  4, 2, 14, 1, 0 },
  { "PANTANO",   0x284838,0x6898A0, 0xB8C8C0,0x8898A0, 0x2C5840,
    B_RELVA, B_TERRA,  3, 2, 30, 1, 0 },
  { "VULCAO",    0x180C18,0x502838, 0x604850,0x382830, 0x402028,
    B_PEDRA, B_PEDRA, 18, 5,  2, 0, 0 }
};

/* ============================================================================
   [3] ESTADO DO MUNDO
============================================================================ */

static uint8_t g_tipo[WORLD_ROWS][WORLD_COLS];
static uint8_t g_luz[WORLD_ROWS][WORLD_COLS];
static uint8_t g_bioma_col[WORLD_COLS];
static int16_t g_altura[WORLD_COLS];

static float cam_x=0, cam_y=0;
static int   cam_ix=0, cam_iy=0;   /* camara inteira: desenho e conversao */
static uint32_t semente=0x1A2B3C4Du;
static bool luz_suja=true;

static int tick=0;
static int dia_timer=0;
static bool pausado=false, mudo=false;

static int blocos_partidos=0, blocos_postos=0;
static int prof_max=0;

static char msg[80];
static int msg_timer=0;
static int shake=0, flash=0;

static uint32_t rng_state=0xC0FFEE11u;

typedef struct { float x,y,w,vel; int tipo; } Nuvem;
static Nuvem g_nuv[CF_MAX_NUVENS];
static int g_n_nuv=0;

typedef struct { float x,y; int fase,brilho; } Estrela;
static Estrela g_est[CF_MAX_ESTRELAS];
static int g_n_est=0;

static int Bioma_Em(int c);
static void Gerar_Musica(int bioma);

/* ============================================================================
   [4] ESTADO DO JOGADOR, INVENTARIO E MARCA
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
    float x,y;
    float vx,vy;
    int   w,h;
    bool  no_chao;
    bool  na_agua;
    bool  voando;
    int   coyote;
    int   jump_buf;
    bool  pulando;
    int   face;
    int   anim;
    int   invenc;
    int   vida;
    int   ar;
    float queda_inicio;
} JogadorCraft;

static JogadorCraft g_p;
static int g_modo = MODO_CRIATIVO;
static float spawn_x=0, spawn_y=0;
static int morte_timer=0;

typedef struct { int tipo; int qtd; } Slot;
static Slot g_inv[CF_INV_SLOTS];
static int  g_slot=0;

/* escavacao em curso */
static int  esc_c=-1, esc_r=-1;
static int  esc_prog=0, esc_total=0;

/* ---- MARCA ----
   Celula escolhida pelo primeiro clique. Persiste ate novo clique.
   cur_* e a mesma coisa ja validada, usada pelo desenho e pelas accoes. */
static int  mark_c=-1, mark_r=-1;
static bool mark_valido=false;
static int  cur_c=-1, cur_r=-1;
static bool cur_valido=false, cur_alcance=false;

typedef struct { float x,y,dx,dy; int vida; uint32_t cor; } PartC;
static PartC g_parts[CF_MAX_PARTS];

static bool k_esq,k_dir,k_cima,k_baixo,k_corre,k_pulo;
static bool mouse_esq=false;
static int  acao_cool=0;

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
    int r=(int)((c>>16)&0xFF)+d;
    int g=(int)((c>>8)&0xFF)+d;
    int b=(int)(c&0xFF)+d;
    if(r<0)r=0; if(r>255)r=255;
    if(g<0)g=0; if(g>255)g=255;
    if(b<0)b=0; if(b>255)b=255;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}
static uint32_t Mistura(uint32_t a,uint32_t b,int pct){
    if(pct<0)pct=0; if(pct>100)pct=100;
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
   [6] RUIDO DETERMINISTICO
============================================================================ */

static uint32_t hash2(uint32_t x,uint32_t y,uint32_t s){
    uint32_t h = x*374761393u + y*668265263u + s*2246822519u;
    h = (h ^ (h>>13)) * 1274126177u;
    return h ^ (h>>16);
}

static float ruido1(int x,int per,uint32_t s){
    int i0 = x/per;
    int frac = x - i0*per;
    float t = (float)frac/(float)per;
    t = t*t*(3.0f-2.0f*t);
    float a = (float)(hash2((uint32_t)i0,0,s)&0xFFFF)/65535.0f;
    float b = (float)(hash2((uint32_t)(i0+1),0,s)&0xFFFF)/65535.0f;
    return a+(b-a)*t;
}

static float ruido2(int x,int y,int per,uint32_t s){
    int ix=x/per, iy=y/per;
    float fx=(float)(x-ix*per)/(float)per;
    float fy=(float)(y-iy*per)/(float)per;
    fx=fx*fx*(3.0f-2.0f*fx);
    fy=fy*fy*(3.0f-2.0f*fy);
    float a=(float)(hash2((uint32_t)ix,(uint32_t)iy,s)&0xFFFF)/65535.0f;
    float b=(float)(hash2((uint32_t)(ix+1),(uint32_t)iy,s)&0xFFFF)/65535.0f;
    float c=(float)(hash2((uint32_t)ix,(uint32_t)(iy+1),s)&0xFFFF)/65535.0f;
    float d=(float)(hash2((uint32_t)(ix+1),(uint32_t)(iy+1),s)&0xFFFF)/65535.0f;
    float ab=a+(b-a)*fx;
    float cd=c+(d-c)*fx;
    return ab+(cd-ab)*fy;
}

/* ============================================================================
   [6b] AUDIO — HDA NAO-BLOCANTE
   
   Mesmo padrao do Mario e Bomberman: blocos de 40 ms produzidos a cada
   45 ms reais (89% do consumo). O ring esvazia devagar, latencia ~20 ms.
   Envio nunca dorme: se o ring recusa, descarta e retorna.
   
   A MUSICA esta na seccao [6c], dentro deste ficheiro.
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
    S_PASSO=0, S_PULO, S_ATERRA, S_PARTIR, S_COLOCAR, S_RECOLHER,
    S_AGUA, S_DANO, S_MORTE, S_MODO, S_NOVO, S_ESCAVA,
    N_SFX
};

static int16_t sfx[N_SFX][SFX_MAX] __attribute__((aligned(4096)));
static uint32_t sfx_frames[N_SFX];
static int16_t g_mix[MIX_FRAMES*2] __attribute__((aligned(4096)));
static int16_t g_musica[MUS_FRAMES*2] __attribute__((aligned(4096)));

static uint32_t mus_pos=0;
static bool mus_pronta=false;
static int  mus_bioma=-1;      /* bioma cuja musica esta carregada */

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

/* ---------------------------------------------------------------------------
   SFX — sons de mineracao e construcao
   
   Cada um e curto e seco, para nao cansar em sessoes longas.
   O PARTIR tem ruido filtrado (pedra a lascar), o COLOCAR um toque
   abafado (bloco a assentar), o PASSO um tique muito quieto.
--------------------------------------------------------------------------- */
static void Gerar_SFX(void){
    const float sr=48000.0f;
    for(int s=0;s<N_SFX;s++){
        int n;
        switch(s){
            case S_PASSO:   n=2600;  break;
            case S_ESCAVA:  n=3200;  break;
            case S_PULO:    n=6000;  break;
            case S_ATERRA:  n=5000;  break;
            case S_COLOCAR: n=6500;  break;
            case S_RECOLHER:n=7000;  break;
            case S_AGUA:    n=8000;  break;
            case S_PARTIR:  n=11000; break;
            case S_MODO:    n=10000; break;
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
                    val=lp*7000.0f*env*env;
                    break;
                case S_ESCAVA:
                    freq=260.0f-120.0f*t;
                    lp=lp*0.7f+(frand()-0.5f)*0.3f;
                    val=(msin(acc)*0.3f+lp*0.7f)*6500.0f*env*env;
                    break;
                case S_PULO:
                    freq=300.0f+380.0f*t;
                    val=msin(acc)*11000.0f*(1.0f-t*0.6f);
                    break;
                case S_ATERRA:
                    freq=180.0f-100.0f*t;
                    lp=lp*0.55f+(frand()-0.5f)*0.45f;
                    val=(msin(acc)*0.4f+lp*0.6f)*11000.0f*env*env;
                    break;
                case S_PARTIR:
                    /* lascar: ruido com corpo grave, decai rapido */
                    freq=420.0f-300.0f*t;
                    lp=lp*0.65f+(frand()-0.5f)*0.35f;
                    val=(msin(acc)*0.35f+lp*0.65f)*14000.0f*env*env;
                    break;
                case S_COLOCAR:
                    /* assentar: toque abafado com dois harmonicos */
                    freq=240.0f-70.0f*t;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.25f
                         +(frand()-0.5f)*0.15f)*12000.0f*env*env;
                    break;
                case S_RECOLHER:{
                    int d=(int)(t*2.0f);
                    freq=(d==0)?740.0f:988.0f;
                    float loc=(t*2.0f)-(float)d;
                    val=msin(acc)*10000.0f*(1.0f-loc*0.4f);
                    break;}
                case S_AGUA:
                    freq=520.0f-360.0f*t+120.0f*msin(t*30.0f);
                    lp=lp*0.75f+(frand()-0.5f)*0.25f;
                    val=(msin(acc)*0.5f+lp*0.5f)*9000.0f*env;
                    break;
                case S_DANO:
                    freq=380.0f-260.0f*t;
                    val=(msin(acc)*0.6f+(frand()-0.5f)*0.4f)*15000.0f*env;
                    break;
                case S_MORTE:
                    freq=620.0f-560.0f*t;
                    if(freq<40.0f) freq=40.0f;
                    val=(msin(acc)*0.7f+msin(acc*0.5f)*0.3f)*16000.0f*env;
                    break;
                case S_MODO:{
                    int d=(int)(t*3.0f);
                    float m[]={1.0f,1.335f,1.78f};
                    freq=440.0f*m[d>2?2:d];
                    float loc=(t*3.0f)-(float)d;
                    val=(msin(acc)*0.6f+msin(acc*2.0f)*0.4f)
                        *12000.0f*(1.0f-loc*0.35f);
                    break;}
                case S_NOVO:{
                    int d=(int)(t*5.0f);
                    float m[]={1.0f,1.25f,1.5f,2.0f,2.5f};
                    freq=392.0f*m[d>4?4:d];
                    float loc=(t*5.0f)-(float)d;
                    val=msin(acc)*13000.0f*(1.0f-loc*0.3f);
                    break;}
                default:
                    freq=440.0f;
                    val=msin(acc)*10000.0f*env;
                    break;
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
   [6c] MUSICA — TEMA CALMO DE CONSTRUCAO
   
   Ao contrario do Mario (marchinha rapida), aqui queremos algo que
   nao canse: andamento lento, notas longas, espaco entre frases.
   Estilo "Minecraft sueco": piano simples com pad de fundo.
   
   16 compassos de 4 tempos, 8 subdivisoes = 128 posicoes.
   A 76 BPM dao ~25 segundos, em loop continuo.
   
     Compassos  0..7   SECCAO A — tema principal, descendente
     Compassos  8..15  SECCAO B — resposta, mais aberta
   
   Tres camadas:
     MELODIA   notas longas com dois harmonicos (piano suave)
     BAIXO     fundamental sustentada, uma oitava abaixo
     PAD       acorde tenue no inicio de cada compasso
   
   Oito transposicoes, uma por bioma. O tema e reconhecivel mas
   cada paisagem tem a sua cor tonal.
   
   Pre-gerada ao entrar num bioma — custo zero em runtime.
============================================================================ */

#define MUS_BPM         76
#define MUS_PASSOS_COMP 8
#define MUS_COMPASSOS   16
#define MUS_TOTAL       (MUS_PASSOS_COMP * MUS_COMPASSOS)

/* -1 = silencio. Indices cromaticos a partir da tonica. */
static const int8_t mus_mel[MUS_COMPASSOS][MUS_PASSOS_COMP] = {
    /* --- SECCAO A: sereno, descendente --- */
    { 12,-1,-1,-1,  9,-1,-1,-1 },
    {  7,-1,-1,-1, -1,-1,-1,-1 },
    {  4,-1,-1,-1,  7,-1,-1,-1 },
    {  9,-1,-1,-1, -1,-1,-1,-1 },
    { 12,-1,-1,-1, 14,-1,-1,-1 },
    { 16,-1,-1,-1, 12,-1,-1,-1 },
    {  9,-1,-1,-1,  7,-1,-1,-1 },
    {  4,-1,-1,-1, -1,-1,-1,-1 },
    /* --- SECCAO B: mais aberto, ascendente --- */
    {  7,-1,-1,-1, 12,-1,-1,-1 },
    { 16,-1,-1,-1, -1,-1,-1,-1 },
    { 14,-1,-1,-1, 12,-1,-1,-1 },
    {  9,-1,-1,-1, -1,-1,-1,-1 },
    { 11,-1,-1,-1, 14,-1,-1,-1 },
    { 19,-1,-1,-1, 16,-1,-1,-1 },
    { 12,-1,-1,-1,  9,-1,-1,-1 },
    {  7,-1,-1,-1, -1,-1,-1,-1 }
};

/* Baixo: uma nota por compasso, sustentada */
static const int8_t mus_baixo[MUS_COMPASSOS] = {
     0,  0, -5, -5,  -3, -3, -5, -7,
    -5, -5,  0,  0,  -3, -3, -5,  0
};

/* Pad: acorde no inicio de cada compasso */
static const int8_t mus_pad[MUS_COMPASSOS] = {
     7,  7,  4,  4,  9,  9,  4,  2,
     4,  4,  7,  7,  9,  9,  4,  7
};

/* Transposicao por bioma, em semitons */
static const int mus_transp[CF_NUM_BIOMAS] = {
     0,   /* PLANICIE  — do, o classico     */
    -3,   /* DESERTO   — la, quente         */
    +5,   /* NEVE      — fa, cristalino     */
    +2,   /* MONTANHA  — re, aberto         */
    -7,   /* CANYON    — fa grave, terroso  */
    +7,   /* LITORAL   — sol agudo, claro   */
    -5,   /* PANTANO   — sol grave, turvo   */
    -1    /* VULCAO    — si, tenso          */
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

static void Gerar_Musica(int bioma){
    if(bioma<0) bioma=0;
    if(bioma>=CF_NUM_BIOMAS) bioma=CF_NUM_BIOMAS-1;
    if(mus_pronta && mus_bioma==bioma) return;   /* ja carregada */

    const float sr=48000.0f;
    const float passo_frames=(sr*60.0f)/((float)MUS_BPM*2.0f);

    int tr=mus_transp[bioma];
    float f_base=mus_freq(261.63f,tr);

    float am=0, ab=0, ap=0;
    float fm=f_base, fb=f_base*0.5f, fp=f_base;
    int mel_ant=-2, bx_ant=-2, pad_ant=-2;
    float env_m=0, env_b=0, env_p=0;

    for(int i=0;i<MUS_FRAMES;i++){
        float pos_f=(float)i/passo_frames;
        int pos=(int)pos_f;
        while(pos>=MUS_TOTAL) pos-=MUS_TOTAL;

        int comp=pos/MUS_PASSOS_COMP;
        int sub =pos%MUS_PASSOS_COMP;

        /* ---- MELODIA: notas longas, ataque suave ---- */
        int nm=mus_mel[comp][sub];
        if(nm!=mel_ant){
            if(nm>=0){
                fm=mus_freq(f_base,nm);
                env_m=1.0f;
            }
            mel_ant=nm;
        }
        if(env_m>0.0f){
            /* decaimento lento: nota dura quase o compasso */
            env_m-=1.0f/(passo_frames*5.5f);
            if(env_m<0.0f) env_m=0.0f;
        }

        /* ---- BAIXO: uma nota por compasso ---- */
        int nb=mus_baixo[comp];
        if(nb!=bx_ant){
            fb=mus_freq(f_base,nb-12);
            env_b=1.0f;
            bx_ant=nb;
        }
        if(env_b>0.0f){
            env_b-=1.0f/(passo_frames*7.0f);
            if(env_b<0.0f) env_b=0.0f;
        }

        /* ---- PAD: acorde tenue no primeiro tempo ---- */
        if(sub==0){
            int np=mus_pad[comp];
            if(np!=pad_ant || env_p<0.2f){
                fp=mus_freq(f_base,np);
                env_p=0.7f;
                pad_ant=np;
            }
        }
        if(env_p>0.0f){
            env_p-=1.0f/(passo_frames*6.0f);
            if(env_p<0.0f) env_p=0.0f;
        }

        /* ---- OSCILADORES ---- */
        am+=(2.0f*M_PI_F*fm)/sr; if(am>2.0f*M_PI_F) am-=2.0f*M_PI_F;
        ab+=(2.0f*M_PI_F*fb)/sr; if(ab>2.0f*M_PI_F) ab-=2.0f*M_PI_F;
        ap+=(2.0f*M_PI_F*fp)/sr; if(ap>2.0f*M_PI_F) ap-=2.0f*M_PI_F;

        /* piano suave: fundamental + 2o e 3o harmonicos fracos */
        float mel = msin(am)*0.72f
                  + msin(am*2.0f)*0.16f
                  + msin(am*3.0f)*0.06f;
        float baixo = msin(ab)*0.85f + msin(ab*2.0f)*0.10f;
        /* pad: dois tons quase iguais, batimento lento */
        float pad = msin(ap)*0.5f + msin(ap*1.005f)*0.5f;

        float v = mel   * env_m * 0.38f
                + baixo * env_b * 0.26f
                + pad   * env_p * 0.14f;

        /* envelope nas pontas do loop, para nao estalar */
        float tg=(float)i/(float)MUS_FRAMES;
        if(tg<0.004f)      v*=tg/0.004f;
        else if(tg>0.996f) v*=(1.0f-tg)/0.004f;

        int16_t sv=(int16_t)(v*7600.0f);
        g_musica[i*2]  =sv;
        g_musica[i*2+1]=(int16_t)((int32_t)sv*92/100);
    }

    mus_pos=0;
    mus_pronta=true;
    mus_bioma=bioma;
}

/* ============================================================================
   [6d] MISTURA E ENVIO
============================================================================ */

static float Vol_Do_Evento(int id){
    switch(id){
        case S_PASSO:   return CFG_VOL_PASSO   /100.0f;
        case S_PULO:    return CFG_VOL_PULO    /100.0f;
        case S_ATERRA:  return CFG_VOL_PASSO   /100.0f;
        case S_PARTIR:
        case S_ESCAVA:  return CFG_VOL_PARTIR  /100.0f;
        case S_COLOCAR: return CFG_VOL_COLOCAR /100.0f;
        case S_RECOLHER:return CFG_VOL_RECOLHER/100.0f;
        case S_AGUA:    return CFG_VOL_AGUA    /100.0f;
        case S_DANO:
        case S_MORTE:   return CFG_VOL_DANO    /100.0f;
        case S_MODO:
        case S_NOVO:    return CFG_VOL_MOB     /100.0f;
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

static void Mixar_E_Tocar(void){
    float mus_vol=CFG_VOL_MUSICA/100.0f;
    if(pausado)          mus_vol*=0.35f;
    if(morte_timer>0)    mus_vol*=0.30f;
    if(g_p.na_agua)      mus_vol*=0.70f;
    if(g_p.voando)       mus_vol*=0.90f;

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

/* troca de musica quando o bioma muda */
static int mus_bioma_actual=-1;
static void Verificar_Musica_Bioma(void){
    int c=(int)(g_p.x/TILE);
    int b=Bioma_Em(c);
    if(b!=mus_bioma_actual){
        mus_bioma_actual=b;
        Gerar_Musica(b);
    }
}



/* ============================================================================
   [7] ACESSO AO MUNDO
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

/* ============================================================================
   [8] GERACAO DO MUNDO
============================================================================ */

static void Gerar_Biomas(void){
    for(int c=0;c<WORLD_COLS;c++){
        int reg=c/64;
        uint32_t h=hash2((uint32_t)reg,777u,semente);
        g_bioma_col[c]=(uint8_t)(h%CF_NUM_BIOMAS);
    }
}

static int Altura_Em(int c){
    const Bioma* B=&g_biomas[Bioma_Em(c)];
    float n1=ruido1(c,64,semente);
    float n2=ruido1(c,17,semente^0x9E3779B9u);
    float n=n1*0.72f+n2*0.28f;
    int alt=SURFACE_BASE - (int)((n-0.5f)*2.0f*(float)B->amplitude);
    if(alt<8) alt=8;
    if(alt>WORLD_ROWS-20) alt=WORLD_ROWS-20;
    return alt;
}

static void Gerar_Terreno(void){
    for(int r=0;r<WORLD_ROWS;r++)
        for(int c=0;c<WORLD_COLS;c++)
            g_tipo[r][c]=B_AR;

    for(int c=0;c<WORLD_COLS;c++){
        const Bioma* B=&g_biomas[Bioma_Em(c)];
        int sup=Altura_Em(c);
        g_altura[c]=(int16_t)sup;

        for(int r=sup;r<WORLD_ROWS;r++){
            int prof=r-sup;
            int t;
            if(r>=WORLD_ROWS-2)  t=B_BEDROCK;
            else if(prof==0)     t=B->superficie;
            else if(prof<4)      t=B->subsolo;
            else                 t=B_PEDRA;
            g_tipo[r][c]=(uint8_t)t;
        }

        if(B->agua){
            for(int r=SEA_LEVEL;r<sup;r++)
                if(g_tipo[r][c]==B_AR) g_tipo[r][c]=B_AGUA;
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
            float limiar=0.62f;
            if(prof>20 && prof<60) limiar=0.58f;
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
            int sorte=(int)(h%1000);

            int tipo=-1;
            if(prof>60 && sorte<8)        tipo=B_DIAMANTE;
            else if(prof>40 && sorte<18)  tipo=B_OURO;
            else if(prof>18 && sorte<48)  tipo=B_FERRO;
            else if(prof>6  && sorte<95)  tipo=B_CARVAO;

            if(tipo>=0){
                g_tipo[r][c]=(uint8_t)tipo;
                int nv=1+(int)((h>>10)%3);
                for(int k=0;k<nv;k++){
                    int dc=(int)((h>>(k*3+4))&3)-1;
                    int dr=(int)((h>>(k*3+7))&3)-1;
                    int nc=c+dc, nr=r+dr;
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
            if(dc==0 && dr>=0) continue;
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
        if(g_tipo[sup][c]!=B_RELVA && g_tipo[sup][c]!=B_AREIA) continue;
        if(Cel(c,sup-1)!=B_AR) continue;

        uint32_t h=hash2((uint32_t)c,999u,semente^0x7F4A7C15u);
        if((int)(h%100) >= B->arvores) continue;

        bool perto=false;
        for(int k=1;k<=2;k++)
            if(Cel(c-k,sup-1)==B_MADEIRA||Cel(c-k,sup-2)==B_MADEIRA) perto=true;
        if(perto) continue;

        Arvore(c,sup,4+(int)((h>>8)%4));
    }
}

static void Gerar_Mundo(uint32_t s){
    semente=s;
    rng_state=s^0xC0FFEE11u;
    Gerar_Biomas();
    Gerar_Terreno();
    Gerar_Cavernas();
    Gerar_Minerios();
    Gerar_Arvores();
    blocos_partidos=0; blocos_postos=0; prof_max=0;
    mark_valido=false;
    luz_suja=true;
}

/* ============================================================================
   [9] ILUMINACAO
============================================================================ */

static void Recalcular_Luz(void){
    for(int c=0;c<WORLD_COLS;c++){
        int nivel=15;
        for(int r=0;r<WORLD_ROWS;r++){
            int t=g_tipo[r][c];
            if(Solida(t) && t!=B_VIDRO && t!=B_FOLHA){
                nivel-=3; if(nivel<0) nivel=0;
            } else if(t==B_FOLHA){
                nivel-=2; if(nivel<0) nivel=0;
            }
            if(g_blocos[t].emite_luz>nivel) nivel=g_blocos[t].emite_luz;
            g_luz[r][c]=(uint8_t)nivel;
        }
    }
    for(int p=0;p<4;p++){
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
   [10] ATMOSFERA E CICLO DIA/NOITE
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
}

static void Update_Atmosfera(void){
    for(int i=0;i<g_n_nuv;i++){
        g_nuv[i].x-=g_nuv[i].vel;
        float lim=g_nuv[i].w+140.0f;
        if(g_nuv[i].x<-lim) g_nuv[i].x=(float)GW+90.0f+frand()*70.0f;
    }
    for(int i=0;i<g_n_est;i++){
        g_est[i].fase++;
        if(g_est[i].fase>=240) g_est[i].fase=0;
    }
}

static float Frac_Dia(void){ return (float)dia_timer/(float)CFG_DIA_FRAMES; }

static int Luz_Global(void){
    float f=Frac_Dia();
    float v;
    if(f<0.20f)      v=0.18f;
    else if(f<0.30f) v=0.18f+(f-0.20f)/0.10f*0.82f;
    else if(f<0.70f) v=1.0f;
    else if(f<0.80f) v=1.0f-(f-0.70f)/0.10f*0.82f;
    else             v=0.18f;
    return (int)(v*100.0f);
}

/* ============================================================================
   [11] COLISAO E PARTICULAS
============================================================================ */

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

static bool Toca_Agua(float x,float y,int w,int h){
    int c0=(int)(x/TILE), c1=(int)((x+w-1)/TILE);
    int r0=(int)(y/TILE), r1=(int)((y+h-1)/TILE);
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
   [12] INVENTARIO
============================================================================ */

static void Inv_Limpar(void){
    for(int i=0;i<CF_INV_SLOTS;i++){ g_inv[i].tipo=B_AR; g_inv[i].qtd=0; }
}

static void Inv_Criativo(void){
    static const int pal[CF_INV_SLOTS]={
        B_RELVA,B_TERRA,B_PEDRA,B_TIJOLO,B_MADEIRA,
        B_FOLHA,B_AREIA,B_VIDRO,B_TOCHA
    };
    for(int i=0;i<CF_INV_SLOTS;i++){
        g_inv[i].tipo=pal[i];
        g_inv[i].qtd=CF_INV_STACK;
    }
}

static bool Inv_Add(int tipo,int n){
    if(tipo<=B_AR||tipo>=N_BLOCOS) return false;
    if(!g_blocos[tipo].recolhivel) return false;
    for(int i=0;i<CF_INV_SLOTS;i++){
        if(g_inv[i].tipo==tipo && g_inv[i].qtd<CF_INV_STACK){
            int cabe=CF_INV_STACK-g_inv[i].qtd;
            int poe=(n<cabe)?n:cabe;
            g_inv[i].qtd+=poe;
            n-=poe;
            if(n<=0) return true;
        }
    }
    for(int i=0;i<CF_INV_SLOTS;i++){
        if(g_inv[i].tipo==B_AR || g_inv[i].qtd<=0){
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

/* ============================================================================
   [13] NASCIMENTO E MORTE
============================================================================ */

static void Escolher_Nascimento(void){
    int c=WORLD_COLS/4;
    for(int tent=0;tent<80;tent++){
        int sup=g_altura[c];
        if(Solida(Cel(c,sup)) && Cel(c,sup-1)==B_AR && Cel(c,sup-2)==B_AR){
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
    g_p.x=spawn_x;
    g_p.y=spawn_y;
    g_p.vx=0; g_p.vy=0;
    g_p.w=TILE-8;
    g_p.h=TILE+TILE/2-2;
    g_p.face=1;
    g_p.no_chao=false;        /* SAGRADO: nunca forcar true */
    g_p.na_agua=false;
    g_p.voando=(g_modo==MODO_CRIATIVO);
    g_p.coyote=0;
    g_p.jump_buf=JUMP_BUF_C;
    g_p.pulando=false;
    g_p.invenc=60;
    g_p.vida=CFG_VIDA_MAX;
    g_p.ar=600;
    g_p.queda_inicio=g_p.y;
    morte_timer=0;
}

static void Morrer(void){
    if(morte_timer>0) return;
    morte_timer=CFG_MORTE_FRAMES;
    g_p.vy=-8.0f;
    g_p.vx=0;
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
   [14] MOVIMENTO — fisica do Mario v4.3
============================================================================ */

static void Mover_Jogador(void){
    static int passo_cool=0;
    static bool era_chao_ant=false;
    static bool era_agua_ant=false;
    float alvo=0;
    if(k_esq) alvo-=1;
    if(k_dir) alvo+=1;

    bool voando = g_p.voando && g_modo==MODO_CRIATIVO;

    /* ---- VOO LIVRE ---- */
    if(voando){
        float vv=k_corre?8.0f:4.2f;
        g_p.vx=alvo*vv;
        g_p.vy=0;
        if(k_cima)  g_p.vy=-vv;
        if(k_baixo) g_p.vy= vv;
        if(alvo!=0){ g_p.face=(alvo>0)?1:-1; g_p.anim++; }

        float nx=g_p.x+g_p.vx;
        float ny=g_p.y+g_p.vy;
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

    /* ---- ANDAR / CAIR / NADAR ---- */
    g_p.na_agua=Toca_Agua(g_p.x,g_p.y,g_p.w,g_p.h);
    if(g_p.na_agua && !era_agua_ant) Tocar(S_AGUA,1);
    era_agua_ant=g_p.na_agua;

    float vmax = k_corre ? ((float)CFG_DEF_VEL_CORRER/100.0f)
                         : ((float)CFG_DEF_VEL_ANDAR/100.0f);
    if(g_p.na_agua) vmax*=0.62f;

    bool no_ar=!g_p.no_chao;
    float acel = no_ar ? ACEL_C*0.90f : ACEL_C;
    float grav = (float)CFG_DEF_GRAV/100.0f;
    float queda_max=QUEDA_MAX_C;

    if(g_p.na_agua){
        grav=CFG_AGUA_GRAV;
        queda_max=CFG_AGUA_QUEDA_MAX;
    }

    if(alvo!=0){
        g_p.vx += alvo*acel;
        if(g_p.vx> vmax) g_p.vx= vmax;
        if(g_p.vx<-vmax) g_p.vx=-vmax;
        g_p.face=(alvo>0)?1:-1;
        g_p.anim++;
    } else {
        float at = no_ar ? (ATRITO_C*0.35f) : (ATRITO_C*2.4f);
        if(g_p.na_agua) at*=1.8f;
        if(g_p.vx>0){ g_p.vx-=at; if(g_p.vx<0) g_p.vx=0; }
        if(g_p.vx<0){ g_p.vx+=at; if(g_p.vx>0) g_p.vx=0; }
    }

    if(g_p.no_chao) g_p.coyote=COYOTE_C;
    else if(g_p.coyote>0) g_p.coyote--;
    if(g_p.jump_buf>0) g_p.jump_buf--;

    /* PULO — constante sagrada */
    if(g_p.jump_buf>0 && g_p.coyote>0){
        float forca=(fabsf_(g_p.vx)>2.8f*0.9f)?PULO_FORTE_C:PULO_FRACO_C;
        g_p.vy=forca;
        g_p.no_chao=false;
        g_p.pulando=true;
        g_p.coyote=0;
        g_p.jump_buf=0;
        g_p.queda_inicio=g_p.y;
        Tocar(S_PULO,0);
    }

    if(g_p.na_agua && k_pulo){
        g_p.vy=CFG_AGUA_IMPULSO;
        g_p.pulando=false;
    }

    if(g_p.pulando && !k_pulo && g_p.vy<0){
        g_p.vy*=PULO_CORTE_C;
        g_p.pulando=false;
    }
    if(g_p.vy>=0) g_p.pulando=false;

    g_p.vy+=grav;
    if(g_p.vy>queda_max) g_p.vy=queda_max;

    /* eixo X */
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

    /* eixo Y */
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
            g_p.vy=0;
            g_p.queda_inicio=ny;
        } else if(g_p.vy<0){
            ny=(float)((cr+1)*TILE);
            g_p.vy=0;
        }
    } else {
        if(g_p.vy<0) g_p.queda_inicio=ny;
    }
    g_p.y=ny;

    /* afogamento */
    if(g_p.na_agua && g_modo==MODO_SOBREVIV){
        int cc2=(int)((g_p.x+g_p.w*0.5f)/TILE);
        int rr2=(int)(g_p.y/TILE);
        if(Cel(cc2,rr2)==B_AGUA){
            g_p.ar--;
            if(g_p.ar<=0){ g_p.ar=0; Machucar(2); g_p.ar=90; }
        } else if(g_p.ar<600) g_p.ar+=4;
    } else if(g_p.ar<600) g_p.ar+=8;
    
    /* passos: tique discreto enquanto anda no chao */
    if(passo_cool>0) passo_cool--;
    if(g_p.no_chao && fabsf_(g_p.vx)>1.0f && passo_cool==0){
        Tocar(S_PASSO,0);
        passo_cool = k_corre ? 11 : 16;
    }
    era_chao_ant=g_p.no_chao;

    if(g_p.y>WORLD_ROWS*TILE+40) Morrer();
}

/* ============================================================================
   [15] MARCA, ALCANCE E EDICAO DO MUNDO
   
   A marca e uma celula do mundo, escolhida por clique. Nao depende
   do rato depois de escolhida: podes andar, voar, e ela fica la.
   
   cur_* e a marca validada (dentro do mundo) e cur_alcance diz se
   esta perto enough do jogador para agir.
============================================================================ */

static void Atualizar_Cursor(void){
    cur_c=mark_c;
    cur_r=mark_r;
    cur_valido = mark_valido &&
                 (cur_c>=0&&cur_c<WORLD_COLS&&cur_r>=0&&cur_r<WORLD_ROWS);
    if(!cur_valido){ cur_alcance=false; return; }

    float pcx=g_p.x+g_p.w*0.5f;
    float pcy=g_p.y+g_p.h*0.5f;
    float bcx=(float)(cur_c*TILE+TILE/2);
    float bcy=(float)(cur_r*TILE+TILE/2);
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

    if(g_modo==MODO_SOBREVIV) Inv_Add(t,1);

    Spawn_Parts(GX+(float)(c*TILE+TILE/2)-(float)cam_ix,
                GY+(float)(r*TILE+TILE/2)-(float)cam_iy,
                g_blocos[t].cor,8);
    shake=2;
    Tocar(S_PARTIR,1);
    if(g_modo==MODO_SOBREVIV) Tocar(S_RECOLHER,0);
}

/* Escavacao continua: chamada todos os frames enquanto o botao
   esta down sobre uma marca com bloco. */
static void Update_Escavacao(void){
    if(!mouse_esq || !cur_valido || !cur_alcance){ Escavar_Reset(); return; }
    int t=Cel(cur_c,cur_r);
    if(t==B_AR||t==B_BEDROCK){ Escavar_Reset(); return; }

    if(cur_c!=esc_c||cur_r!=esc_r){
        esc_c=cur_c; esc_r=cur_r; esc_prog=0;
        esc_total=g_blocos[t].dureza;
        if(esc_total<CF_DUREZA_MIN) esc_total=CF_DUREZA_MIN;
        if(g_modo==MODO_CRIATIVO) esc_total=3;
    }

    esc_prog++;
    if((esc_prog%6)==0) Tocar(S_ESCAVA,0);
    if(esc_prog>=esc_total){
        Partir_Bloco(esc_c,esc_r);
        Escavar_Reset();
        mouse_esq=false;      /* um bloco por pressao: evita estragos */
        acao_cool=8;
    }
}

static bool Pode_Colocar(int c,int r){
    if(c<0||c>=WORLD_COLS||r<0||r>=WORLD_ROWS) return false;
    int t=Cel(c,r);
    if(t!=B_AR && t!=B_AGUA) return false;
    float bx=(float)(c*TILE), by=(float)(r*TILE);
    if(bx < g_p.x+g_p.w && bx+TILE > g_p.x &&
       by < g_p.y+g_p.h && by+TILE > g_p.y) return false;
    return true;
}

static void Colocar_Bloco(void){
    if(!cur_valido||!cur_alcance) return;
    if(!Pode_Colocar(cur_c,cur_r)) return;
    int t=g_inv[g_slot].tipo;
    if(t==B_AR) return;
    if(!Inv_Gastar(g_slot)) return;

    Set(cur_c,cur_r,t);
    luz_suja=true;
    blocos_postos++;
    Spawn_Parts(GX+(float)(cur_c*TILE+TILE/2)-(float)cam_ix,
                GY+(float)(cur_r*TILE+TILE/2)-(float)cam_iy,
                g_blocos[t].cor_luz,5);
    Tocar(S_COLOCAR,1);
}

/* accoes por teclado sobre a marca persistente */
static void Tecla_Partir(void){
    Atualizar_Cursor();
    if(!cur_valido){ Msg("NADA MARCADO — CLICA NUM BLOCO"); return; }
    if(!cur_alcance){ Msg("LONGE DEMAIS — APROXIMA-TE"); return; }
    int t=Cel(cur_c,cur_r);
    if(t==B_AR||t==B_BEDROCK){ Msg("AI NAO HA BLOCO"); return; }
    Partir_Bloco(cur_c,cur_r);
    acao_cool=6;
}

static void Tecla_Colocar(void){
    Atualizar_Cursor();
    if(!cur_valido){ Msg("NADA MARCADO — CLICA NUM ESPACO"); return; }
    if(!cur_alcance){ Msg("LONGE DEMAIS — APROXIMA-TE"); return; }
    if(!Pode_Colocar(cur_c,cur_r)){ Msg("NAO CABE AQUI"); return; }
    Colocar_Bloco();
    acao_cool=6;
}

/* ============================================================================
   [16] CAMARA, MODOS E UPDATE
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
        Inv_Add(B_TIJOLO,32);
        Inv_Add(B_TOCHA,8);
        Msg("MODO SOBREVIVENCIA");
    } else {
        g_modo=MODO_CRIATIVO;
        g_p.vida=CFG_VIDA_MAX;
        Inv_Criativo();
        Msg("MODO CRIATIVO — F para voar");
    }
    Tocar(S_MODO,1);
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

    Update_Atmosfera();
    Update_Parts();

    if(pausado) return;

    if(morte_timer>0){
        morte_timer--;
        g_p.vy+=0.4f;
        g_p.y+=g_p.vy;
        if(morte_timer==0){
            Nascer();
            Msg("CONTINUA A CONSTRUIR");
        }
        Atualizar_Camara();
        return;
    }

    if(g_p.invenc>0) g_p.invenc--;

    Mover_Jogador();
    Atualizar_Camara();
    Atualizar_Cursor();
    Update_Escavacao();
}

/* ============================================================================
   [17] SPRITES — JOGADOR E MARCA
============================================================================ */

static void Draw_Jogador(int px,int py){
    if(g_p.invenc>0 && (tick/3)%2==0) return;

    uint32_t pele   = 0xE8B088;
    uint32_t cabelo = 0x3C2818;
    uint32_t camisa = (g_modo==MODO_CRIATIVO)?0x40A8D8:0x4CAF50;
    uint32_t calca  = 0x38507C;
    uint32_t sapato = 0x4C3420;

    bool andando=(fabsf_(g_p.vx)>0.4f && g_p.no_chao);
    bool no_ar=!g_p.no_chao && !g_p.voando;
    int passo=(g_p.anim/5)%2;
    int fx=g_p.face;
    int bx=px, by=py;

    if(g_p.no_chao) ArenaRect(bx+1,by+g_p.h,g_p.w-2,2,0x101418);

    /* cabeca */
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

    /* corpo */
    ArenaRect(bx+2,by+10,12,12,camisa);
    ArenaRect(bx+2,by+10,12,2,Shade(camisa,30));
    ArenaRect(bx+2,by+20,12,2,Shade(camisa,-30));

    /* bracos */
    if(no_ar || g_p.voando){
        ArenaRect(bx-1,by+9,3,9,pele);
        ArenaRect(bx+14,by+9,3,9,pele);
    } else if(andando&&passo){
        ArenaRect(bx-1,by+11,3,9,pele);
        ArenaRect(bx+14,by+13,3,9,pele);
    } else {
        ArenaRect(bx-1,by+12,3,9,pele);
        ArenaRect(bx+14,by+12,3,9,pele);
    }

    /* pernas */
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

    /* ferramenta na mao: oscila quando escava */
    {
        int mx = (fx>0) ? bx+15 : bx-4;
        int my = by+14;
        bool batendo = (esc_prog>0);
        int giro = batendo ? ((tick/3)%3)-1 : 0;
        my += giro*2;

        ArenaRect(mx,my,2,9,0x7C5830);
        ArenaRect(mx,my,1,9,0x9C7040);
        uint32_t fc = (g_inv[g_slot].tipo!=B_AR)
                    ? g_blocos[g_inv[g_slot].tipo].cor : 0x9CA4AC;
        ArenaRect(mx-2,my-3,6,4,fc);
        ArenaRect(mx-2,my-3,6,1,Shade(fc,40));
        ArenaRect(mx-2,my,6,1,Shade(fc,-40));
    }

    if(g_p.voando && (tick/8)%2==0)
        Borda(bx-3,by-2,g_p.w+6,g_p.h+4,0x40A8D8);
}

/* A marca: quadrado fixo na celula escolhida.
   Branco com cantos dourados = pronto para agir.
   Tracejado cinzento = marcado mas fora de alcance. */
static void Draw_Marca(void){
    if(!cur_valido) return;
    int px=GX+(cur_c*TILE-cam_ix);
    int py=GY+(cur_r*TILE-cam_iy);
    if(px<GX-TILE||px>GX+GW||py<GY-TILE||py>GY+GH) return;

    if(cur_alcance){
        Borda(px,py,TILE,TILE,0xFFFFFF);
        Borda(px+1,py+1,TILE-2,TILE-2,0xA0B0C0);
        /* quatro cantos marcados a dourado */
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

    /* progresso da escavacao: rachaduras + barra */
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

    /* previsualizacao do bloco a colocar, se a celula esta vazia */
    int t=Cel(cur_c,cur_r);
    if((t==B_AR||t==B_AGUA) && cur_alcance && g_inv[g_slot].tipo!=B_AR){
        uint32_t pc=g_blocos[g_inv[g_slot].tipo].cor;
        ArenaRect(px+3,py+3,TILE-6,TILE-6,Mistura(pc,0x000000,50));
    }
}

/* ============================================================================
   [18] RENDER — CEU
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

    for(int i=0;i<10;i++){
        int fh=GH/10, fy=GY+i*fh;
        if(i==9) fh=GH-9*(GH/10);
        graphics_fill_rect(GX,fy,GW,fh,Mistura(topo,base,i*100/9));
    }

    if(lg<55){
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

    {
        float f=Frac_Dia();
        float ang=(f-0.25f)*2.0f*M_PI_F;
        int cx=GX+GW/2+(int)(mcos(ang)*(float)(GW*0.42f));
        int cy=GY+GH*0.42f-(int)(msin(ang)*(float)(GH*0.34f));
        bool dia=(f>0.25f && f<0.75f);
        uint32_t nucleo=dia?0xFFF4C0:0xE8E8DC;
        int raio=dia?22:16;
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

    for(int i=0;i<g_n_nuv;i++){
        uint32_t nc=Mistura(Mistura(0x303848,B->nuvem,lg),base,25);
        Draw_Nuvem(GX+(int)g_nuv[i].x,GY+(int)g_nuv[i].y,
                   (int)g_nuv[i].w,nc,Mistura(nc,base,45),g_nuv[i].tipo);
    }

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

/* ============================================================================
   [19] RENDER — BLOCOS
============================================================================ */

static uint32_t Cor_Com_Luz(uint32_t c,int luz){
    int pct=22+(luz*78)/15;
    return Mistura(0x080A10,c,pct);
}

static void Draw_Bloco(int t,int px,int py,int c,int r,int luz){
    const TipoBloco* TB=&g_blocos[t];
    uint32_t base=Cor_Com_Luz(TB->cor,luz);
    uint32_t cl  =Cor_Com_Luz(TB->cor_luz,luz);
    uint32_t sm  =Cor_Com_Luz(TB->cor_sombra,luz);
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
        if(g_biomas[Bioma_Em(c)].neve){
            graphics_fill_rect(px,py,TILE,4,Cor_Com_Luz(0xF0F8FF,luz));
            graphics_fill_rect(px,py,TILE,1,Cor_Com_Luz(0xFFFFFF,luz));
        }
        break;

    case 2:
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py,TILE,2,cl);
        graphics_fill_rect(px,py+TILE-2,TILE,2,sm);
        for(int k=0;k<4;k++){
            int ox=(int)((h>>(k*4))&0xF);
            int oy=(int)((h>>(k*3+2))&0xF);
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
            int ox=(int)((h>>(k*3))&0xF);
            int oy=(int)((h>>(k*2+1))&0xF);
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
            int ox=(int)((h>>(k*3))&0xF);
            int oy=(int)((h>>(k*2+3))&0xF);
            graphics_fill_rect(px+2+ox,py+2+oy,4,3,Shade(base,(k%2)?18:-16));
        }
        break;

    case 7: {
        int onda=(int)(msin((float)tick*0.05f+(float)c*0.4f)*2.0f);
        graphics_fill_rect(px,py,TILE,TILE,base);
        graphics_fill_rect(px,py+2+onda,TILE,2,cl);
        graphics_fill_rect(px,py+TILE-4,TILE,2,sm);
        if((h&7)==0) graphics_fill_rect(px+6,py+8+onda,6,1,Shade(cl,30));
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
            int ox=(int)((h>>(k*3))&0xF);
            int oy=(int)((h>>(k*2+2))&0xF);
            graphics_fill_rect(px+2+ox,py+2+oy,5,4,Shade(base,(k%2)?12:-10));
        }
        break;

    case 15:
        graphics_fill_rect(px,py,TILE,TILE,Mistura(base,0x000000,60));
        Borda(px,py,TILE,TILE,cl);
        graphics_fill_rect(px+3,py+3,6,1,cl);
        graphics_fill_rect(px+3,py+3,1,6,cl);
        break;

    default:
        graphics_fill_rect(px,py,TILE,TILE,base);
        break;
    }
}

/* ============================================================================
   [20] RENDER — CENARIO
============================================================================ */

static void Render_Cenario(void){
    int sx=0,sy=0;
    if(shake>0){
        sx=(int)((frand()-0.5f)*(float)shake*0.6f);
        sy=(int)((frand()-0.5f)*(float)shake*0.6f);
    }

    Draw_Ceu();
    if(luz_suja) Recalcular_Luz();

    int c0=(cam_ix/TILE)-1;
    int c1=c0+VIEW_COLS+3;
    int r0=(cam_iy/TILE)-1;
    int r1=r0+VIEW_ROWS+3;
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

    /* escuridao subterranea nas celulas de ar sem luz */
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

    Draw_Marca();

    if(morte_timer==0 || (tick/4)%2==0)
        Draw_Jogador(GX+((int)g_p.x-cam_ix)+sx, GY+((int)g_p.y-cam_iy)+sy);

    for(int i=0;i<CF_MAX_PARTS;i++){
        PartC* p=&g_parts[i];
        if(p->vida<=0) continue;
        int sz=p->vida>10?3:2;
        ArenaRect((int)p->x+sx,(int)p->y+sy,sz,sz,p->cor);
    }

    if(flash>0){
        uint32_t fc=(flash%2)?0xFF4040:0xFF8080;
        Borda(GX,GY,GW,GH,fc);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);
}

/* ============================================================================
   [21] BARRA DE INVENTARIO
============================================================================ */

static void Render_Inventario(void){
    int lw=CF_INV_SLOTS*28+8;
    int lx=GX+(GW-lw)/2;
    int ly=GY+GH-38;

    graphics_fill_rect(lx,ly,lw,34,0x101820);
    Borda(lx,ly,lw,34,0x405060);

    for(int i=0;i<CF_INV_SLOTS;i++){
        int sx=lx+4+i*28;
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

    if(g_inv[g_slot].tipo!=B_AR){
        const char* nm=g_blocos[g_inv[g_slot].tipo].nome;
        int tw=(int)strlen(nm)*8;
        int tx=GX+(GW-tw)/2;
        graphics_fill_rect(tx-6,ly-18,tw+12,15,0x0A1018);
        sys_draw_string(tx,ly-15,nm,0xE0F0FF,1);
    }
}

/* ============================================================================
   [22] PAINEL
============================================================================ */

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[80];

    sys_draw_string(PX+12,y,"LBF CRAFT",0x4CAF50,1); y+=13;
    sys_draw_string(PX+12,y,"versao " CFG_VERSAO,0x607090,1); y+=18;

    sys_draw_string(PX+12,y,"MODO",0x8090A0,1); y+=11;
    sys_draw_string(PX+12,y,
        g_modo==MODO_CRIATIVO?"CRIATIVO":"SOBREVIVENCIA",
        g_modo==MODO_CRIATIVO?0x40A8D8:0x4CAF50,1); y+=12;
    
    
    sys_draw_string(PX+12,y,mudo?"SOM: OFF":"SOM: ON",
                    mudo?0x804040:0x40A060,1);
    if(!mudo){
        if(hda_em_uso()) sys_draw_string(PX+90,y,"HDA",0x40E0A0,1);
        else             sys_draw_string(PX+90,y,"SEM SOM",0x804040,1);
    }
    y+=13;


    if(g_modo==MODO_CRIATIVO){
        sys_draw_string(PX+12,y,g_p.voando?"VOANDO":"ANDANDO",0x90A0B0,1);
        y+=14;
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
        y+=14;
        if(g_p.na_agua){
            int nb=g_p.ar*10/600;
            for(int i=0;i<10;i++){
                int hx=PX+12+i*13;
                graphics_fill_rect(hx,y,8,6,(i<nb)?0x40A0E0:0x203040);
            }
            y+=12;
        }
    }
    y+=4;

    int bc=(int)(g_p.x/TILE);
    sys_draw_string(PX+12,y,"BIOMA",0x8090A0,1); y+=11;
    sys_draw_string(PX+12,y,g_biomas[Bioma_Em(bc)].nome,0x60C0E0,1); y+=16;

    sys_draw_string(PX+12,y,"POSICAO",0x8090A0,1); y+=11;
    b[0]='\0';
    s_copy(b,sizeof(b),"X "); num_cat(b,sizeof(b),(int)(g_p.x/TILE));
    s_cat(b,sizeof(b),"  Y "); num_cat(b,sizeof(b),(int)(g_p.y/TILE));
    sys_draw_string(PX+12,y,b,0xFFFFFF,1); y+=12;
    {
        int c=bc; if(c<0)c=0; if(c>=WORLD_COLS)c=WORLD_COLS-1;
        int prof=(int)(g_p.y/TILE)-g_altura[c];
        b[0]='\0';
        s_copy(b,sizeof(b),prof>0?"prof ":"altura ");
        num_cat(b,sizeof(b),prof>0?prof:-prof);
        sys_draw_string(PX+12,y,b,0x8090C0,1); y+=16;
    }

    /* estado da marca */
    sys_draw_string(PX+12,y,"ALVO",0x8090A0,1); y+=11;
    if(!cur_valido){
        sys_draw_string(PX+12,y,"(clica p/ marcar)",0x607080,1);
    } else {
        b[0]='\0';
        num_cat(b,sizeof(b),mark_c); s_cat(b,sizeof(b),",");
        num_cat(b,sizeof(b),mark_r);
        s_cat(b,sizeof(b),cur_alcance?"  PRONTO":"  LONGE");
        sys_draw_string(PX+12,y,b,cur_alcance?0x50D060:0xC08030,1);
        y+=11;
        int t=Cel(mark_c,mark_r);
        const char* acc = (t==B_AR||t==B_AGUA) ? "colocar" : "partir";
        b[0]='\0';
        s_copy(b,sizeof(b),"2o clique: "); s_cat(b,sizeof(b),acc);
        sys_draw_string(PX+12,y,b,0x708090,1);
    }
    y+=16;

    sys_draw_string(PX+12,y,"HORA",0x8090A0,1); y+=11;
    {
        int lg=Luz_Global();
        const char* hn=(lg>85)?"DIA":(lg>45)?"CREPUSCULO":"NOITE";
        uint32_t hc=(lg>85)?0xFFD040:(lg>45)?0xFF9040:0x6080C0;
        sys_draw_string(PX+12,y,hn,hc,1);
        graphics_fill_rect(PX+12,y+12,PW-24,4,0x203040);
        int w=(int)(((uint64_t)(PW-24)*dia_timer)/CFG_DIA_FRAMES);
        graphics_fill_rect(PX+12,y+12,w,4,hc);
        y+=22;
    }

    sys_draw_string(PX+12,y,"ESTATISTICAS",0x8090A0,1); y+=11;
    b[0]='\0'; s_copy(b,sizeof(b),"partidos "); num_cat(b,sizeof(b),blocos_partidos);
    sys_draw_string(PX+12,y,b,0xC08050,1); y+=11;
    b[0]='\0'; s_copy(b,sizeof(b),"postos "); num_cat(b,sizeof(b),blocos_postos);
    sys_draw_string(PX+12,y,b,0x50A060,1); y+=11;
    b[0]='\0'; s_copy(b,sizeof(b),"prof max "); num_cat(b,sizeof(b),prof_max);
    sys_draw_string(PX+12,y,b,0x8090C0,1); y+=16;

    sys_draw_string(PX+12,y,"CONTROLOS",0x8090A0,1); y+=12;
    sys_draw_string(PX+12,y,"A/D    andar",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESPACO pular/nadar",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"SHIFT  correr",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"clique 1  marcar",0xE0C060,1); y+=11;
    sys_draw_string(PX+12,y,"clique 2  agir",0xE0C060,1); y+=11;
    sys_draw_string(PX+12,y,"X parte  C coloca",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"Q/E 1-9  escolher",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"F voar   G modo",0xE0C060,1); y+=11;
    sys_draw_string(PX+12,y,"N mundo  P pausa  M som",0x607080,1); y+=11;
    sys_draw_string(PX+12,y,"ESC    sair",0x607080,1);
}

/* ============================================================================
   [23] RENDER DO JOGO
============================================================================ */

static void Render_Game(void){
    Render_Cenario();
    Render_Inventario();

    if(msg_timer>0){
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

/* ============================================================================
   [24] FECHO
============================================================================ */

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
   [25] MAIN
============================================================================ */

int main(int argc,char** argv){
    (void)argc; (void)argv;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();

    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1) return -1;

    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    Gerar_SFX();
    hda_abrir();
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow,PROP_COLOR,0x0A0E18);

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
    Msg("CLICA PARA MARCAR, CLICA OUTRA VEZ PARA AGIR");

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

        /* ---------------- TECLADO ---------------- */
        if(focado){
            k_esq   = (kb&KB_LEFT)!=0;
            k_dir   = (kb&KB_RIGHT)!=0;
            k_cima  = (kb&KB_UP)!=0;
            k_baixo = (kb&KB_DOWN)!=0;
            k_corre = (kb&KB_SHIFT)!=0;

            uint64_t mask_pulo = KB_SPACE|KB_UP;
            bool pulo_agora=(kb&mask_pulo)!=0;
            if(pulo_agora && !(kb_ant&mask_pulo) && !pausado)
                g_p.jump_buf=JUMP_BUF_C;
            k_pulo=pulo_agora;

#ifdef KB_F
            if((kb&KB_F)&&!(kb_ant&KB_F)){
                if(g_modo==MODO_CRIATIVO){
                    g_p.voando=!g_p.voando;
                    Msg(g_p.voando?"VOO LIGADO":"VOO DESLIGADO");
                } else Msg("VOO SO NO CRIATIVO (G)");
            }
#endif
#ifdef KB_G
            if((kb&KB_G)&&!(kb_ant&KB_G)) Alternar_Modo();
#endif
#ifdef KB_Q
            if((kb&KB_Q)&&!(kb_ant&KB_Q)){
                g_slot--; if(g_slot<0) g_slot=CF_INV_SLOTS-1;
                if(g_inv[g_slot].tipo!=B_AR) Msg(g_blocos[g_inv[g_slot].tipo].nome);
            }
#endif
#ifdef KB_E
            if((kb&KB_E)&&!(kb_ant&KB_E)){
                g_slot++; if(g_slot>=CF_INV_SLOTS) g_slot=0;
                if(g_inv[g_slot].tipo!=B_AR) Msg(g_blocos[g_inv[g_slot].tipo].nome);
            }
#endif
#ifdef KB_X
            if((kb&KB_X)&&!(kb_ant&KB_X) && !pausado && acao_cool==0)
                Tecla_Partir();
#endif
#ifdef KB_C
            if((kb&KB_C)&&!(kb_ant&KB_C) && !pausado && acao_cool==0)
                Tecla_Colocar();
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
            if((kb&KB_N)&&!(kb_ant&KB_N)){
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
                Msg("NOVO MUNDO");
                mus_pronta=false;
                mus_bioma=-1;
                mus_bioma_actual=-1;
                Verificar_Musica_Bioma();
                Tocar(S_NOVO,1);
            }
            if((kb&KB_ESC)&&!(kb_ant&KB_ESC)){ Tratar_Fechamento(); break; }

            kb_ant=kb;

            /* teclas 1..9 e X/C pelo canal de caracteres */
            char key=get_key();
            bool ja_agiu = (acao_cool>0);
            if(key>='1'&&key<='9'){
                int s=key-'1';
                if(s<CF_INV_SLOTS){
                    g_slot=s;
                    if(g_inv[g_slot].tipo!=B_AR)
                        Msg(g_blocos[g_inv[g_slot].tipo].nome);
                }
            }
            else if((key=='x'||key=='X') && !pausado && !ja_agiu)
                Tecla_Partir();
            else if((key=='c'||key=='C') && !pausado && !ja_agiu)
                Tecla_Colocar();
        }

        /* ---------------- RATO ----------------
           1o clique: MARCA a celula, nao altera nada.
           2o clique na mesma: EXECUTA (vazio coloca, bloco escava).
           Clique noutra celula: move a marca.
           
           O local_click_x/y ja vem em coordenadas locais correctas,
           por isso nao precisamos do get_mouse() nem de calibracao. */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;
            int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
            int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
            ultimo_x=rx; ultimo_y=ry;
            mouse_down=1;

            if(focado && !pausado && morte_timer==0 &&
               rx>=GX && rx<GX+GW && ry>=GY && ry<GY+GH){

                int wc=(cam_ix+(rx-GX))/TILE;
                int wr=(cam_iy+(ry-GY))/TILE;
                bool dentro=(wc>=0&&wc<WORLD_COLS&&wr>=0&&wr<WORLD_ROWS);

                if(!dentro){
                    mark_valido=false;
                    mouse_esq=false;
                }
                else if(mark_valido && wc==mark_c && wr==mark_r){
                    /* SEGUNDO clique na mesma celula: executar */
                    Atualizar_Cursor();
                    if(!cur_alcance){
                        Msg("LONGE DEMAIS — APROXIMA-TE");
                        mouse_esq=false;
                    } else if(acao_cool>0){
                        mouse_esq=false;
                    } else {
                        int t=Cel(wc,wr);
                        if(t==B_AR||t==B_AGUA){
                            Colocar_Bloco();
                            acao_cool=8;
                            mouse_esq=false;
                        } else {
                            /* escavar: continua enquanto segurar */
                            mouse_esq=true;
                        }
                    }
                }
                else {
                    /* PRIMEIRO clique: so marca */
                    mark_c=wc; mark_r=wr; mark_valido=true;
                    mouse_esq=false;
                    Escavar_Reset();
                    Atualizar_Cursor();
                    if(!cur_alcance){
                        Msg("MARCADO — APROXIMA-TE PARA AGIR");
                    } else {
                        int t=Cel(wc,wr);
                        Msg((t==B_AR||t==B_AGUA)
                            ? "MARCADO — CLICA OUTRA VEZ PARA COLOCAR"
                            : "MARCADO — CLICA OUTRA VEZ PARA PARTIR");
                    }
                }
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
            Escavar_Reset();
        }

        Update_Game();
        Flush();
        sys_sleep(focado?16:32);
    }

    sys_exit();
    return 0;
}
