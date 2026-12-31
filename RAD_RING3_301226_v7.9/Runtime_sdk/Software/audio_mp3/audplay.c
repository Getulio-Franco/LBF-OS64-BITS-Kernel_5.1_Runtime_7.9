/* ============================================================================
   AUDIO PLAYER LBF v3.2 — LEITOR UNIFICADO WAV + MP3
   Projeto: AUDIO PLAYER LBF · modulo audio_mp3
   
   ---------------------------------------------------------------------------
   PROPOSITO
   ---------------------------------------------------------------------------
   Leitor de referencia para audio no LBF-OS64. Toda a infraestrutura e
   partilhada entre formatos: orcamento temporal, velocidade, balanco,
   ganho com rampa, medidor de clip, forma de onda, diagnostico.
   Quem for escrever uma aplicacao com som deve partir daqui.
   
   ---------------------------------------------------------------------------
   ARQUITECTURA
   ---------------------------------------------------------------------------
   WP_CONFIG.H    geometria, limites, defaults
   WP_RUNTIME.H   configuracao viva (Cfg) + paleta
   WP_MENU.H      menus (fragmento incluido, ver seccao 21)
   mp3_parser     contentor MPEG: headers, indice, Xing/VBR, duracao
   mp3_motor      decoder (minimp3 CC0) com contextos independentes
   audplay.c      interface, temporizacao, fontes de amostras
   
   ---------------------------------------------------------------------------
   CONTRATO COM O KERNEL
   ---------------------------------------------------------------------------
   1. SAIDA FIXA
      sys_audio_open() espera SEMPRE 48000 Hz, 2 canais, 16 bits signed,
      interleaved L/R. Nao ha negociacao. Ver AP_SAIDA_HZ.
   
   2. ESCRITA NAO-BLOCANTE
      sys_audio_write devolve quantos bytes ACEITOU. Pode ser 0 ou parcial.
      NUNCA insistir em loop apertado: prende o processo na syscall e
      congela a interface. Aceitar o parcial e sair. Ver AP_Enviar().
   
   3. ORCAMENTO TEMPORAL EM FRAMES
      O hardware consome 48000 frames/s. Contamos frames REALMENTE
      produzidos, nao blocos assumidos: um bloco MP3 pode ter 1254 frames
      em vez de 1920 (fronteira de frame), e contar 40 ms fixos fazia o
      relogio correr adiante do audio. Ver AP_Update().
      
      get_system_ticks() devolve TICKS, nao ms. Errar o factor do PIT
      faz o som tocar 2x ou 10x rapido. Ver Detectar_Hz().
   
   4. CARGA
      sys_fat_read_at devolve 0 em sucesso. O custo e por CHAMADA
      (percorre a cadeia FAT), nao por byte. Ler em blocos grandes.
   
   5. FPU
      O decoder MP3 usa float e SSE2. O kernel tem de guardar/restaurar
      o estado da FPU/XMM nas trocas de contexto.
   
   ---------------------------------------------------------------------------
   DOIS MOTORES DE DESCODIFICACAO
   
   g_mot       reproducao sequencial
   g_mot_wave  analise da forma de onda, incremental
   
   Partilhar o estado corromperia o bit reservoir de ambos. Por isso o
   mp3_motor expoe contextos explicitos.
   
   ---------------------------------------------------------------------------
   A AMOSTRA ORFA (bug subtil, vale registar)
   
   O conversor interpola entre DOIS pontos consecutivos. Como 44100/48000
   nao divide 1152, sobra sempre 1 amostra no fim do buffer MP3. Com 1
   amostra nao ha par, o conversor retornava 0 e o leitor declarava fim.
   
   Solucao: AP_MP3_Garantir() guarda essa amostra no inicio do buffer e
   descodifica o frame seguinte logo a seguir. A fronteira fica continua.
   O buffer tem +2 int16 de capacidade para isso ser possivel sem copia.
   
   ---------------------------------------------------------------------------
   FONTES DE AMOSTRAS
   ---------------------------------------------------------------------------
   O conversor pede amostras por AP_Fonte_LR(), que despacha por g_fx.tipo.
   Para adicionar FLAC ou OGG:
     1. parser e decoder em modulos separados
     2. novo valor no enum FonteTipo
     3. ramo em AP_Fonte_LR(), AP_Fonte_Disponiveis(), AP_Abrir()
     4. extensao em tipo_da_extensao()
   Nada mais muda: interface e temporizacao sao agnosticas.
   
   ---------------------------------------------------------------------------
   CONTROLOS
   ---------------------------------------------------------------------------
   setas cima/baixo    navegar        ESPACO/ENTER  tocar/pausa
   PGUP/PGDN/HOME/END  navegacao      S             parar
   setas esq/dir       +-10 s         B             benchmark
   N / P               proxima/ant    R             recarregar lista
   [ / ]               velocidade     \             velocidade 100%
   keypad +/-          volume         , / .         balanco
   M                   mute           F1/ESC        menu
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

#include "WP_CONFIG.H"
#include "WP_RUNTIME.H"
#include "mp3_parser.h"
#include "mp3_motor.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

/* ============================================================================
   [1] CONSTANTES
============================================================================ */

#define APP_TITLE   CFG_NOME_APP " " CFG_VERSAO

/* bloco de audio: 40 ms @48kHz = 1920 frames = 7680 bytes */
#define AP_BLOCO_FRAMES    1920
#define AP_MAX_BLOCOS      2
#define AP_WAVE_REAL       154

/* carga: 256 KB por iteracao. O custo e por syscall. */
#define AP_CARGA_BLOCO     (256u*1024u)

#define AP_ARRANQUE_BLOCOS 3
#define AP_SOLUCO_MAX_MS   300u

/* analise da onda: frames por passo. 8 frames ~200 ms de audio,
   distribuidos por varios segundos sem bloquear a interface. */
#define WAVE_PASSO_FRAMES  8

/* debounce: duas camadas independentes */
#define CLIQUE_MS          220u
#define CLIQUE_DIST        12
#define ACAO_MS            200u

enum {
    AC_PLAY=0, AC_PAUSA, AC_STOP, AC_ANT, AC_PROX,
    AC_REW, AC_FWD, AC_SEEK, AC_BENCH,
    AC_VEL_MENOS, AC_VEL_MAIS, AC_VEL_RESET,
    AC_BAL_L, AC_BAL_R, AC_TOTAL
};

#define VEL_MIN     25
#define VEL_MAX     200
#define VEL_PASSO   5
#define VEL_NORMAL  100

/* rampa de ganho: 8 ms a 48 kHz. Evita cliques ao mudar volume. */
#define RAMPA_FRAMES  384

int my_app_slot = -1;
TGUIEnvironment MyApp;

static int wp_no_menu = 1;

/* ---------------------------------------------------------------------------
   NAVEGACAO DE UNIDADES E DIRECTORIOS
   
   Padrao identico ao gfile.c, que e o nucleo comprovado:
     NAVEGAR: set_drive -> bind -> chdir("/") -> chdir(comp) relativos
     OPERAR:  syscall com caminho COMPLETO ("D:/pasta/x.mp3"); o kernel
              resolve a unidade pelo prefixo
   
   Sem isto so tinhamos a unidade montada no arranque (C:).
--------------------------------------------------------------------------- */
#define AP_PATH_CAP   256
#define AP_DIR_MAX    2048

#ifndef ATTR_DIR
#define ATTR_DIR      0x10
#endif

/* ---- botoes de unidade ----
   Desenhados por nos, clique tratado antes do motor. Nao dependem de
   constantes KB_* que podem nao existir no SDK.
   
   Geometria calculada em Render_Cenario e guardada aqui para o hit-test
   usar exactamente os mesmos rectangulos. */
#define AP_UNID_N     3
#define AP_UNID_W     26
#define AP_UNID_H     16
#define AP_UNID_GAP   4

static int  g_unid_x[AP_UNID_N];
static int  g_unid_y = 0;
static const char g_unid_letra[AP_UNID_N] = { 'C','D','E' };

/* pressao: o Explorer reenvia has_click_event enquanto o botao esta down.
   Sem isto um clique fisico trocaria de unidade varias vezes. */
static bool g_press_ativa = false;
static bool g_clique_nosso = false;

/* ============================================================================
   [2] ESTADO
============================================================================ */

enum { FONTE_NENHUMA=0, FONTE_WAV, FONTE_MP3 };

typedef struct {
    char     nome[AP_NOME_MAX];
    uint32_t tamanho;
    uint8_t  tipo;
} Entrada;

typedef struct {
    char     nome[AP_NOME_MAX];        /* caminho COMPLETO: "D:/mus/x.mp3" */
    char     nome_curto[AP_NOME_MAX];  /* so a folha: "x.mp3" */
    uint8_t  tipo;

    /* comum */
    uint32_t sample_rate;
    uint16_t canais;
    uint32_t total_frames;
    uint32_t duracao_ms;
    int      valido;

    /* WAV */
    uint32_t data_off;
    uint32_t data_bytes;
    uint16_t bits;
    uint16_t formato;

    /* MP3 */
    uint16_t bitrate_kbps;
    uint16_t samples_por_frame;
    int      vbr;
} Faixa;

enum { EST_PARADO=0, EST_TOCANDO, EST_PAUSA };

static Entrada g_lista[AP_MAX_FICHEIROS];
static int  g_n_fich=0, g_sel=0, g_topo=0;

static Faixa g_fx;

static int      g_estado=EST_PARADO;
static uint32_t g_frame_pos=0;      /* amostras de entrada consumidas */
static int      g_sid=-1;
static int      g_mudo=0;

/* ---- buffers WAV ---- */
static uint8_t* g_ram=NULL;
static uint32_t g_ram_bytes=0;
static uint32_t g_ram_total=0;
static uint32_t g_ram_pos=0;

static uint8_t  g_in[AP_BLOCO_BYTES]     __attribute__((aligned(16)));
static int16_t  g_out[AP_OUT_FRAMES*2]   __attribute__((aligned(16)));
static uint32_t g_in_tem=0;
static uint32_t g_in_usados=0;
static uint32_t g_file_off=0;
static uint32_t g_rs_frac=0;

/* ---- MP3: reproducao ----
   O cursor no stream pertence ao motor, nao a nos.
   +2 int16 no buffer para a amostra orfa da fronteira. */
static mp3_info_t  g_mp3;
static mp3_index_t g_mp3idx;
static uint8_t*    g_mp3ram=NULL;
static uint32_t    g_mp3ram_bytes=0;
static uint32_t    g_mp3ram_total=0;

static mp3_motor_t g_mot;
static int16_t  g_mp3pcm[MP3_MOTOR_MAX_PCM + 2];
static uint32_t g_mp3pcm_n=0;
static uint32_t g_mp3pcm_pos=0;

/* diagnostico do decoder */
static uint32_t g_mp3d_ok=0;
static uint32_t g_mp3d_saltados=0;
static int      g_mp3d_erro=0;
static uint32_t g_mp3d_us=0;
static uint32_t g_mp3d_max_us=0;

/* ---- MP3: analise da forma de onda ----
   Estados: 0=inactiva 1=a correr 2=concluida */
static mp3_motor_t g_mot_wave;
static int16_t  g_wave_pcm[MP3_MOTOR_MAX_PCM];
static int      g_wave_estado=0;
static uint32_t g_wave_frame=0;
static int32_t  g_wave_pico[AP_WAVE_REAL];
static uint32_t g_wave_cnt[AP_WAVE_REAL];
static uint32_t g_wave_frames_por_ponto=1;

/* ---- carga ---- */
static int      g_carga_ativa=0;
static int      g_carga_so_bench=0;
static uint32_t g_carga_blocos=0;
static uint64_t g_carga_t0=0;
static uint64_t g_bloco_t0=0;
static uint64_t g_bloco_ultimo_ms=0;
static uint64_t g_bloco_max_ms=0;
static uint32_t g_syscalls_carga=0;
static int      g_hz=100;
static int      g_hz_fonte=0;

static uint32_t g_res_ms=0;
static uint32_t g_res_kbps=0;
static int      g_res_valido=0;

/* ---- controlos ---- */
static int      g_velocidade=VEL_NORMAL;
static int      g_balanco=0;
static int32_t  g_ganho_l_q8=256, g_ganho_r_q8=256;
static int32_t  g_alvo_l_q8=256,  g_alvo_r_q8=256;
static int      g_clip_l=0, g_clip_r=0;
static uint32_t g_clip_total=0;

/* ---- diagnostico do ring ---- */
static uint64_t g_aud_blocos=0;
static uint64_t g_aud_bytes_pedidos=0;
static uint64_t g_aud_bytes_aceites=0;

/* ---- debounce ---- */
static uint64_t g_clique_t=0;
static int      g_clique_x=-9999, g_clique_y=-9999;
static uint64_t g_acao_t[AC_TOTAL];
static int      g_btn_flash=-1, g_btn_flash_frames=0;

/* ---- waveform, VU, espectro ---- */
static int16_t g_wave[AP_WAVE_PONTOS];
static int     g_wave_n=0;
static int     g_vu_l=0, g_vu_r=0;
static int     g_bands[16];

/* ---- orcamento temporal, em FRAMES DE SAIDA ---- */
static uint64_t wp_aud_t0=0;
static uint64_t wp_frames_feitos=0;
static int      wp_aud_ini=0;

static char g_msg[96];
static int  g_msg_timer=0;
static int  g_tick=0;

/* ---- navegacao ---- */
static char g_drive = 'C';
static char g_path[AP_PATH_CAP] = "C:/";
static int  g_ultimo_rc_drive = 0;
static bool g_fs_aberta = false;

/* ============================================================================
   [3] PROTOTIPOS
   
   So os que sao usados antes da definicao. Os restantes ficam na ordem
   natural de leitura.
============================================================================ */

static void Render_Cenario(void);
static void Render_Painel(void);
static void Render_Tudo(void);
static void Flush(void);
static void AP_Recarregar_Lista(void);
static void AP_Fechar(void);
static void AP_Parar(void);
static void AP_Iniciar_Carga(int so_bench);
static void AP_Proxima(int dir);
static void AP_Reset_Stream(void);
static void AP_Libertar(void);
static void AP_Seek_Frame(uint32_t alvo);
static uint32_t AP_Passo(void);
static uint32_t AP_MP3_Garantir(void);
static void AP_Wave_Iniciar(void);
static int  AP_Wave_Passo(void);
static uint32_t Shade(uint32_t c,int d);
static uint32_t Mistura(uint32_t a,uint32_t b,int pct);
static void Borda(int x,int y,int w,int h,uint32_t cor);
static void Msg(const char* m);
static uint32_t ticks_ms(uint64_t t);
static void Atualizar_Ganho(void);
static int  AP_Fonte_LR(uint32_t idx,int* L,int* R);
static uint32_t AP_Fonte_Disponiveis(void);
static void AP_Fonte_Consumir(uint32_t n);
static void AP_Ir_Unidade(char letra);
static void AP_Subir(void);

/* ============================================================================
   [4] HELPERS DE TEXTO
   
   Definidos ANTES de quem os usa. O tam_curto precisa de num_cat e s_cat,
   por isso vem depois deles — era a causa dos avisos de declaracao
   implicita na versao anterior.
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

static void Msg(const char* m){ s_copy(g_msg,sizeof(g_msg),m); g_msg_timer=110; }

static int str_igual(const char* a,const char* b){
    if(!a||!b) return 0;
    while(*a&&*b){ if(*a!=*b) return 0; a++;b++; }
    return (*a=='\0'&&*b=='\0');
}

/* tamanho compacto: KB ate 9999, depois MB com 1 decimal.
   "11892/11892 KB" (15 chars) passa a "11.6M/11.6M" (11 chars) e nunca
   sai do painel, mesmo com ficheiros grandes. */
static void tam_curto(uint32_t bytes,char* out,size_t n){
    out[0]='\0';
    uint32_t kb=bytes/1024u;
    if(kb<10000u){
        num_cat(out,n,(int)kb);
        s_cat(out,n,"K");
    } else {
        num_cat(out,n,(int)(kb/1024u));
        s_cat(out,n,".");
        num_cat(out,n,(int)((kb%1024u)*10u/1024u));
        s_cat(out,n,"M");
    }
}

static void tempo_txt(uint32_t ms,char* out,size_t n){
    uint32_t s=ms/1000,m=s/60; s%=60;
    out[0]='\0';
    if(m<10)s_cat(out,n,"0");
    num_cat(out,n,(int)m);
    s_cat(out,n,":");
    if(s<10)s_cat(out,n,"0");
    num_cat(out,n,(int)s);
}

static void tempo_curto(uint32_t ms,char* out,size_t n){
    out[0]='\0';
    num_cat(out,n,(int)(ms/1000));
    s_cat(out,n,".");
    num_cat(out,n,(int)((ms%1000)/100));
    s_cat(out,n,"s");
}

/* ============================================================================
   [5] HELPERS GRAFICOS E DE BYTES
============================================================================ */

static uint32_t Shade(uint32_t c,int d){
    int r=(int)((c>>16)&0xFF)+d,g=(int)((c>>8)&0xFF)+d,b=(int)(c&0xFF)+d;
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
    int l=ab+(bb-ab)*pct/100;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)l;
}

static void Borda(int x,int y,int w,int h,uint32_t cor){
    if(w<=0||h<=0) return;
    graphics_fill_rect(x,y,w,1,cor);
    graphics_fill_rect(x,y+h-1,w,1,cor);
    graphics_fill_rect(x,y,1,h,cor);
    graphics_fill_rect(x+w-1,y,1,h,cor);
}

static uint32_t rd32(const uint8_t* p){
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|
           ((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}

static uint16_t rd16(const uint8_t* p){
    return (uint16_t)((uint32_t)p[0]|((uint32_t)p[1]<<8));
}

static int tag_eq(const uint8_t* p,const char* t){
    return p[0]==(uint8_t)t[0]&&p[1]==(uint8_t)t[1]&&
           p[2]==(uint8_t)t[2]&&p[3]==(uint8_t)t[3];
}

static uint8_t tipo_da_extensao(const char* n){
    int len=(int)strlen(n);
    if(len<4) return FONTE_NENHUMA;
    const char* e=n+len-4;
    if(e[0]!='.') return FONTE_NENHUMA;
    char a=e[1],b=e[2],c=e[3];
    if(a>='A'&&a<='Z')a+=32;
    if(b>='A'&&b<='Z')b+=32;
    if(c>='A'&&c<='Z')c+=32;
    if(a=='w'&&b=='a'&&c=='v') return FONTE_WAV;
    if(a=='m'&&b=='p'&&c=='3') return FONTE_MP3;
    return FONTE_NENHUMA;
}

/* ============================================================================
   [6] RELOGIO — CALIBRACAO DO PIT
   
   get_system_ticks() devolve TICKS. Sem o factor certo o orcamento
   produz audio a velocidade errada. Sintoma observado durante o
   desenvolvimento: voz com tonalidade correcta mas 2-3x rapida.
============================================================================ */

static uint32_t ticks_ms(uint64_t t){
    if(g_hz<=0) return 0;
    return (uint32_t)((t*1000ULL)/(uint64_t)g_hz);
}

static uint64_t agora_ms(void){ return (uint64_t)ticks_ms(get_system_ticks()); }

static void Detectar_Hz(void){
    /* Se o teu SDK expoe sys_timer_stats, activa este bloco:
       e a fonte exacta, melhor que qualquer calibracao. */
#if 0
    {
        sys_timer_stats_t ts;
        if(sys_timer_stats(&ts)==0 && ts.pit_freq_hz>0){
            g_hz=(int)ts.pit_freq_hz;
            g_hz_fonte=1;
            return;
        }
    }
#endif
    uint64_t melhor=0;
    for(int t=0;t<2;t++){
        uint64_t t0=get_system_ticks();
        sys_sleep(500);
        uint64_t d=get_system_ticks()-t0;
        if(d>melhor)melhor=d;
    }
    uint32_t hz=(uint32_t)(melhor*2ULL);
    if(hz<50||hz>2000){ hz=100; g_hz_fonte=0; }
    else g_hz_fonte=2;
    g_hz=(int)hz;
}

/* ============================================================================
   [6b] UNIDADES, SESSAO DE FILESYSTEM E CAMINHOS
   
   A sequencia importa: sem o bind e o chdir("/") inicial, os chdir
   relativos falham silenciosamente. Copiado do gfile.c.
   
   O retry do EHCI e necessario porque o pendrive pode ainda nao estar
   enumerado quando pedimos a unidade. Sem ele, D: falha na primeira
   tentativa mesmo com o disco ligado.
============================================================================ */

static int letra_para_drive(char L){
    if(L=='c'||L=='C'||L=='0') return 0;
    if(L=='d'||L=='D'||L=='1') return 1;
    if(L=='e'||L=='E'||L=='2') return 2;
    return -1;
}

static char drive_para_letra(int d){
    if(d==0) return 'C';
    if(d==1) return 'D';
    if(d==2) return 'E';
    return '?';
}

static void drive_root_str(char* out,size_t n,char letra){
    if(!out||n<4) return;
    out[0]=letra; out[1]=':'; out[2]='/'; out[3]='\0';
}

static const char* drive_motivo(void){
    switch(g_ultimo_rc_drive){
        case DRIVE_BUSY:   return "unidade ocupada";
        case DRIVE_ABSENT: return "pendrive ausente ou nao-FAT32";
        case 0:            return "unidade invalida";
        default:           return "falha ao aceder";
    }
}

static bool ap_trocar_unidade(int drv){
    if(drv<0||drv>2){ g_ultimo_rc_drive=0; return false; }
    int rc=sys_set_drive((uint8_t)drv);
    if(rc==DRIVE_ABSENT && (drv==DEV_USB1||drv==DEV_USB2)){
        sys_ehci_bus_retry();
        if(sys_ehci_bus_ready()==1) rc=sys_set_drive((uint8_t)drv);
    }
    g_ultimo_rc_drive=rc;
    if(rc!=DRIVE_OK) return false;
    sys_fs_release();
    g_drive=drive_para_letra(drv);
    return true;
}

static void ap_fs_close(void){
    if(g_fs_aberta){ sys_fs_release(); g_fs_aberta=false; }
}

/* Abre uma sessao no directorio do caminho. O caller faz ap_fs_close(). */
static bool ap_fs_open(const char* clean){
    if(!clean) return false;
    ap_fs_close();

    int drv=letra_para_drive(clean[0]);
    if(clean[1]!=':'||drv<0){
        drv=letra_para_drive(g_drive);
        if(drv<0) return false;
    }

    if(drv!=letra_para_drive(g_drive)){
        if(!ap_trocar_unidade(drv)) return false;
    } else {
        int rc=sys_set_drive((uint8_t)drv);
        if(rc!=DRIVE_OK){
            if(rc==DRIVE_ABSENT && (drv==DEV_USB1||drv==DEV_USB2)){
                sys_ehci_bus_retry();
                if(sys_ehci_bus_ready()==1) rc=sys_set_drive((uint8_t)drv);
            }
            if(rc!=DRIVE_OK){ g_ultimo_rc_drive=rc; return false; }
        }
    }

    if(sys_fs_bind((uint8_t)drv)) g_fs_aberta=true;

    if(sys_fat_chdir("/")!=0)
        if(sys_fat_chdir("0:/")!=0){ ap_fs_close(); return false; }

    const char* p=clean;
    if(p[0]&&p[1]==':') p+=2;
    while(*p && (*p=='/'||*p=='\\')) p++;

    while(*p){
        char comp[64]; int i=0;
        while(*p && *p!='/' && *p!='\\' && i<63) comp[i++]=*p++;
        comp[i]='\0';
        while(*p && (*p=='/'||*p=='\\')) p++;
        if(!comp[0]||str_igual(comp,".")) continue;
        if(str_igual(comp,"..")){ ap_fs_close(); return false; }
        if(sys_fat_chdir(comp)!=0){ ap_fs_close(); return false; }
    }
    return true;
}

/* ---- caminhos ---- */

static void ap_path_canon(char* out,size_t n,const char* in){
    char raiz[8];
    drive_root_str(raiz,sizeof(raiz),g_drive);

    if(!in||!in[0]){ s_copy(out,n,raiz); return; }

    char tmp[AP_PATH_CAP];

    if(in[0]&&in[1]==':'){
        s_copy(tmp,sizeof(tmp),in);
        int d=letra_para_drive(tmp[0]);
        tmp[0]=(d>=0)?drive_para_letra(d):g_drive;
        if(tmp[2] && tmp[2]!='/' && tmp[2]!='\\'){
            size_t l=strlen(tmp);
            if(l<AP_PATH_CAP-2){
                for(size_t k=l+1;k>2;k--) tmp[k]=tmp[k-1];
                tmp[2]='/';
            }
        } else if(!tmp[2]){ tmp[2]='/'; tmp[3]='\0'; }
    }
    else if(in[0]=='/'||in[0]=='\\'){
        s_copy(tmp,sizeof(tmp),raiz);
        s_cat(tmp,sizeof(tmp),in+1);
    }
    else {
        s_copy(tmp,sizeof(tmp),raiz);
        s_cat(tmp,sizeof(tmp),in);
    }

    for(char* p=tmp;*p;p++) if(*p=='\\') *p='/';
    size_t len=strlen(tmp);
    while(len>3 && tmp[len-1]=='/') tmp[--len]='\0';
    s_copy(out,n,tmp);
}

static void ap_path_join(char* out,size_t n,const char* base,const char* name){
    s_copy(out,n,base?base:g_path);
    size_t len=strlen(out);
    if(len>0 && out[len-1]!='/' && out[len-1]!='\\') s_cat(out,n,"/");
    if(name){
        while(*name && (*name=='/'||*name=='\\')) name++;
        s_cat(out,n,name);
    }
}

static void ap_path_parent(char* out,size_t n,const char* cur){
    char letra=(cur&&cur[0]&&cur[1]==':')?cur[0]:g_drive;
    char raiz[8];
    drive_root_str(raiz,sizeof(raiz),letra);
    s_copy(out,n,cur?cur:raiz);
    int len=(int)strlen(out);
    while(len>0 && (out[len-1]=='/'||out[len-1]=='\\')) out[--len]='\0';
    while(len>0 && out[len-1]!='/' && out[len-1]!='\\') len--;
    if(len<=2) s_copy(out,n,raiz);
    else out[len]='\0';
}

/* caminho completo de um ficheiro da lista, para as syscalls */
static void ap_full(char* out,size_t n,const char* nome){
    ap_path_join(out,n,g_path,nome);
}

/* so a folha de um caminho, para mostrar e comparar */
static const char* ap_leaf(const char* path){
    if(!path) return "";
    const char* last=NULL;
    for(const char* p=path;*p;p++) if(*p=='/'||*p=='\\') last=p;
    return last?last+1:path;
}

/* ============================================================================
   [7] DEBOUNCE
   
   O has_click_event do WM fica a 1 varios frames. Sem proteccao um
   clique fisico dispara a accao repetidamente.
============================================================================ */

static int clique_aceite(int x,int y){
    uint64_t t=agora_ms();
    int dx=x-g_clique_x, dy=y-g_clique_y;
    if(dx<0)dx=-dx; if(dy<0)dy=-dy;
    int moveu=(dx>CLIQUE_DIST||dy>CLIQUE_DIST);
    int passou=(t-g_clique_t)>=CLIQUE_MS;
    if(!moveu&&!passou) return 0;
    g_clique_t=t; g_clique_x=x; g_clique_y=y;
    return 1;
}

/* ---------------------------------------------------------------------------
   HIT DOS BOTOES DE UNIDADE
   
   Devolve o indice (0..2) ou -1. Usa a geometria que o Render calculou,
   para nunca haver divergencia entre o que se ve e onde se clica.
--------------------------------------------------------------------------- */
static int Hit_Unidade(int mx,int my){
    if(g_unid_y==0) return -1;
    if(my<g_unid_y || my>=g_unid_y+AP_UNID_H) return -1;
    for(int u=0;u<AP_UNID_N;u++){
        if(mx>=g_unid_x[u] && mx<g_unid_x[u]+AP_UNID_W) return u;
    }
    return -1;
}

static int acao_pronta(int id){
    if(id<0||id>=AC_TOTAL) return 0;
    uint64_t t=agora_ms();
    if((t-g_acao_t[id])<ACAO_MS) return 0;
    g_acao_t[id]=t;
    return 1;
}

static void btn_flash(int idx){ g_btn_flash=idx; g_btn_flash_frames=8; }

/* ============================================================================
   [8] GANHO COM RAMPA
   
   Mudar volume instantaneamente cria descontinuidade = clique audivel.
   Interpolando ao longo de 8 ms a transicao desaparece.
   
   Q8 (256 = unitario) para nao usar floats no caminho quente.
   Balanco atenua o lado oposto, nunca amplifica: nao introduz clip.
============================================================================ */

static void Atualizar_Ganho(void){
    int vol=g_mudo?0:Cfg.volume;
    int32_t base=(int32_t)(vol*256/100);
    int32_t l=base,r=base;
    if(g_balanco<0)      r=r*(100+g_balanco)/100;
    else if(g_balanco>0) l=l*(100-g_balanco)/100;
    g_alvo_l_q8=l;
    g_alvo_r_q8=r;
}

static inline int32_t rampa_passo(int32_t a,int32_t alvo,int32_t p){
    if(a<alvo){ a+=p; if(a>alvo)a=alvo; }
    else if(a>alvo){ a-=p; if(a<alvo)a=alvo; }
    return a;
}

/* ============================================================================
   [9] FONTE WAV — conversao de amostras
   
   PCM 8 unsigned, 16/24/32 signed, IEEE float32.
   Multicanal reduzido a stereo por media de pares.
============================================================================ */

static inline int wav_amostra16(const uint8_t* p){
    if(g_fx.formato==3){
        uint32_t u=rd32(p);
        uint32_t sig=u>>31;
        int exp=(int)((u>>23)&0xFF)-127;
        uint32_t man=(u&0x7FFFFF)|0x800000u;
        if(exp>15) return sig?-32768:32767;
        if(exp<-16) return 0;
        int shift=exp-8;
        int32_t v;
        if(shift>=0){
            if(shift>8) return sig?-32768:32767;
            v=(int32_t)(man<<shift);
        } else v=(int32_t)(man>>(-shift));
        if(v>32767)v=32767;
        return sig?-(int)v:(int)v;
    }
    switch(g_fx.bits){
        case 8:  return ((int)p[0]-128)*256;
        case 16: return (int)(int16_t)rd16(p);
        case 24: {
            int u=(int)p[0]|((int)p[1]<<8)|((int)p[2]<<16);
            if(u&0x800000) u-=0x1000000;
            return u>>8;
        }
        default: return (int)((int32_t)rd32(p)>>16);
    }
}

static void wav_frame_lr(const uint8_t* base,uint32_t idx,int* L,int* R){
    uint32_t bs=g_fx.bits/8;
    uint32_t bf=(uint32_t)g_fx.canais*bs;
    const uint8_t* p=base+idx*bf;

    if(g_fx.canais==1){
        int v=wav_amostra16(p);
        *L=v; *R=v;
    } else if(g_fx.canais==2){
        *L=wav_amostra16(p);
        *R=wav_amostra16(p+bs);
    } else {
        int sl=0,sr=0,nl=0,nr=0;
        for(int c=0;c<g_fx.canais;c++){
            int v=wav_amostra16(p+c*bs);
            if(c%2==0){ sl+=v; nl++; }
            else      { sr+=v; nr++; }
        }
        *L=nl?sl/nl:0;
        *R=nr?sr/nr:0;
    }
}

/* ============================================================================
   [10] FONTE MP3 — gestao do buffer de PCM
   
   O motor mantem o cursor no stream. Pedimos frames e guardamos o PCM.
   
   A AMOSTRA ORFA: o conversor interpola entre dois pontos. Como
   44100/48000 nao divide 1152, sobra sempre 1 amostra no fim do buffer.
   Guardamo-la no inicio e descodificamos o frame seguinte logo a seguir
   — a fronteira fica continua, sem clique e sem encravar.
   
   Saltos (ID3, lixo) nao contam como falha: o motor avanca sozinho e
   reporta bytes_consumidos > 0 com frames == 0.
============================================================================ */

static uint32_t AP_MP3_Garantir(void){
    if(!g_mp3ram) return 0;

    uint32_t sobra=(g_mp3pcm_n>g_mp3pcm_pos)?(g_mp3pcm_n-g_mp3pcm_pos):0;
    if(sobra>=2) return sobra;

    /* guarda a amostra orfa no inicio do buffer */
    uint32_t guarda=0;
    if(sobra==1){
        int16_t l=g_mp3pcm[g_mp3pcm_pos*2];
        int16_t r=g_mp3pcm[g_mp3pcm_pos*2+1];
        g_mp3pcm[0]=l; g_mp3pcm[1]=r;
        guarda=1;
    }

    /* descodifica directamente para depois da amostra guardada.
       O buffer tem +2 int16, por isso cabe um frame completo. */
    uint32_t n=0;
    for(int t=0;t<64;t++){
        if(mp3_motor_restantes(&g_mot)==0) break;

        mp3_motor_info_t r;
        uint64_t t0=get_system_ticks();
        n=mp3_motor_proximo(&g_mot,g_mp3pcm+guarda*2,MP3_MOTOR_MAX_PCM,&r);
        uint32_t us=(uint32_t)(get_system_ticks()-t0)*1000;
        g_mp3d_us=us;
        if(us>g_mp3d_max_us) g_mp3d_max_us=us;

        if(n>0){ g_mp3d_ok++; g_mp3d_erro=0; break; }
        if(r.bytes_consumidos==0){ g_mp3d_erro=r.erro; n=0; break; }
        g_mp3d_saltados++;
        g_mp3d_erro=r.erro;
    }

    if(n==0){
        g_mp3pcm_n=guarda; g_mp3pcm_pos=0;
        return guarda;
    }

    g_mp3pcm_n=guarda+n;
    g_mp3pcm_pos=0;
    return g_mp3pcm_n;
}

/* ============================================================================
   [11] LISTA DE FICHEIROS
============================================================================ */

/* ============================================================================
   [11] LISTA DE FICHEIROS
   
   Percorre o directorio actual, nao a raiz. Usa a sessao de filesystem
   do padrao gfile: set_drive -> bind -> chdir.
============================================================================ */

static void AP_Recarregar_Lista(void){
    g_n_fich=0; g_sel=0; g_topo=0;

    if(!ap_fs_open(g_path)){
        char m[128]; m[0]='\0';
        s_copy(m,sizeof(m),"Erro: ");
        s_cat(m,sizeof(m),drive_motivo());
        Msg(m);
        return;
    }

    char nome[AP_NOME_MAX];
    file_info_t fi;

    for(int i=0;i<AP_DIR_MAX && g_n_fich<AP_MAX_FICHEIROS;i++){
        if(sys_fat_readdir(i,nome,&fi)!=1) break;
        if(fi.attributes & ATTR_DIR) continue;
        uint8_t t=tipo_da_extensao(nome);
        if(t==FONTE_NENHUMA) continue;
        s_copy(g_lista[g_n_fich].nome,AP_NOME_MAX,nome);
        g_lista[g_n_fich].tamanho=fi.size;
        g_lista[g_n_fich].tipo=t;
        g_n_fich++;
    }

    ap_fs_close();

    if(g_n_fich==0){
        char m[96]; m[0]='\0';
        s_copy(m,sizeof(m),"Sem audio em ");
        s_cat(m,sizeof(m),g_path);
        Msg(m);
    } else {
        char m[96]; m[0]='\0';
        num_cat(m,sizeof(m),g_n_fich);
        s_cat(m,sizeof(m)," faixa(s) em ");
        s_cat(m,sizeof(m),g_path);
        Msg(m);
    }
}

/* troca de unidade: vai para a raiz e relê */
static void AP_Ir_Unidade(char letra){
    int drv=letra_para_drive(letra);
    if(drv<0) return;
    if(g_carga_ativa) return;

    AP_Parar();
    AP_Libertar();
    memset(&g_fx,0,sizeof(g_fx));

    char novo[8];
    drive_root_str(novo,sizeof(novo),drive_para_letra(drv));

    if(!ap_fs_open(novo)){
        char m[128]; m[0]='\0';
        s_copy(m,sizeof(m),novo);
        s_cat(m,sizeof(m)," — ");
        s_cat(m,sizeof(m),drive_motivo());
        Msg(m);
        ap_fs_close();
        return;
    }
    ap_fs_close();

    g_drive=drive_para_letra(drv);
    s_copy(g_path,sizeof(g_path),novo);
    g_ultimo_rc_drive=DRIVE_OK;
    AP_Recarregar_Lista();
}

/* sobe um nivel de directorio */
static void AP_Subir(void){
    if(g_carga_ativa) return;
    char novo[AP_PATH_CAP];
    ap_path_parent(novo,sizeof(novo),g_path);
    if(str_igual(novo,g_path)) return;

    if(!ap_fs_open(novo)){ Msg("Falha a subir"); ap_fs_close(); return; }
    ap_fs_close();

    AP_Parar();
    AP_Libertar();
    memset(&g_fx,0,sizeof(g_fx));
    s_copy(g_path,sizeof(g_path),novo);
    AP_Recarregar_Lista();
}

/* ============================================================================
   [12] ABRIR WAV — parser RIFF
============================================================================ */

/* ============================================================================
   [12] ABRIR WAV — parser RIFF
   
   Recebe o nome da folha ("x.wav") e resolve para caminho completo
   ("D:/pasta/x.wav"). As syscalls aceitam o prefixo da unidade e o
   kernel resolve — e assim que conseguimos ler do pendrive.
============================================================================ */

static int AP_Abrir_WAV(const char* nome){
    char full[AP_PATH_CAP];
    ap_full(full,sizeof(full),nome);

    file_info_t fi;
    if(sys_fat_stat(full,&fi)!=0){ Msg("Ficheiro nao encontrado"); return 0; }
    if(fi.size<44){ Msg("Ficheiro demasiado pequeno"); return 0; }

    uint8_t hdr[16];
    if(sys_fat_read_at(full,hdr,12,0)!=0){ Msg("Falha a ler cabecalho"); return 0; }
    if(!tag_eq(hdr,"RIFF")||!tag_eq(hdr+8,"WAVE")){
        Msg("Nao e um RIFF/WAVE");
        return 0;
    }

    uint32_t off=12;
    int achou_fmt=0, achou_data=0;
    uint32_t limite=fi.size;
    int guarda=0;

    while(off+8<=limite && (!achou_fmt||!achou_data) && guarda<64){
        guarda++;
        uint8_t ch[8];
        if(sys_fat_read_at(full,ch,8,off)!=0) break;
        uint32_t sz=rd32(ch+4);

        if(tag_eq(ch,"fmt ")){
            uint8_t f[40];
            uint32_t ler=sz<40?sz:40;
            if(ler<16) break;
            if(sys_fat_read_at(full,f,ler,off+8)!=0) break;
            g_fx.formato     = rd16(f+0);
            g_fx.canais      = rd16(f+2);
            g_fx.sample_rate = rd32(f+4);
            g_fx.bits        = rd16(f+14);
            if(g_fx.formato==0xFFFE && ler>=26)
                g_fx.formato = rd16(f+24);
            achou_fmt=1;
        }
        else if(tag_eq(ch,"data")){
            g_fx.data_off   = off+8;
            g_fx.data_bytes = sz;
            if(sz==0xFFFFFFFFu || g_fx.data_off+sz>limite)
                g_fx.data_bytes = limite - g_fx.data_off;
            achou_data=1;
        }

        uint32_t avanca=sz+(sz&1u);
        if(avanca<1) break;
        uint32_t nova=off+8+avanca;
        if(nova<=off) break;
        off=nova;
    }

    if(!achou_fmt||!achou_data){ Msg("Chunks fmt/data ausentes"); return 0; }
    if(g_fx.formato!=1 && g_fx.formato!=3){ Msg("So PCM/float"); return 0; }
    if(g_fx.canais<1||g_fx.canais>8){ Msg("Canais invalidos"); return 0; }
    if(g_fx.sample_rate<4000||g_fx.sample_rate>192000){ Msg("Rate fora de gama"); return 0; }
    if(g_fx.formato==1){
        if(g_fx.bits!=8&&g_fx.bits!=16&&g_fx.bits!=24&&g_fx.bits!=32){
            Msg("Profundidade nao suportada"); return 0;
        }
    } else if(g_fx.bits!=32){ Msg("Float so 32-bit"); return 0; }

    uint32_t bf=(uint32_t)g_fx.canais*(g_fx.bits/8);
    if(bf==0){ Msg("Frame invalido"); return 0; }
    g_fx.total_frames=g_fx.data_bytes/bf;
    if(g_fx.total_frames==0){ Msg("Sem amostras"); return 0; }

    g_fx.duracao_ms=(uint32_t)(((uint64_t)g_fx.total_frames*1000ULL)/g_fx.sample_rate);
    g_fx.tipo=FONTE_WAV;
    g_fx.valido=1;
    return 1;
}

/* ============================================================================
   [13] ABRIR MP3
   
   VALIDACAO: o parser escreve em g_mp3 e g_mp3idx. Antes de confiar
   confirmamos que os valores sao plausiveis. Um indice corrompido com
   n enorme faz frame[n-1] aceder memoria muito acima da estrutura.
============================================================================ */

static int AP_Abrir_MP3(const char* nome){
    char full[AP_PATH_CAP];
    ap_full(full,sizeof(full),nome);

    if(!mp3_open(full,&g_mp3)){
        Msg("Nao e um MP3 valido");
        return 0;
    }
    if(g_mp3.layer!=MP3_LAYER_III){
        Msg("So Layer III (MP3) suportado");
        return 0;
    }
    if(g_mp3.sample_rate==0 || g_mp3.samples_por_frame==0){
        Msg("Parametros do MP3 invalidos");
        return 0;
    }

    if(!mp3_build_index(full,&g_mp3,&g_mp3idx)){
        Msg("Falha a indexar frames");
        return 0;
    }

    if(g_mp3idx.n==0 || g_mp3idx.n>MP3_MAX_FRAMES){
        Msg("Indice de frames corrompido");
        return 0;
    }
    if(g_mp3idx.frame[0].off < g_mp3.audio_off){
        Msg("Offset do primeiro frame invalido");
        return 0;
    }

    g_fx.tipo              = FONTE_MP3;
    g_fx.sample_rate       = g_mp3.sample_rate;
    g_fx.canais            = g_mp3.canais ? g_mp3.canais : 2;
    g_fx.total_frames      = (uint32_t)((uint64_t)g_mp3idx.n*g_mp3.samples_por_frame);
    g_fx.duracao_ms        = g_mp3.duracao_ms;
    g_fx.bitrate_kbps      = (uint16_t)g_mp3.bitrate_medio;
    g_fx.samples_por_frame = g_mp3.samples_por_frame;
    g_fx.vbr               = g_mp3.vbr;
    g_fx.data_bytes        = g_mp3.audio_bytes;
    g_fx.data_off          = g_mp3.audio_off;
    g_fx.bits              = 0;
    g_fx.formato           = 0;
    g_fx.valido            = 1;
    return 1;
}

/* ---------------------------------------------------------------------------
   AP_Abrir — despacha por tipo
   
   Guarda dois nomes:
     nome       caminho completo ("D:/mus/x.mp3"), para as syscalls de carga
     nome_curto so a folha ("x.mp3"), para comparar com a lista e mostrar
   
   Tem de vir DEPOIS de AP_Abrir_WAV e AP_Abrir_MP3: se viesse antes, o
   compilador geraria declaracoes implicitas com tipos errados.
--------------------------------------------------------------------------- */
static int AP_Abrir(const char* nome,uint8_t tipo){
    memset(&g_fx,0,sizeof(g_fx));

    ap_full(g_fx.nome,AP_NOME_MAX,nome);
    s_copy(g_fx.nome_curto,AP_NOME_MAX,nome);

    for(int k=0;k<AP_WAVE_PONTOS;k++) g_wave[k]=0;
    g_wave_n=0;
    g_wave_estado=0;

    if(tipo==FONTE_WAV) return AP_Abrir_WAV(nome);
    if(tipo==FONTE_MP3) return AP_Abrir_MP3(nome);
    Msg("Formato desconhecido");
    return 0;
}

/* ============================================================================
   [14] FORMA DE ONDA
   
   WAV: picos directos das amostras em RAM, num so passo (rapido).
   
   MP3: analise INCREMENTAL com motor proprio. Um passo por iteracao do
   loop, WAVE_PASSO_FRAMES frames de cada vez. Para 5 minutos sao ~1460
   passos, distribuidos por varios segundos sem bloquear a interface.
   
   Enquanto a analise corre mostramos um perfil provisorio (tamanho dos
   frames, que correlaciona com a energia) e vamos substituindo pelos
   picos reais.
============================================================================ */

static void AP_Wave_Iniciar(void){
    g_wave_estado=0;
    g_wave_frame=0;
    for(int k=0;k<AP_WAVE_REAL;k++){ g_wave_pico[k]=0; g_wave_cnt[k]=0; }

    if(!g_fx.valido){ g_wave_n=0; return; }

    if(g_fx.tipo==FONTE_WAV){
        if(!g_ram){ g_wave_n=0; return; }
        uint32_t bf=(uint32_t)g_fx.canais*(g_fx.bits/8);
        if(bf==0){ g_wave_n=0; return; }

        for(int k=0;k<AP_WAVE_REAL;k++){
            uint64_t fp=((uint64_t)g_fx.total_frames*(uint64_t)k)/AP_WAVE_REAL;
            uint32_t off=(uint32_t)(fp*bf);
            if(off>=g_ram_bytes){ g_wave[k]=0; continue; }
            uint32_t ler=512;
            if(off+ler>g_ram_bytes) ler=g_ram_bytes-off;
            if(ler<bf){ g_wave[k]=0; continue; }

            int pico=0;
            uint32_t nf=ler/bf;
            for(uint32_t i=0;i<nf;i++){
                int v=wav_amostra16(g_ram+off+i*bf);
                if(v<0)v=-v;
                if(v>pico)pico=v;
            }
            if(pico>32767)pico=32767;
            g_wave[k]=(int16_t)pico;
        }
        g_wave_n=AP_WAVE_REAL;
        g_wave_estado=2;
        return;
    }

    if(g_fx.tipo==FONTE_MP3){
        if(!g_mp3ram || g_mp3idx.n==0){ g_wave_n=0; return; }

        /* perfil provisorio imediato */
        uint32_t maxsz=1;
        for(uint32_t i=0;i<g_mp3idx.n;i++)
            if(g_mp3idx.frame[i].size>maxsz) maxsz=g_mp3idx.frame[i].size;
        for(int k=0;k<AP_WAVE_REAL;k++){
            uint32_t f=(uint32_t)(((uint64_t)g_mp3idx.n*(uint64_t)k)/AP_WAVE_REAL);
            if(f>=g_mp3idx.n) f=g_mp3idx.n-1;
            int amp=(int)((uint64_t)g_mp3idx.frame[f].size*28000ULL/maxsz);
            if(amp>32767)amp=32767;
            g_wave[k]=(int16_t)amp;
        }
        g_wave_n=AP_WAVE_REAL;

        g_wave_frames_por_ponto=g_mp3idx.n/AP_WAVE_REAL;
        if(g_wave_frames_por_ponto==0) g_wave_frames_por_ponto=1;

        mp3_motor_abrir(&g_mot_wave,g_mp3ram,g_mp3ram_bytes);
        g_wave_estado=1;
        g_wave_frame=0;
    }
}

/* Um passo da analise. Devolve 1 se ainda ha trabalho. */
static int AP_Wave_Passo(void){
    if(g_wave_estado!=1) return 0;
    if(!g_mp3ram || g_mp3idx.n==0){ g_wave_estado=0; return 0; }

    for(int t=0;t<WAVE_PASSO_FRAMES;t++){
        if(mp3_motor_restantes(&g_mot_wave)==0){ g_wave_estado=2; break; }

        mp3_motor_info_t r;
        uint32_t n=mp3_motor_proximo(&g_mot_wave,g_wave_pcm,
                                     MP3_MOTOR_MAX_PCM,&r);
        if(n==0){
            if(r.bytes_consumidos==0){ g_wave_estado=2; break; }
            continue;   /* saltou ID3 ou lixo */
        }

        /* pico deste frame, maximo dos dois canais */
        int pico=0;
        for(uint32_t i=0;i<n*2;i++){
            int v=g_wave_pcm[i];
            if(v<0)v=-v;
            if(v>pico)pico=v;
        }

        int slot=(int)(g_wave_frame/g_wave_frames_por_ponto);
        if(slot>=AP_WAVE_REAL) slot=AP_WAVE_REAL-1;
        if(pico>g_wave_pico[slot]) g_wave_pico[slot]=pico;
        g_wave_cnt[slot]++;
        g_wave_frame++;

        /* actualiza o grafico progressivamente */
        if(g_wave_pico[slot]>0){
            int v=g_wave_pico[slot];
            if(v>32767)v=32767;
            g_wave[slot]=(int16_t)v;
        }

        if(g_wave_frame>=g_mp3idx.n){ g_wave_estado=2; break; }
    }

    if(g_wave_estado==2){
        /* normaliza: ficheiros quietos ficariam invisiveis */
        int maxp=0;
        for(int k=0;k<AP_WAVE_REAL;k++)
            if(g_wave_pico[k]>maxp) maxp=g_wave_pico[k];
        if(maxp>0 && maxp<16000){
            for(int k=0;k<AP_WAVE_REAL;k++){
                int v=(int)((int64_t)g_wave_pico[k]*28000/maxp);
                if(v>32767)v=32767;
                g_wave[k]=(int16_t)v;
            }
        }
        return 0;
    }
    return 1;
}

/* ============================================================================
   [15] CARGA
   
   Blocos de 256 KB. O custo de sys_fat_read_at e por CHAMADA, nao por
   byte — percorre a cadeia FAT a cada uma.
   
   MP3: carregamos o ficheiro INTEIRO desde o byte 0, incluindo ID3.
   O motor sabe saltar as tags; assim nao dependemos do audio_off estar
   exacto e o sync tem mais contexto.
============================================================================ */

static void AP_Libertar(void){
    if(g_ram){ free(g_ram); g_ram=NULL; }
    if(g_mp3ram){ free(g_mp3ram); g_mp3ram=NULL; }
    g_ram_bytes=0; g_ram_total=0; g_ram_pos=0;
    g_mp3ram_bytes=0; g_mp3ram_total=0;
    g_carga_ativa=0; g_carga_blocos=0; g_carga_so_bench=0;
    g_bloco_ultimo_ms=0; g_bloco_max_ms=0;
    g_mp3pcm_n=0; g_mp3pcm_pos=0;
    g_mp3d_max_us=0;
    g_wave_estado=0; g_wave_frame=0;
}

static int AP_Carga_Preparar(int so_bench){
    AP_Libertar();
    if(!g_fx.valido) return 0;

    uint32_t alvo=0;

    if(g_fx.tipo==FONTE_WAV){
        alvo=g_fx.data_bytes;
        if(alvo==0) return 0;
        if(alvo>AP_PRECARGA_MAX){ Msg("Ficheiro grande — streaming"); return 0; }
        g_ram=(uint8_t*)malloc(alvo);
        if(!g_ram){ Msg("Sem RAM — streaming"); return 0; }
        g_ram_total=alvo;
    }
    else if(g_fx.tipo==FONTE_MP3){
        alvo=g_mp3.ficheiro_size;
        if(alvo==0) return 0;
        if(alvo>AP_PRECARGA_MAX){ Msg("MP3 grande demais para RAM"); return 0; }
        g_mp3ram=(uint8_t*)malloc(alvo);
        if(!g_mp3ram){ Msg("Sem RAM para o MP3"); return 0; }
        g_mp3ram_total=alvo;
    }
    else return 0;

    g_carga_ativa=1;
    g_carga_so_bench=so_bench;
    g_carga_blocos=0;
    g_syscalls_carga=0;
    g_carga_t0=get_system_ticks();
    g_bloco_t0=g_carga_t0;
    g_res_valido=0;
    return 1;
}

static int AP_Carga_Passo(void){
    if(!g_carga_ativa) return 0;

    uint8_t* buf;
    uint32_t feito,total,origem;

    if(g_fx.tipo==FONTE_WAV){
        if(!g_ram){ g_carga_ativa=0; return 0; }
        buf=g_ram; feito=g_ram_bytes; total=g_ram_total;
        origem=g_fx.data_off;
    } else {
        if(!g_mp3ram){ g_carga_ativa=0; return 0; }
        buf=g_mp3ram; feito=g_mp3ram_bytes; total=g_mp3ram_total;
        origem=0;
    }

    uint32_t falta=total-feito;
    if(falta==0){ g_carga_ativa=0; return 0; }

    uint32_t ler=(falta<AP_CARGA_BLOCO)?falta:AP_CARGA_BLOCO;

    if(g_fx.tipo==FONTE_WAV){
        uint32_t bf=(uint32_t)g_fx.canais*(g_fx.bits/8);
        if(bf>0) ler=(ler/bf)*bf;
        if(ler==0) ler=falta;
    }

    g_bloco_t0=get_system_ticks();
    int rc=sys_fat_read_at(g_fx.nome,buf+feito,ler,origem+feito);
    uint64_t dt=get_system_ticks()-g_bloco_t0;
    g_bloco_ultimo_ms=ticks_ms(dt);
    if(g_bloco_ultimo_ms>g_bloco_max_ms) g_bloco_max_ms=g_bloco_ultimo_ms;
    g_syscalls_carga++;

    if(rc!=0){
        g_carga_ativa=0;
        Msg("Carga interrompida");
        return 0;
    }

    feito+=ler;
    g_carga_blocos++;

    if(g_fx.tipo==FONTE_WAV) g_ram_bytes=feito;
    else                     g_mp3ram_bytes=feito;

    if(feito>=total){
        g_carga_ativa=0;
        g_res_ms=ticks_ms(get_system_ticks()-g_carga_t0);
        g_res_kbps = g_res_ms>0 ?
            (uint32_t)(((uint64_t)total*1000ULL)/g_res_ms/1024ULL) : 0;
        g_res_valido=1;

        AP_Wave_Iniciar();

        if(g_carga_so_bench){
            char m[80]; m[0]='\0';
            s_copy(m,sizeof(m),"BENCH: ");
            num_cat(m,sizeof(m),(int)g_res_ms);
            s_cat(m,sizeof(m)," ms  ");
            num_cat(m,sizeof(m),(int)g_res_kbps);
            s_cat(m,sizeof(m)," KB/s");
            Msg(m);
            g_estado=EST_PARADO;
        }
        else {
            g_ram_pos=0; g_frame_pos=0; g_rs_frac=0;
            g_clip_total=0;
            g_mp3pcm_n=0; g_mp3pcm_pos=0;
            g_mp3d_ok=0; g_mp3d_saltados=0; g_mp3d_erro=0;
            if(g_fx.tipo==FONTE_MP3)
                mp3_motor_abrir(&g_mot,g_mp3ram,g_mp3ram_bytes);
            g_estado=EST_TOCANDO;
            wp_aud_ini=0;

            char m[80]; m[0]='\0';
            s_copy(m,sizeof(m),"Carregado em ");
            { char t[16]; tempo_curto(g_res_ms,t,sizeof(t)); s_cat(m,sizeof(m),t); }
            s_cat(m,sizeof(m)," — a tocar");
            Msg(m);
        }
        return 0;
    }
    return 1;
}

/* ============================================================================
   [16] FONTE ABSTRACTA
   
   O conversor pede amostras por indice relativo, sem saber o formato.
   Este e o unico ponto que muda para adicionar formatos.
============================================================================ */

static uint32_t AP_Fonte_Disponiveis(void){
    if(g_fx.tipo==FONTE_WAV){
        uint32_t bf=(uint32_t)g_fx.canais*(g_fx.bits/8);
        if(bf==0) return 0;
        if(g_ram){
            if(g_ram_pos>=g_ram_bytes) return 0;
            return (g_ram_bytes-g_ram_pos)/bf;
        }
        if(g_in_tem<=g_in_usados) return 0;
        return (g_in_tem-g_in_usados)/bf;
    }
    if(g_fx.tipo==FONTE_MP3) return AP_MP3_Garantir();
    return 0;
}

static int AP_Fonte_LR(uint32_t idx,int* L,int* R){
    if(g_fx.tipo==FONTE_WAV){
        const uint8_t* base = g_ram ? (g_ram+g_ram_pos) : (g_in+g_in_usados);
        wav_frame_lr(base,idx,L,R);
        return 1;
    }
    if(g_fx.tipo==FONTE_MP3){
        uint32_t quer=g_mp3pcm_pos+idx;
        if(quer>=g_mp3pcm_n) return 0;
        *L=g_mp3pcm[quer*2];
        *R=g_mp3pcm[quer*2+1];
        return 1;
    }
    return 0;
}

static void AP_Fonte_Consumir(uint32_t n){
    if(g_fx.tipo==FONTE_WAV){
        uint32_t bf=(uint32_t)g_fx.canais*(g_fx.bits/8);
        if(g_ram) g_ram_pos   += n*bf;
        else      g_in_usados += n*bf;
    } else if(g_fx.tipo==FONTE_MP3){
        g_mp3pcm_pos += n;
        if(g_mp3pcm_pos>g_mp3pcm_n) g_mp3pcm_pos=g_mp3pcm_n;
    }
    g_frame_pos += n;
}

/* ============================================================================
   [17] CONVERSOR — reamostragem, ganho, clip, VU, espectro
   
   Interpolacao linear em ponto fixo 16.16.
   passo = (rate_origem << 16) / 48000
   
   Devolve FRAMES DE SAIDA produzidos. Multiplica por 4 para bytes.
============================================================================ */

static uint32_t AP_Converter(void){
    if(!g_fx.valido) return 0;

    uint32_t in_frames=AP_Fonte_Disponiveis();
    if(in_frames<2) return 0;

    uint32_t passo=(uint32_t)(((uint64_t)g_fx.sample_rate<<16)/AP_SAIDA_HZ);
    if(passo==0) passo=1;

    uint32_t produzidos=0,consumidos=0;
    int pico_l=0,pico_r=0,clip_l=0,clip_r=0;

    uint32_t limite=AP_BLOCO_FRAMES;
    if(limite>AP_OUT_FRAMES) limite=AP_OUT_FRAMES;

    int32_t rp=256/RAMPA_FRAMES;
    if(rp<1)rp=1;

    while(produzidos<limite){
        uint32_t i0=consumidos+(g_rs_frac>>16);
        uint32_t i1=i0+1;
        /* precisamos dos DOIS pontos. Se faltar o segundo, paramos sem
           consumir o primeiro — fica para o proximo passo. */
        if(i1>=in_frames) break;

        int L0,R0,L1,R1;
        if(!AP_Fonte_LR(i0,&L0,&R0)) break;
        if(!AP_Fonte_LR(i1,&L1,&R1)) break;

        uint32_t f=g_rs_frac&0xFFFF;
        int L=L0+(int)(((int64_t)(L1-L0)*(int64_t)f)>>16);
        int R=R0+(int)(((int64_t)(R1-R0)*(int64_t)f)>>16);

        g_ganho_l_q8=rampa_passo(g_ganho_l_q8,g_alvo_l_q8,rp);
        g_ganho_r_q8=rampa_passo(g_ganho_r_q8,g_alvo_r_q8,rp);
        L=(int)(((int64_t)L*g_ganho_l_q8)>>8);
        R=(int)(((int64_t)R*g_ganho_r_q8)>>8);

        if(L>32767){L=32767;clip_l++;}
        if(L<-32768){L=-32768;clip_l++;}
        if(R>32767){R=32767;clip_r++;}
        if(R<-32768){R=-32768;clip_r++;}

        g_out[produzidos*2]  =(int16_t)L;
        g_out[produzidos*2+1]=(int16_t)R;
        produzidos++;

        int al=L<0?-L:L, ar=R<0?-R:R;
        if(al>pico_l)pico_l=al;
        if(ar>pico_r)pico_r=ar;

        g_rs_frac+=passo;
        consumidos+=g_rs_frac>>16;
        g_rs_frac&=0xFFFF;
    }

    AP_Fonte_Consumir(consumidos);

    g_vu_l=(g_vu_l*3+pico_l)/4;
    g_vu_r=(g_vu_r*3+pico_r)/4;
    g_clip_l=clip_l; g_clip_r=clip_r;
    g_clip_total+=(uint32_t)(clip_l+clip_r);

    /* espectro aproximado: energia por segmento, peso decrescente.
       Nao e FFT. Quem precisar de real implementa aqui. */
    if(Cfg.spectro && produzidos>0){
        for(int b=0;b<16;b++){
            uint32_t ini=(produzidos*(uint32_t)b)/16;
            uint32_t fim=(produzidos*(uint32_t)(b+1))/16;
            int soma=0,cnt=0;
            for(uint32_t i=ini;i<fim;i+=4){
                int v=g_out[i*2];
                if(v<0)v=-v;
                soma+=v; cnt++;
            }
            int med=cnt?soma/cnt:0;
            med=med*(16-b)/16;
            g_bands[b]=(g_bands[b]*2+med)/3;
        }
    }
    return produzidos;
}

/* ============================================================================
   [18] STREAMING WAV (fallback para ficheiros grandes)
============================================================================ */

static void AP_Reset_Stream(void){
    g_in_tem=0; g_in_usados=0;
    g_file_off=g_fx.data_off;
    g_frame_pos=0; g_ram_pos=0; g_rs_frac=0;
    g_mp3pcm_n=0; g_mp3pcm_pos=0;
    if(g_fx.tipo==FONTE_MP3 && g_mp3ram)
        mp3_motor_abrir(&g_mot,g_mp3ram,g_mp3ram_bytes);
}

static void AP_Compactar(void){
    if(g_in_usados==0) return;
    uint32_t resto=g_in_tem-g_in_usados;
    if(resto>0){
        for(uint32_t i=0;i<resto;i++) g_in[i]=g_in[g_in_usados+i];
    }
    g_in_tem=resto; g_in_usados=0;
}

static uint32_t AP_Encher(void){
    AP_Compactar();
    uint32_t espaco=AP_BLOCO_BYTES-g_in_tem;
    if(espaco<64) return 0;
    uint32_t fim_data=g_fx.data_off+g_fx.data_bytes;
    if(g_file_off>=fim_data) return 0;
    uint32_t ler=espaco;
    if(g_file_off+ler>fim_data) ler=fim_data-g_file_off;
    uint32_t bf=(uint32_t)g_fx.canais*(g_fx.bits/8);
    if(bf>0) ler=(ler/bf)*bf;
    if(ler==0) return 0;
    if(sys_fat_read_at(g_fx.nome,g_in+g_in_tem,ler,g_file_off)!=0) return 0;
    g_in_tem+=ler; g_file_off+=ler;
    return ler;
}

/* envio NAO-BLOCANTE: aceita o parcial e SAI.
   Insistir prende o processo na syscall e congela a interface. */
static void AP_Enviar(int16_t* buf,uint32_t bytes){
    if(g_sid<0){
        int s=sys_audio_open();
        if(s<0) return;
        g_sid=s;
        sys_audio_set_volume((uint8_t)Cfg.volume,g_mudo?true:false);
        Atualizar_Ganho();
    }
    g_aud_bytes_pedidos+=bytes;
    uint32_t off=0;
    while(off<bytes){
        uint32_t resto=bytes-off;
        uint32_t chunk=resto<4096?resto:4096;
        chunk &= ~3u;
        if(chunk==0) break;
        int w=sys_audio_write(g_sid,(uint8_t*)buf+off,chunk);
        if(w<=0) break;
        off+=(uint32_t)w;
        g_aud_bytes_aceites+=(uint64_t)w;
        if(w<(int)chunk) break;
    }
}

/* Devolve FRAMES DE SAIDA produzidos, ou 0 se nao houve.
   O chamador usa isto para o orcamento temporal. */
static uint32_t AP_Passo(void){
    if(!g_fx.valido) return 0;

    if(g_fx.tipo==FONTE_WAV){
        if(g_ram){
            if(g_ram_pos>=g_ram_bytes) return 0;
        } else {
            uint32_t bf=(uint32_t)g_fx.canais*(g_fx.bits/8);
            if(bf==0) return 0;
            uint32_t disp=(g_in_tem-g_in_usados)/bf;
            if(disp<64){
                if(AP_Encher()==0){
                    disp=(g_in_tem-g_in_usados)/bf;
                    if(disp<2) return 0;
                }
            }
        }
    } else if(g_fx.tipo==FONTE_MP3){
        if(!g_mp3ram) return 0;
        /* fim real: nem par no buffer nem stream por ler */
        if(AP_MP3_Garantir()<2) return 0;
    }

    uint32_t n=AP_Converter();
    if(n==0) return 0;
    AP_Enviar(g_out,n*4);
    g_aud_blocos++;
    return n;
}

/* ============================================================================
   [19] CONTROLOS
============================================================================ */

static void AP_Parar(void){
    g_estado=EST_PARADO;
    if(g_sid>=0){
        memset(g_out,0,sizeof(g_out));
        AP_Enviar(g_out,4096);
        sys_audio_close(g_sid);
        g_sid=-1;
    }
    AP_Reset_Stream();
    g_vu_l=g_vu_r=0;
    g_clip_l=g_clip_r=0;
    for(int i=0;i<16;i++) g_bands[i]=0;
    wp_aud_ini=0;
}

static void AP_Iniciar_Carga(int so_bench){
    if(g_n_fich==0) return;
    if(g_sel<0||g_sel>=g_n_fich) return;

    AP_Parar();
    AP_Libertar();
    g_res_valido=0;
    g_clip_total=0;
    g_aud_blocos=0;
    g_aud_bytes_pedidos=0;
    g_aud_bytes_aceites=0;

    if(!AP_Abrir(g_lista[g_sel].nome,g_lista[g_sel].tipo)) return;

    AP_Reset_Stream();

    if(AP_Carga_Preparar(so_bench)){
        g_estado=EST_PARADO;
        Msg(so_bench?"BENCHMARK: so carregar":"A carregar...");
    } else {
        g_estado=EST_TOCANDO;
        wp_aud_ini=0;
    }
}

static void AP_Tocar(void){
    if(g_carga_ativa) return;
    if(g_estado==EST_TOCANDO) return;

    if(g_estado==EST_PAUSA){
        g_estado=EST_TOCANDO;
        wp_aud_ini=0;
        Msg("A tocar");
        return;
    }

    if(!g_fx.valido){ AP_Iniciar_Carga(0); return; }

    int pronto = (g_fx.tipo==FONTE_WAV)
               ? (g_ram && g_ram_bytes>=g_ram_total && g_ram_total>0)
               : (g_mp3ram && g_mp3ram_bytes>=g_mp3ram_total);

    if(pronto){
        g_ram_pos=0; g_frame_pos=0; g_rs_frac=0; g_clip_total=0;
        g_mp3pcm_n=0; g_mp3pcm_pos=0;
        g_mp3d_ok=0; g_mp3d_saltados=0;
        if(g_fx.tipo==FONTE_MP3)
            mp3_motor_abrir(&g_mot,g_mp3ram,g_mp3ram_bytes);
        g_estado=EST_TOCANDO;
        wp_aud_ini=0;
        Msg("A tocar");
    } else AP_Iniciar_Carga(0);
}

static void AP_Pausar(void){
    if(g_carga_ativa) return;
    if(g_estado!=EST_TOCANDO) return;
    g_estado=EST_PAUSA;
    Msg("Pausa");
}

static void AP_Toggle_Play(void){
    if(g_carga_ativa) return;
    if(g_estado==EST_TOCANDO) AP_Pausar();
    else                      AP_Tocar();
}

static void AP_Proxima(int dir){
    if(g_n_fich==0||g_carga_ativa) return;
    int novo;
    if(Cfg.shuffle){
        novo=g_sel;
        for(int t=0;t<8&&novo==g_sel;t++){
            uint32_t r=(uint32_t)get_system_ticks()*(uint32_t)(t+1);
            novo=(int)(r%(uint32_t)g_n_fich);
        }
    } else {
        novo=g_sel+dir;
        if(novo<0)novo=g_n_fich-1;
        if(novo>=g_n_fich)novo=0;
    }
    g_sel=novo;
    if(g_sel<g_topo)g_topo=g_sel;
    if(g_sel>=g_topo+LIST_LINHAS)g_topo=g_sel-LIST_LINHAS+1;
    if(Cfg.autoplay||g_estado!=EST_PARADO) AP_Iniciar_Carga(0);
}

/* ---------------------------------------------------------------------------
   SEEK
   
   WAV: directo, o offset e calculavel.
   
   MP3: o bit reservoir tem ate 511 bytes. Recuar 3 frames fixos pode nao
   bastar em VBR com frames pequenos. O criterio correcto e o do
   minimp3_ex: recuar ate acumular 511 bytes de payload, mais 2 frames
   de margem para o overlap da IMDCT.
--------------------------------------------------------------------------- */
static void AP_Seek_Frame(uint32_t alvo){
    if(!g_fx.valido||g_carga_ativa) return;
    if(alvo>=g_fx.total_frames) alvo=g_fx.total_frames-1;

    if(g_fx.tipo==FONTE_WAV){
        uint32_t bf=(uint32_t)g_fx.canais*(g_fx.bits/8);
        g_frame_pos=alvo;
        g_file_off=g_fx.data_off+alvo*bf;
        g_ram_pos=alvo*bf;
        g_in_tem=0; g_in_usados=0;
    } else {
        uint32_t spf=g_fx.samples_por_frame;
        if(spf==0 || g_mp3idx.n==0) return;
        uint32_t f=alvo/spf;
        if(f>=g_mp3idx.n) f=g_mp3idx.n-1;

        /* recua ate cobrir o reservoir + 2 frames de overlap */
        uint32_t ini=f;
        uint32_t bytes=0;
        while(ini>0 && bytes<511u){
            ini--;
            bytes+=g_mp3idx.frame[ini].size;
        }
        if(ini>2) ini-=2; else ini=0;

        uint32_t off=g_mp3idx.frame[ini].off;
        if(off>=g_mp3ram_bytes) return;
        mp3_motor_posicionar(&g_mot,off);

        g_mp3pcm_n=0; g_mp3pcm_pos=0;
        /* descarta os frames de pre-aquecimento */
        for(uint32_t k=ini;k<f;k++){
            uint32_t n=AP_MP3_Garantir();
            if(n==0) break;
            g_mp3pcm_n=0; g_mp3pcm_pos=0;
        }
        g_frame_pos=f*spf;
    }
    g_rs_frac=0;
    wp_aud_ini=0;
}

static void AP_Saltar(int segundos){
    if(!g_fx.valido) return;
    int64_t delta=(int64_t)segundos*(int64_t)g_fx.sample_rate;
    int64_t nova=(int64_t)g_frame_pos+delta;
    if(nova<0)nova=0;
    if(nova>=(int64_t)g_fx.total_frames) nova=g_fx.total_frames-1;
    AP_Seek_Frame((uint32_t)nova);
    char m[48]; m[0]='\0';
    if(segundos>0)s_copy(m,sizeof(m),"+");
    num_cat(m,sizeof(m),segundos);
    s_cat(m,sizeof(m)," s");
    Msg(m);
}

static void AP_Seek_Frac(float frac){
    if(!g_fx.valido) return;
    if(frac<0.0f)frac=0.0f;
    if(frac>0.999f)frac=0.999f;
    AP_Seek_Frame((uint32_t)((float)g_fx.total_frames*frac));
    Msg("Posicionada");
}

static void AP_Volume(int delta){
    Cfg.volume+=delta;
    if(Cfg.volume<0)Cfg.volume=0;
    if(Cfg.volume>100)Cfg.volume=100;
    sys_audio_set_volume((uint8_t)Cfg.volume,g_mudo?true:false);
    Atualizar_Ganho();
    char m[32]; m[0]='\0';
    s_copy(m,sizeof(m),"Volume ");
    num_cat(m,sizeof(m),Cfg.volume);
    s_cat(m,sizeof(m),"%");
    Msg(m);
}

static void AP_Velocidade(int delta){
    int nova=g_velocidade+delta;
    if(nova<VEL_MIN)nova=VEL_MIN;
    if(nova>VEL_MAX)nova=VEL_MAX;
    if(nova==g_velocidade)return;
    g_velocidade=nova;
    wp_aud_ini=0;
    char m[48]; m[0]='\0';
    s_copy(m,sizeof(m),"Velocidade ");
    num_cat(m,sizeof(m),g_velocidade);
    s_cat(m,sizeof(m),"%");
    Msg(m);
}

static void AP_Velocidade_Reset(void){
    if(g_velocidade==VEL_NORMAL)return;
    g_velocidade=VEL_NORMAL;
    wp_aud_ini=0;
    Msg("Velocidade 100%");
}

static void AP_Balanco(int delta){
    int novo=g_balanco+delta;
    if(novo<-100)novo=-100;
    if(novo>100)novo=100;
    g_balanco=novo;
    Atualizar_Ganho();
    char m[48]; m[0]='\0';
    s_copy(m,sizeof(m),"Balanco ");
    if(g_balanco==0)s_cat(m,sizeof(m),"centro");
    else if(g_balanco<0){ s_cat(m,sizeof(m),"E "); num_cat(m,sizeof(m),-g_balanco); }
    else { s_cat(m,sizeof(m),"D "); num_cat(m,sizeof(m),g_balanco); }
    Msg(m);
}

static void AP_Stop_Completo(void){
    AP_Parar();
    AP_Libertar();
    memset(&g_fx,0,sizeof(g_fx));
    Msg("Parado");
}

static void AP_Fechar(void){
    AP_Parar();
    AP_Libertar();
    ap_fs_close();          /* liberta a unidade para outros processos */
    Cfg_Salvar();
    if(my_app_slot<0)return;
    if(MyApp.MainWindow)gui_set_prop(MyApp.MainWindow,PROP_VISIBLE,0);
    uint32_t* b0=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1=(uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0)memset(b0,0,WIN_W*WIN_H*4);
    if(b1)memset(b1,0,WIN_W*WIN_H*4);
    IPC_WINDOW_LIST[my_app_slot].is_active=0;
    sys_sleep(50);
}

/* ============================================================================
   [20] UPDATE — orcamento temporal em FRAMES
   
   audio_a_produzir = tempo_real * velocidade / 100, em frames de saida.
   
   Contamos frames REALMENTE produzidos, nao blocos assumidos. Um bloco
   MP3 pode ter 1254 frames em vez de 1920 (fronteira de frame), e contar
   40 ms fixos fazia o relogio correr adiante do audio.
   
   A analise da forma de onda corre aqui tambem, um passo por iteracao,
   em paralelo com a reproducao.
============================================================================ */

static void AP_Update(void){
    g_tick++;
    if(g_msg_timer>0)g_msg_timer--;
    if(g_btn_flash_frames>0){
        g_btn_flash_frames--;
        if(g_btn_flash_frames==0)g_btn_flash=-1;
    }

    if(g_carga_ativa){ AP_Carga_Passo(); return; }

    /* analise da onda: sem pressa, mesmo durante a reproducao */
    if(g_wave_estado==1) AP_Wave_Passo();

    if(wp_no_menu) return;
    if(g_estado!=EST_TOCANDO) return;

    uint64_t agora=get_system_ticks();

    /* arranque: enche o ring com folga antes de seguir o relogio */
    if(!wp_aud_ini){
        wp_aud_t0=agora;
        wp_frames_feitos=0;
        wp_aud_ini=1;
        for(int b=0;b<AP_ARRANQUE_BLOCOS;b++){
            uint32_t n=AP_Passo();
            if(n==0) break;
            wp_frames_feitos+=n;
        }
        return;
    }

    uint64_t passou_ms=ticks_ms(agora-wp_aud_t0);
    uint64_t alvo_frames=(passou_ms*(uint64_t)AP_SAIDA_HZ/1000ULL)
                         *(uint64_t)g_velocidade/100ULL;
    alvo_frames += AP_ARRANQUE_BLOCOS*AP_BLOCO_FRAMES;

    if(alvo_frames<=wp_frames_feitos) return;

    uint64_t falta=alvo_frames-wp_frames_feitos;

    /* soluco grande: reinicia o relogio em vez de tentar recuperar tudo */
    if(falta > (uint64_t)AP_SOLUCO_MAX_MS*AP_SAIDA_HZ/1000ULL){
        wp_aud_t0=agora;
        wp_frames_feitos=0;
        for(int b=0;b<AP_ARRANQUE_BLOCOS;b++){
            uint32_t n=AP_Passo();
            if(n==0) break;
            wp_frames_feitos+=n;
        }
        return;
    }

    int acabou=0;
    for(int b=0;b<AP_MAX_BLOCOS;b++){
        if(wp_frames_feitos>=alvo_frames) break;
        uint32_t n=AP_Passo();
        if(n==0){ acabou=1; break; }
        wp_frames_feitos+=n;
    }

    if(acabou){
        if(Cfg.repeat==1) AP_Seek_Frame(0);
        else if(Cfg.repeat==2) AP_Proxima(1);
        else {
            g_estado=EST_PARADO;
            Msg("Fim da faixa");
            if(g_sid>=0){sys_audio_close(g_sid);g_sid=-1;}
        }
        wp_aud_ini=0;
    }
}

/* ============================================================================
   [21] RENDER
============================================================================ */

#define VELBX   (TRANS_X+250)
#define VELBY   (TRANS_Y+8)
#define VELBW   26
#define VELBH   16

static void Render_Cenario(void){
    for(int i=0;i<10;i++){
        int fh=GH/10, fy=GY+i*fh;
        if(i==9)fh=GH-9*(GH/10);
        graphics_fill_rect(GX,fy,GW,fh,Mistura(0x081018,0x101C2C,i*100/9));
    }

    /* ---- LISTA: titulo, caminho, botoes de unidade ---- */
    sys_draw_string(LIST_X,GY+14,"AUDIO",Cfg_Acento(),1);

    /* botoes C D E, alinhados a direita do cabecalho */
    {
        int total_w = AP_UNID_N*AP_UNID_W + (AP_UNID_N-1)*AP_UNID_GAP;
        int bx0 = LIST_X + LIST_W - total_w - 4;
        g_unid_y = GY + 10;

        for(int u=0;u<AP_UNID_N;u++){
            int bx = bx0 + u*(AP_UNID_W+AP_UNID_GAP);
            g_unid_x[u] = bx;

            bool act = (g_drive == g_unid_letra[u]);
            uint32_t fundo = act ? Shade(Cfg_Acento(),-30) : 0x182430;
            graphics_fill_rect(bx,g_unid_y,AP_UNID_W,AP_UNID_H,fundo);
            Borda(bx,g_unid_y,AP_UNID_W,AP_UNID_H,
                  act ? Cfg_Onda() : 0x384858);

            char s[2]; s[0]=g_unid_letra[u]; s[1]='\0';
            sys_draw_string(bx+9,g_unid_y+4,s,
                            act ? 0xFFFFFF : 0x8090A0,1);
        }

        /* caminho actual, truncado para nao bater nos botoes */
        int disp_w = bx0 - (LIST_X+56) - 8;
        int maxch = disp_w/8;
        if(maxch<8) maxch=8;
        if(maxch>60) maxch=60;

        char cp[64];
        s_copy(cp,sizeof(cp),g_path);
        if((int)strlen(g_path)>maxch){
            cp[0]='.';cp[1]='.';cp[2]='.';
            s_copy(cp+3,sizeof(cp)-3,
                   g_path+strlen(g_path)-(maxch-3));
        }
        sys_draw_string(LIST_X+56,GY+14,cp,0x80A0C0,1);
    }

    Borda(LIST_X-2,LIST_Y-4,LIST_W+4,LIST_LINHAS*LIST_LH+8,0x304050);

    if(g_n_fich==0){
        sys_draw_string(LIST_X+16,LIST_Y+30,"Nenhum .wav ou .mp3 aqui.",0x708090,1);
        sys_draw_string(LIST_X+16,LIST_Y+50,"Usa R para recarregar",0x506070,1);
    } else {
        for(int i=0;i<LIST_LINHAS;i++){
            int idx=g_topo+i;
            if(idx>=g_n_fich)break;
            int y=LIST_Y+i*LIST_LH;
            bool sel=(idx==g_sel);
            bool toc=(sel&&g_estado!=EST_PARADO&&g_fx.valido&&
                      str_igual(g_fx.nome,g_lista[idx].nome));

            if(sel){
                graphics_fill_rect(LIST_X,y-2,LIST_W,LIST_LH-2,0x182838);
                Borda(LIST_X,y-2,LIST_W,LIST_LH-2,Cfg_Acento());
            }

            const char* tag = (g_lista[idx].tipo==FONTE_MP3)?"MP3":"WAV";
            uint32_t tc = (g_lista[idx].tipo==FONTE_MP3)?0xC08040:0x4080C0;
            graphics_fill_rect(LIST_X+6,y+2,26,12,Shade(tc,-60));
            sys_draw_string(LIST_X+8,y+3,(char*)tag,tc,1);

            uint32_t ic=toc?Cfg_Onda():0x506878;
            graphics_fill_rect(LIST_X+38,y+4,3,8,ic);
            graphics_fill_rect(LIST_X+42,y+2,3,12,ic);
            graphics_fill_rect(LIST_X+46,y+5,3,6,ic);
            if(toc&&g_estado==EST_TOCANDO){
                int alt=4+((g_tick/6)%3)*3;
                graphics_fill_rect(LIST_X+50,y+10-alt/2,3,alt,Cfg_Onda());
            }

            char nm[AP_NOME_MAX+8];
            s_copy(nm,sizeof(nm),g_lista[idx].nome);
            sys_draw_string(LIST_X+58,y+2,nm,sel?0xFFFFFF:0x90A0B0,1);

            char kb[24];
            tam_curto(g_lista[idx].tamanho,kb,sizeof(kb));
            int tw=(int)strlen(kb)*8;
            sys_draw_string(LIST_X+LIST_W-tw-10,y+2,kb,0x607080,1);
        }

        if(g_n_fich>LIST_LINHAS){
            int alt=(LIST_LINHAS*LIST_LH)*LIST_LINHAS/g_n_fich;
            if(alt<8)alt=8;
            int pos=(LIST_LINHAS*LIST_LH-alt)*g_topo/(g_n_fich-LIST_LINHAS);
            graphics_fill_rect(LIST_X+LIST_W-3,LIST_Y,2,LIST_LINHAS*LIST_LH,0x203040);
            graphics_fill_rect(LIST_X+LIST_W-3,LIST_Y+pos,2,alt,Cfg_Acento());
        }
    }

    /* ---- FORMA DE ONDA ---- */
    if(Cfg.waveform){
        const char* wt;
        if(g_fx.tipo==FONTE_MP3)
            wt = (g_wave_estado==2) ? "FORMA DE ONDA" :
                 (g_wave_estado==1) ? "A ANALISAR..." : "PERFIL DE FRAMES";
        else wt = "FORMA DE ONDA";
        sys_draw_string(WAVE_X,WAVE_Y-16,(char*)wt,0x8090A0,1);

        if(g_res_valido){
            char tc[48]; tc[0]='\0';
            s_copy(tc,sizeof(tc),"carga ");
            { char t[16]; tempo_curto(g_res_ms,t,sizeof(t)); s_cat(tc,sizeof(tc),t); }
            s_cat(tc,sizeof(tc),"  ");
            num_cat(tc,sizeof(tc),(int)g_res_kbps);
            s_cat(tc,sizeof(tc)," KB/s");
            sys_draw_string(WAVE_X+220,WAVE_Y-16,tc,0x508070,1);
        }

        graphics_fill_rect(WAVE_X,WAVE_Y,WAVE_W,WAVE_H,0x080E16);
        Borda(WAVE_X,WAVE_Y,WAVE_W,WAVE_H,0x304050);

        int meio=WAVE_Y+WAVE_H/2;
        graphics_fill_rect(WAVE_X+1,meio,WAVE_W-2,1,0x1C2838);

        if(g_wave_n>0){
            int passo_x=WAVE_W/AP_WAVE_REAL;
            if(passo_x<1)passo_x=1;
            uint32_t played=0;
            if(g_fx.total_frames>0)
                played=(uint32_t)(((uint64_t)g_frame_pos*AP_WAVE_REAL)/g_fx.total_frames);

            for(int k=0;k<g_wave_n;k++){
                int x=WAVE_X+k*passo_x;
                if(x>=WAVE_X+WAVE_W-1)break;
                int amp=(g_wave[k]*(WAVE_H/2-4))/32767;
                if(amp<1)amp=1;
                uint32_t cor=(k<(int)played)?Cfg_Onda():Shade(Cfg_Acento(),-60);
                graphics_fill_rect(x,meio-amp,passo_x>1?passo_x-1:1,amp*2,cor);
            }
            if(g_fx.total_frames>0){
                int cx=WAVE_X+(int)(((uint64_t)g_frame_pos*WAVE_W)/g_fx.total_frames);
                if(cx<WAVE_X+WAVE_W)
                    graphics_fill_rect(cx,WAVE_Y+1,1,WAVE_H-2,0xFFFFFF);
            }
        } else {
            const char* t=g_carga_ativa?"A carregar...":"Sem faixa carregada";
            sys_draw_string(WAVE_X+16,meio-4,(char*)t,0x405060,1);
        }
    }

    /* ---- CAIXA DE CARGA ---- */
    if(g_carga_ativa){
        uint32_t total = (g_fx.tipo==FONTE_WAV)?g_ram_total:g_mp3ram_total;
        uint32_t feito = (g_fx.tipo==FONTE_WAV)?g_ram_bytes:g_mp3ram_bytes;
        if(total>0){
            int cx=GX+GW/2, cy=GY+GH/2-20;
            int bw=400,bh=120;
            int bx=cx-bw/2,by=cy-bh/2;

            graphics_fill_rect(bx,by,bw,bh,0x102040);
            Borda(bx,by,bw,bh,Cfg_Acento());
            Borda(bx+2,by+2,bw-4,bh-4,Shade(Cfg_Acento(),-60));

            const char* tit=g_carga_so_bench?"BENCHMARK DE LEITURA"
                                            :"A CARREGAR PARA MEMORIA";
            int tw=(int)strlen(tit)*8;
            sys_draw_string(cx-tw/2,by+12,(char*)tit,0xFFFFFF,1);

            int px=bx+20,pw=bw-40;
            graphics_fill_rect(px,by+32,pw,12,0x203040);
            int w=(int)(((uint64_t)feito*pw)/total);
            graphics_fill_rect(px,by+32,w,12,Cfg_Acento());
            Borda(px,by+32,pw,12,0x384858);

            char l[80]; l[0]='\0';
            num_cat(l,sizeof(l),(int)(feito*100ULL/total));
            s_cat(l,sizeof(l),"%   ");
            { char t[16]; tam_curto(feito,t,sizeof(t)); s_cat(l,sizeof(l),t); }
            s_cat(l,sizeof(l)," / ");
            { char t[16]; tam_curto(total,t,sizeof(t)); s_cat(l,sizeof(l),t); }
            tw=(int)strlen(l)*8;
            sys_draw_string(cx-tw/2,by+50,l,0x8FA8C0,1);

            uint32_t dec=ticks_ms(get_system_ticks()-g_carga_t0);
            uint32_t kbps=dec>0?(uint32_t)(((uint64_t)feito*1000ULL)/dec/1024ULL):0;
            l[0]='\0';
            s_copy(l,sizeof(l),"tempo ");
            { char t[16]; tempo_curto(dec,t,sizeof(t)); s_cat(l,sizeof(l),t); }
            s_cat(l,sizeof(l),"   ");
            num_cat(l,sizeof(l),(int)kbps);
            s_cat(l,sizeof(l)," KB/s");
            tw=(int)strlen(l)*8;
            sys_draw_string(cx-tw/2,by+68,l,0x60C0E0,1);

            l[0]='\0';
            s_copy(l,sizeof(l),"leituras ");
            num_cat(l,sizeof(l),(int)g_syscalls_carga);
            s_cat(l,sizeof(l),"  max ");
            num_cat(l,sizeof(l),(int)g_bloco_max_ms);
            s_cat(l,sizeof(l)," ms");
            tw=(int)strlen(l)*8;
            sys_draw_string(cx-tw/2,by+86,l,0xC0A060,1);
        }
    }

    /* ---- RESULTADO ---- */
    if(!g_carga_ativa && g_res_valido && g_estado==EST_PARADO){
        int cx=GX+GW/2, cy=GY+GH/2-20;
        int bw=380,bh=90;
        int bx=cx-bw/2,by=cy-bh/2;

        graphics_fill_rect(bx,by,bw,bh,0x103020);
        Borda(bx,by,bw,bh,0x40E080);

        sys_draw_string(cx-72,by+12,"CARGA CONCLUIDA",0xFFFFFF,1);

        char l[80]; l[0]='\0';
        s_copy(l,sizeof(l),"tempo ");
        { char t[16]; tempo_curto(g_res_ms,t,sizeof(t)); s_cat(l,sizeof(l),t); }
        s_cat(l,sizeof(l),"   ");
        num_cat(l,sizeof(l),(int)g_res_kbps);
        s_cat(l,sizeof(l)," KB/s");
        int tw=(int)strlen(l)*8;
        sys_draw_string(cx-tw/2,by+36,l,0x80E0A0,1);

        l[0]='\0';
        num_cat(l,sizeof(l),(int)g_syscalls_carga);
        s_cat(l,sizeof(l)," leituras  max ");
        num_cat(l,sizeof(l),(int)g_bloco_max_ms);
        s_cat(l,sizeof(l)," ms");
        tw=(int)strlen(l)*8;
        sys_draw_string(cx-tw/2,by+58,l,0x708090,1);
    }

    /* ---- TRANSPORTE ---- */
    {
        graphics_fill_rect(TRANS_X,TRANS_Y,TRANS_W,TRANS_H,0x0A1220);
        Borda(TRANS_X,TRANS_Y,TRANS_W,TRANS_H,0x304050);

        int bx=TRANS_X+10,by=TRANS_Y+12;
        const char* lbl[]={"|<","<<",">","||",">>","[]"};
        for(int i=0;i<6;i++){
            int x=bx+i*38;
            bool act=(i==2&&g_estado==EST_TOCANDO)||(i==3&&g_estado==EST_PAUSA);
            bool fl=(g_btn_flash==i);
            uint32_t fundo=fl?Shade(Cfg_Acento(),20):act?Shade(Cfg_Acento(),-40):0x182430;
            graphics_fill_rect(x,by,32,20,fundo);
            Borda(x,by,32,20,(act||fl)?Cfg_Onda():0x384858);
            sys_draw_string(x+8,by+6,(char*)lbl[i],(act||fl)?0xFFFFFF:0x8090A0,1);
        }

        {
            int vx=VELBX,vy=VELBY;
            bool fm=(g_btn_flash==100),fp=(g_btn_flash==101);
            graphics_fill_rect(vx,vy,VELBW,VELBH,fm?Shade(Cfg_Acento(),20):0x182430);
            Borda(vx,vy,VELBW,VELBH,fm?Cfg_Onda():0x384858);
            sys_draw_string(vx+9,vy+4,"-",fm?0xFFFFFF:0x90A0B0,1);

            char vt[24]; vt[0]='\0';
            num_cat(vt,sizeof(vt),g_velocidade);
            s_cat(vt,sizeof(vt),"%");
            uint32_t vc=(g_velocidade==VEL_NORMAL)?0x80E0A0:0xFFC040;
            int tw=(int)strlen(vt)*8;
            sys_draw_string(vx+VELBW+22-tw/2,vy+4,vt,vc,1);

            int p2=vx+VELBW+44;
            graphics_fill_rect(p2,vy,VELBW,VELBH,fp?Shade(Cfg_Acento(),20):0x182430);
            Borda(p2,vy,VELBW,VELBH,fp?Cfg_Onda():0x384858);
            sys_draw_string(p2+9,vy+4,"+",fp?0xFFFFFF:0x90A0B0,1);
        }

        char t1[16],t2[16],tt[48];
        uint32_t ms_pos=0;
        if(g_fx.valido&&g_fx.sample_rate>0)
            ms_pos=(uint32_t)(((uint64_t)g_frame_pos*1000ULL)/g_fx.sample_rate);
        tempo_txt(ms_pos,t1,sizeof(t1));
        tempo_txt(g_fx.duracao_ms,t2,sizeof(t2));
        tt[0]='\0';
        s_copy(tt,sizeof(tt),t1);
        s_cat(tt,sizeof(tt)," / ");
        s_cat(tt,sizeof(tt),t2);
        sys_draw_string(TRANS_X+380,TRANS_Y+12,tt,0xC0D0E0,1);

        int px=TRANS_X+380,pw=TRANS_W-392;
        if(pw>40){
            graphics_fill_rect(px,TRANS_Y+28,pw,7,0x203040);
            if(g_fx.total_frames>0){
                int w=(int)(((uint64_t)g_frame_pos*pw)/g_fx.total_frames);
                graphics_fill_rect(px,TRANS_Y+28,w,7,Cfg_Acento());
            }
            Borda(px,TRANS_Y+28,pw,7,0x384858);
        }
    }

    if(g_msg_timer>0){
        int tw=(int)strlen(g_msg)*8;
        int mx=GX+(GW-tw)/2;
        graphics_fill_rect(mx-8,GY+GH-22,tw+16,16,0x000000);
        sys_draw_string(mx,GY+GH-18,g_msg,0xFFD700,1);
    }

    Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
    Borda(GX-1,GY-1,GW+2,GH+2,0x283848);
}

static void Render_Painel(void){
    graphics_fill_rect(PX,PY,PW,GH,0x101828);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[96];

    sys_draw_string(PX+12,y,"AUDIO PLAYER",Cfg_Acento(),1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,0x607090,1);
    graphics_fill_rect(PX+PW-30,y-1,18,10,Cfg_Acento());
    Borda(PX+PW-31,y-2,20,12,0x506878);
    y+=20;

    const char* en=g_carga_ativa?"CARREGANDO":
                   g_estado==EST_TOCANDO?"A TOCAR":
                   g_estado==EST_PAUSA?"PAUSA":"PARADO";
    uint32_t ec=g_carga_ativa?0xFFC040:
                g_estado==EST_TOCANDO?Cfg_Onda():
                g_estado==EST_PAUSA?0xFFC040:0x708090;
    sys_draw_string(PX+12,y,"ESTADO",0x8090A0,1);
    sys_draw_string(PX+80,y,(char*)en,ec,1);
    y+=16;

    if(g_fx.valido){
        char nm[32];
        s_copy(nm,sizeof(nm),g_fx.nome_curto);
        if(strlen(g_fx.nome_curto)>20){nm[17]='.';nm[18]='.';nm[19]='.';nm[20]='\0';}
        sys_draw_string(PX+12,y,nm,0xFFFFFF,1); y+=12;

        if(g_fx.tipo==FONTE_MP3){
            char vs[40];
            mp3_versao_str(&g_mp3,vs,sizeof(vs));
            sys_draw_string(PX+12,y,vs,0xC08040,1); y+=11;

            b[0]='\0';
            num_cat(b,sizeof(b),(int)g_fx.sample_rate);
            s_cat(b,sizeof(b),"Hz ");
            s_cat(b,sizeof(b),mp3_canais_str(g_mp3.modo_canais));
            sys_draw_string(PX+12,y,b,0x60C0E0,1); y+=11;

            b[0]='\0';
            num_cat(b,sizeof(b),(int)g_fx.bitrate_kbps);
            s_cat(b,sizeof(b)," kbps ");
            s_cat(b,sizeof(b),g_fx.vbr?"VBR":"CBR");
            sys_draw_string(PX+12,y,b,g_fx.vbr?0xFFC040:0x80E0A0,1); y+=11;

            b[0]='\0';
            num_cat(b,sizeof(b),(int)g_mp3idx.n);
            s_cat(b,sizeof(b)," frames");
            sys_draw_string(PX+12,y,b,0x708090,1); y+=11;
        } else {
            b[0]='\0';
            num_cat(b,sizeof(b),(int)g_fx.sample_rate);
            s_cat(b,sizeof(b),"Hz ");
            num_cat(b,sizeof(b),g_fx.bits);
            s_cat(b,sizeof(b),"b ");
            s_cat(b,sizeof(b),g_fx.canais==1?"mono":
                              g_fx.canais==2?"stereo":"multi");
            sys_draw_string(PX+12,y,b,0x60C0E0,1); y+=11;

            sys_draw_string(PX+12,y,g_fx.formato==3?"IEEE float":"PCM",
                            0x4080C0,1); y+=11;
        }

        b[0]='\0';
        tam_curto(g_fx.data_bytes,b,sizeof(b));
        sys_draw_string(PX+12,y,b,0x708090,1); y+=13;
    } else {
        sys_draw_string(PX+12,y,"(sem faixa)",0x506070,1); y+=14;
    }

    /* velocidade */
    sys_draw_string(PX+12,y,"VELOCIDADE",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),g_velocidade); s_cat(b,sizeof(b),"%");
    sys_draw_string(PX+100,y,b,g_velocidade==VEL_NORMAL?0x80E0A0:0xFFC040,1);
    y+=11;
    {
        int pw=PW-24;
        graphics_fill_rect(PX+12,y,pw,4,0x203040);
        int pos=(g_velocidade-VEL_MIN)*pw/(VEL_MAX-VEL_MIN);
        graphics_fill_rect(PX+12,y,pos,4,g_velocidade==VEL_NORMAL?0x40E0A0:0xFFC040);
        int m100=(VEL_NORMAL-VEL_MIN)*pw/(VEL_MAX-VEL_MIN);
        graphics_fill_rect(PX+12+m100,y-1,1,6,0x607080);
    }
    y+=11;

    /* balanco */
    sys_draw_string(PX+12,y,"BALANCO",0x8090A0,1);
    b[0]='\0';
    if(g_balanco==0)s_copy(b,sizeof(b),"centro");
    else if(g_balanco<0){s_copy(b,sizeof(b),"E");num_cat(b,sizeof(b),-g_balanco);}
    else {s_copy(b,sizeof(b),"D");num_cat(b,sizeof(b),g_balanco);}
    sys_draw_string(PX+100,y,b,g_balanco==0?0x90A0B0:0xFFC040,1);
    y+=11;
    {
        int pw=PW-24,meio=PX+12+pw/2;
        graphics_fill_rect(PX+12,y,pw,4,0x203040);
        graphics_fill_rect(meio,y-1,1,6,0x607080);
        int off=g_balanco*(pw/2)/100;
        if(off<0)graphics_fill_rect(meio+off,y,-off,4,Cfg_Acento());
        else if(off>0)graphics_fill_rect(meio,y,off,4,Cfg_Acento());
    }
    y+=12;

    /* carga — tamanhos compactos para nunca sair do painel */
    sys_draw_string(PX+12,y,"CARGA",0x8090A0,1); y+=11;
    {
        uint32_t total=(g_fx.tipo==FONTE_WAV)?g_ram_total:g_mp3ram_total;
        uint32_t feito=(g_fx.tipo==FONTE_WAV)?g_ram_bytes:g_mp3ram_bytes;
        if(total>0){
            char t1[16],t2[16];
            tam_curto(feito,t1,sizeof(t1));
            tam_curto(total,t2,sizeof(t2));
            b[0]='\0';
            s_copy(b,sizeof(b),t1); s_cat(b,sizeof(b),"/"); s_cat(b,sizeof(b),t2);
            sys_draw_string(PX+12,y,b,g_carga_ativa?0xFFC040:0x40E0A0,1); y+=10;

            graphics_fill_rect(PX+12,y,PW-24,4,0x203040);
            int w=(int)(((uint64_t)feito*(PW-24))/total);
            if(w>PW-24)w=PW-24;
            graphics_fill_rect(PX+12,y,w,4,g_carga_ativa?0xFFC040:0x40E0A0);
            y+=9;

            if(g_res_valido){
                b[0]='\0';
                { char t[16]; tempo_curto(g_res_ms,t,sizeof(t)); s_copy(b,sizeof(b),t); }
                s_cat(b,sizeof(b)," ");
                num_cat(b,sizeof(b),(int)g_res_kbps);
                s_cat(b,sizeof(b),"KB/s");
                sys_draw_string(PX+12,y,b,0x80E0A0,1); y+=10;
            }
        } else {
            sys_draw_string(PX+12,y,"(sem carga)",0x506070,1); y+=10;
        }
    }
    y+=3;

    /* volume */
    sys_draw_string(PX+12,y,"VOLUME",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),Cfg.volume); s_cat(b,sizeof(b),"%");
    sys_draw_string(PX+100,y,g_mudo?"MUDO":b,g_mudo?0xE04040:0xFFFFFF,1);
    y+=11;
    graphics_fill_rect(PX+12,y,PW-24,4,0x203040);
    graphics_fill_rect(PX+12,y,(PW-24)*Cfg.volume/100,4,g_mudo?0x604040:Cfg_Acento());
    y+=12;

    /* nivel + clip */
    if(Cfg.vu){
        sys_draw_string(PX+12,y,"NIVEL",0x8090A0,1);
        if(g_clip_total>0){
            b[0]='\0'; s_copy(b,sizeof(b),"clip ");
            num_cat(b,sizeof(b),(int)g_clip_total);
            sys_draw_string(PX+80,y,b,0xFF6040,1);
        }
        y+=11;
        int wl=(PW-40)*g_vu_l/32767, wr=(PW-40)*g_vu_r/32767;
        if(wl>PW-40)wl=PW-40;
        if(wr>PW-40)wr=PW-40;
        sys_draw_string(PX+12,y,"L",0x607080,1);
        graphics_fill_rect(PX+24,y+1,PW-40,4,0x203040);
        graphics_fill_rect(PX+24,y+1,wl,4,
            g_clip_l>0?0xFF4040:(wl>(PW-40)*85/100?0xFF6040:Cfg_Onda()));
        y+=8;
        sys_draw_string(PX+12,y,"R",0x607080,1);
        graphics_fill_rect(PX+24,y+1,PW-40,4,0x203040);
        graphics_fill_rect(PX+24,y+1,wr,4,
            g_clip_r>0?0xFF4040:(wr>(PW-40)*85/100?0xFF6040:Cfg_Onda()));
        y+=12;
    }

    /* espectro */
    if(Cfg.spectro){
        sys_draw_string(PX+12,y,"ESPECTRO",0x8090A0,1); y+=11;
        int bw=(PW-28)/16;
        for(int i=0;i<16;i++){
            int h=g_bands[i]*30/32767;
            if(h>30)h=30;
            if(h<1)h=1;
            graphics_fill_rect(PX+12+i*bw,y+30-h,bw-1,h,
                               Mistura(Cfg_Acento(),0xFF4040,i*100/16));
        }
        graphics_fill_rect(PX+12,y+31,PW-24,1,0x304050);
        y+=40;
    }

        /* diagnostico */
    sys_draw_string(PX+12,y,"DIAGNOSTICO",0x8090A0,1); y+=10;

    b[0]='\0'; s_copy(b,sizeof(b),"unid ");
    { char s[2]; s[0]=g_drive; s[1]='\0'; s_cat(b,sizeof(b),s); }
    s_cat(b,sizeof(b),": ");
    num_cat(b,sizeof(b),g_n_fich);
    s_cat(b,sizeof(b)," faixas");
    sys_draw_string(PX+12,y,b,0x80A0C0,1); y+=10;

    b[0]='\0'; s_copy(b,sizeof(b),"PIT ");
    num_cat(b,sizeof(b),(int)g_aud_blocos);
    sys_draw_string(PX+12,y,b,0x607080,1); y+=10;

    if(g_fx.tipo==FONTE_MP3){
        b[0]='\0'; s_copy(b,sizeof(b),"dec ");
        num_cat(b,sizeof(b),(int)g_mp3d_us);
        s_cat(b,sizeof(b),"/");
        num_cat(b,sizeof(b),(int)g_mp3d_max_us);
        s_cat(b,sizeof(b),"us");
        sys_draw_string(PX+12,y,b,g_mp3d_max_us>26000?0xFFC040:0x607080,1); y+=10;

        b[0]='\0'; s_copy(b,sizeof(b),"frames ");
        num_cat(b,sizeof(b),(int)g_mp3d_ok);
        s_cat(b,sizeof(b)," salt ");
        num_cat(b,sizeof(b),(int)g_mp3d_saltados);
        sys_draw_string(PX+12,y,b,0x607080,1); y+=10;

        if(g_wave_estado==1){
            b[0]='\0'; s_copy(b,sizeof(b),"onda ");
            num_cat(b,sizeof(b),(int)(g_wave_frame*100ULL/
                                      (g_mp3idx.n?g_mp3idx.n:1)));
            s_cat(b,sizeof(b),"%");
            sys_draw_string(PX+12,y,b,0x60C0E0,1); y+=10;
        }
        if(g_mp3d_erro!=0){
            sys_draw_string(PX+12,y,(char*)mp3_motor_erro_str(g_mp3d_erro),
                            0xFF6040,1); y+=10;
        }
    }

    if(g_aud_bytes_pedidos>0){
        uint32_t taxa=(uint32_t)((g_aud_bytes_aceites*100ULL)/g_aud_bytes_pedidos);
        b[0]='\0'; s_copy(b,sizeof(b),"ring ");
        num_cat(b,sizeof(b),(int)taxa); s_cat(b,sizeof(b),"%");
        sys_draw_string(PX+12,y,b,taxa<90?0xFFC040:0x607080,1); y+=10;
    }

    if(g_sid>=0)sys_draw_string(PX+12,y,"HDA activo",0x40E0A0,1);
    else sys_draw_string(PX+12,y,"stream fechado",0x706060,1);
    y+=13;

    sys_draw_string(PX+12,y,"CONTROLOS",0x8090A0,1); y+=10;
    sys_draw_string(PX+12,y,"ESP   tocar/pausa",0x607080,1); y+=9;
    sys_draw_string(PX+12,y,"C D E unidade",0xE0C060,1); y+=9;
    sys_draw_string(PX+12,y,"BS    subir pasta",0xE0C060,1); y+=9;
    sys_draw_string(PX+12,y,"[ ]   velocidade",0x607080,1); y+=9;
    sys_draw_string(PX+12,y,", .   balanco",0x607080,1); y+=9;
    sys_draw_string(PX+12,y,"kp+/- vol  M mute",0x607080,1); y+=9;
    sys_draw_string(PX+12,y,"B bench  S parar",0x607080,1); y+=9;
    sys_draw_string(PX+12,y,"setas nav/+-10s",0x607080,1); y+=9;
    sys_draw_string(PX+12,y,"ESC   menu",0x607080,1);
}

static void Render_Tudo(void){
    Render_Cenario();
    Render_Painel();
}

static void Flush(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    Render_Tudo();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

/* ============================================================================
   [22] MENUS
   
   O WP_MENU.H e um fragmento incluido, nao um modulo independente.
   Usa helpers, estado e funcoes definidos acima. Por isso o include
   vem AQUI e nao no topo: la atras o compilador geraria declaracoes
   implicitas com tipos errados e depois recusaria as definicoes static.
   
   Wrappers: o menu foi escrito para o wavplayer e chama WP_*.
============================================================================ */

static void WP_Recarregar_Lista(void){ AP_Recarregar_Lista(); }
static void WP_Fechar(void){ AP_Fechar(); }

#include "WP_MENU.H"

/* ============================================================================
   [23] MAIN
============================================================================ */

int main(int argc,char** argv){
    (void)argc;(void)argv;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();

    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1)return -1;

    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    if(MyApp.MainWindow)gui_set_prop(MyApp.MainWindow,PROP_COLOR,0x0A0E18);

    Detectar_Hz();
    for(int i=0;i<AC_TOTAL;i++)g_acao_t[i]=0;
    g_clique_t=0;

    Cfg_Carregar();
    s_copy(g_path,sizeof(g_path),"C:/");
    g_drive='C';
    memset(&g_fx,0,sizeof(g_fx));
    AP_Reset_Stream();
    Atualizar_Ganho();
    g_ganho_l_q8=g_alvo_l_q8;
    g_ganho_r_q8=g_alvo_r_q8;
    AP_Recarregar_Lista();

    tela_actual=TELA_MENU;
    menu_sel=0;
    wp_no_menu=1;

    Flush();

    bool ultimo_foco=false;
    uint64_t kb_ant=0;
    static int mouse_down=0,click_quiet=3;
    static int ultimo_x=0,ultimo_y=0;

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){ AP_Fechar(); break; }

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow)((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            if(!focado){
                kb_ant=0;
                g_press_ativa=false;
                g_clique_nosso=false;
            }
        }

        uint64_t kb=0;
        if(focado)kb=sys_key_state();

        /* ---------------- MENUS ---------------- */
        if(tela_actual!=TELA_PLAYER){
            wp_no_menu=1;
            if(focado){ Menu_Input(kb,kb_ant); kb_ant=kb; }
            if(IPC_WINDOW_LIST[my_app_slot].is_active==0){AP_Fechar();break;}
            wp_no_menu=(tela_actual!=TELA_PLAYER)?1:0;

            g_tick++;
            if(g_msg_timer>0)g_msg_timer--;
            if(g_wave_estado==1) AP_Wave_Passo();

            if(my_app_slot>=0&&MyApp.MainWindow){
                gui_draw_form((TForm*)MyApp.MainWindow);
                gui_render_form((TForm*)MyApp.MainWindow);
                if(tela_actual==TELA_MENU)        Render_Menu();
                else if(tela_actual==TELA_CONFIG) Render_Config();
                else                              Render_Tudo();
                OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
            }
            sys_sleep(16);
            continue;
        }

        wp_no_menu=0;

        /* ---------------- TECLADO ---------------- */
        if(focado){
            if(!g_carga_ativa){
                if(kb_press(kb,kb_ant,KB_UP)){
                    if(g_sel>0){g_sel--;if(g_sel<g_topo)g_topo=g_sel;}
                }
                if(kb_press(kb,kb_ant,KB_DOWN)){
                    if(g_sel<g_n_fich-1){
                        g_sel++;
                        if(g_sel>=g_topo+LIST_LINHAS)g_topo=g_sel-LIST_LINHAS+1;
                    }
                }
                if(kb_press(kb,kb_ant,KB_PGUP)){
                    g_sel-=LIST_LINHAS;if(g_sel<0)g_sel=0;g_topo=g_sel;
                }
                if(kb_press(kb,kb_ant,KB_PGDN)){
                    g_sel+=LIST_LINHAS;
                    if(g_sel>=g_n_fich)g_sel=g_n_fich-1;
                    if(g_sel>=g_topo+LIST_LINHAS)g_topo=g_sel-LIST_LINHAS+1;
                }
                if(kb_press(kb,kb_ant,KB_HOME)){g_sel=0;g_topo=0;}
                if(kb_press(kb,kb_ant,KB_END)){
                    g_sel=g_n_fich-1;if(g_sel<0)g_sel=0;
                    g_topo=g_sel-LIST_LINHAS+1;if(g_topo<0)g_topo=0;
                }
                if(kb_press(kb,kb_ant,KB_LEFT)){
                    if(acao_pronta(AC_REW))AP_Saltar(-10);
                }
                if(kb_press(kb,kb_ant,KB_RIGHT)){
                    if(acao_pronta(AC_FWD))AP_Saltar(+10);
                }
                if(kb_press(kb,kb_ant,KB_SPACE)||kb_press(kb,kb_ant,KB_ENTER)){
                    if(acao_pronta(AC_PLAY))AP_Toggle_Play();
                }
                if(kb_press(kb,kb_ant,KB_B)){
                    if(acao_pronta(AC_BENCH))AP_Iniciar_Carga(1);
                }
                if(kb_press(kb,kb_ant,KB_N)){
                    if(acao_pronta(AC_PROX))AP_Proxima(1);
                }
                if(kb_press(kb,kb_ant,KB_P)){
                    if(acao_pronta(AC_ANT))AP_Proxima(-1);
                }
                if(kb_press(kb,kb_ant,KB_R))AP_Recarregar_Lista();
                if(kb_press(kb,kb_ant,KB_KP_PLUS))AP_Volume(+5);
                if(kb_press(kb,kb_ant,KB_KP_MINUS))AP_Volume(-5);
                if(kb_press(kb,kb_ant,KB_M)){
                    g_mudo=!g_mudo;
                    sys_audio_set_volume((uint8_t)Cfg.volume,g_mudo?true:false);
                    Atualizar_Ganho();
                    Msg(g_mudo?"Silenciado":"Som ligado");
                }
#ifdef KB_LBRACKET
                if(kb_press(kb,kb_ant,KB_LBRACKET)){
                    if(acao_pronta(AC_VEL_MENOS))AP_Velocidade(-VEL_PASSO);
                }
#endif
#ifdef KB_RBRACKET
                if(kb_press(kb,kb_ant,KB_RBRACKET)){
                    if(acao_pronta(AC_VEL_MAIS))AP_Velocidade(+VEL_PASSO);
                }
#endif
#ifdef KB_BACKSLASH
                if(kb_press(kb,kb_ant,KB_BACKSLASH)){
                    if(acao_pronta(AC_VEL_RESET))AP_Velocidade_Reset();
                }
#endif
#ifdef KB_COMMA
                if(kb_press(kb,kb_ant,KB_COMMA)){
                    if(acao_pronta(AC_BAL_L))AP_Balanco(-10);
                }
#endif
#ifdef KB_PERIOD
                if(kb_press(kb,kb_ant,KB_PERIOD)){
                    if(acao_pronta(AC_BAL_R))AP_Balanco(+10);
                }
#endif

                /* ---- UNIDADES E PASTAS ----
                   C/D/E trocam de unidade. O retry do EHCI esta dentro
                   de ap_fs_open, por isso o pendrive e detectado mesmo
                   que ainda nao esteja enumerado.
                   
                   Os #ifdef protegem contra constantes que possam nao
                   existir no SDK: se faltar, a tecla fica inactiva mas
                   compila na mesma. */
#ifdef KB_C
                if(kb_press(kb,kb_ant,KB_C)) AP_Ir_Unidade('C');
#endif
#ifdef KB_D
                if(kb_press(kb,kb_ant,KB_D)) AP_Ir_Unidade('D');
#endif
#ifdef KB_E
                if(kb_press(kb,kb_ant,KB_E)) AP_Ir_Unidade('E');
#endif
#ifdef KB_BACKSPACE
                if(kb_press(kb,kb_ant,KB_BACKSPACE)) AP_Subir();
#endif
#ifdef KB_F5
                if(kb_press(kb,kb_ant,KB_F5)) AP_Recarregar_Lista();
#endif
            }

            if(kb_press(kb,kb_ant,KB_S)){
                if(acao_pronta(AC_STOP))AP_Stop_Completo();
            }
            if(kb_press(kb,kb_ant,KB_ESC)||kb_press(kb,kb_ant,KB_F1)){
                if(g_carga_ativa){ g_carga_ativa=0; Msg("Carga cancelada"); }
                else {
                    Cfg_Salvar();
                    tela_actual=TELA_MENU;
                    menu_sel=0;
                    wp_no_menu=1;
                }
            }
            kb_ant=kb;
        }

        /* ---------------- RATO ---------------- */
                /* ---------------- RATO ----------------
           Padrao do gfile: g_press_ativa detecta o reenvio do Explorer.
           So o PRIMEIRO clique de cada pressao executa accoes. */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;
            int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
            int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
            ultimo_x=rx;ultimo_y=ry;mouse_down=1;

            if(focado && !g_carga_ativa){
                /* reenvio: nao repete accoes */
                if(g_press_ativa){
                    /* nada a fazer — os nossos controlos nao tem arrasto */
                }
                else if(clique_aceite(rx,ry)){
                    g_press_ativa=true;

                    int u = Hit_Unidade(rx,ry);
                    if(u>=0){
                        /* 1. BOTOES DE UNIDADE — prioridade maxima */
                        g_clique_nosso=true;
                        AP_Ir_Unidade(g_unid_letra[u]);
                    }
                    else if(ry>=VELBY&&ry<VELBY+VELBH){
                        g_clique_nosso=true;
                        if(rx>=VELBX&&rx<VELBX+VELBW){
                            btn_flash(100);
                            if(acao_pronta(AC_VEL_MENOS))AP_Velocidade(-VEL_PASSO);
                        }
                        else if(rx>=VELBX+VELBW+44&&rx<VELBX+VELBW+44+VELBW){
                            btn_flash(101);
                            if(acao_pronta(AC_VEL_MAIS))AP_Velocidade(+VEL_PASSO);
                        }
                        else if(rx>=VELBX+VELBW&&rx<VELBX+VELBW+44){
                            if(acao_pronta(AC_VEL_RESET))AP_Velocidade_Reset();
                        }
                    }
                    else if(rx>=LIST_X&&rx<LIST_X+LIST_W&&
                            ry>=LIST_Y&&ry<LIST_Y+LIST_LINHAS*LIST_LH){
                        g_clique_nosso=true;
                        int i=(ry-LIST_Y)/LIST_LH;
                        int idx=g_topo+i;
                        if(idx>=0&&idx<g_n_fich){
                            if(idx==g_sel){
                                if(acao_pronta(AC_PLAY))AP_Toggle_Play();
                            } else {
                                g_sel=idx;
                                if(Cfg.autoplay){
                                    if(acao_pronta(AC_PLAY))AP_Iniciar_Carga(0);
                                }
                            }
                        }
                    }
                    else if(ry>=TRANS_Y+10&&ry<TRANS_Y+34&&
                            rx>=TRANS_X+10&&rx<TRANS_X+10+6*38){
                        g_clique_nosso=true;
                        int b=(rx-(TRANS_X+10))/38;
                        if(b>=0&&b<6){
                            btn_flash(b);
                            switch(b){
                                case 0:if(acao_pronta(AC_ANT))AP_Proxima(-1);break;
                                case 1:if(acao_pronta(AC_REW))AP_Saltar(-10);break;
                                case 2:if(acao_pronta(AC_PLAY))AP_Tocar();break;
                                case 3:if(acao_pronta(AC_PAUSA))AP_Pausar();break;
                                case 4:if(acao_pronta(AC_FWD))AP_Saltar(+10);break;
                                case 5:if(acao_pronta(AC_STOP))AP_Stop_Completo();break;
                            }
                        }
                    }
                    else if(Cfg.waveform&&rx>=WAVE_X&&rx<WAVE_X+WAVE_W&&
                            ry>=WAVE_Y&&ry<WAVE_Y+WAVE_H&&g_fx.valido){
                        g_clique_nosso=true;
                        if(acao_pronta(AC_SEEK)){
                            float fr=(float)(rx-WAVE_X)/(float)WAVE_W;
                            AP_Seek_Frac(fr);
                        }
                    }
                    else {
                        /* fora dos nossos controlos: vai ao motor */
                        g_clique_nosso=false;
                        events_process_mouse(rx,ry,1,0);
                        GUI_ProcessMouseClick(&MyApp,rx,ry);
                    }
                }
            }
        } else {
            if(click_quiet<3)click_quiet++;
        }

        /* release: fim da pressao. Se o clique foi nosso, nada vai ao motor. */
        if(click_quiet>=3&&mouse_down){
            if(!g_clique_nosso)
                events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            mouse_down=0;
            g_press_ativa=false;
            g_clique_nosso=false;
        }

        AP_Update();
        Flush();
        sys_sleep(g_carga_ativa?1:(focado?16:32));
    }

    sys_exit();
    return 0;
}
