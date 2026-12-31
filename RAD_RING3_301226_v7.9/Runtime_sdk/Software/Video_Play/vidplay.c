/* ============================================================================
   VID PLAYER LBF v1.3 — REPRODUTOR DE AVI/MJPEG
   
   ---------------------------------------------------------------------------
   [FIX v1.3] O DESTINO DO DESENHO
   ---------------------------------------------------------------------------
   Conforme o guia do SDK: sys_draw_string e graphics_fill_rect escrevem
   no ram_buffer. Os campos buffer_ptr_0 / buffer_ptr_1 sao OUTRO destino.
   
   A v1.2 escrevia o video nos buffer_ptr enquanto a lista, o painel e os
   botoes iam para o ram_buffer. O flip alternava entre destinos diferentes
   e o video aparecia intercalado com tela preta.
   
   Agora TUDO vai pelo mesmo caminho: graphics_fill_rect, dentro do
   Render_Cenario, na ordem correcta do Flush. Um unico destino.
   
   Para nao voltar a 220 mil chamadas por frame, agrupamos RUNS de cor
   igual. Num video real os runs sao longos (fundos, ceus, areas planas):
   uma linha de 624 px costuma ter 50-200 runs.
   
   ---------------------------------------------------------------------------
   ORDEM DE DESENHO (do guia do SDK)
   ---------------------------------------------------------------------------
   1. gui_draw_form      prepara o formulario
   2. gui_render_form    pinta o fundo COMPLETO + controlos filhos
                         >>> apaga tudo o que foi desenhado antes <<<
   3. Render_Tudo        desenho proprio por cima: video, lista, painel
   4. OS_IPC_FlipBuffers
   
   Nunca pintar nada entre 1 e 2.
   
   ---------------------------------------------------------------------------
   [v1.2] ABERTURA INCREMENTAL
   ---------------------------------------------------------------------------
   avi_open e avi_build_index fazem dezenas de leituras sincronas.
   Executados num unico clique bloqueavam a janela por segundos.
   Agora sao fases (AB_OPEN -> AB_INDEX -> AB_ALLOC), uma por frame,
   com desenho pelo meio. O utilizador ve progresso.
   
   ---------------------------------------------------------------------------
   ARQUITECTURA
   ---------------------------------------------------------------------------
   VP_CONFIG.H    limites e geometria
   VP_RUNTIME.H   configuracao viva + paleta
   avi_parser.h/c contentor AVI (idx1 validado por amostragem)
   jpeg_dec.h/c   decoder JPEG baseline (IDCT separavel Q16)
   vidplay.c      interface, temporizacao, desenho
   
   ---------------------------------------------------------------------------
   SINCRONIZACAO A/V
   ---------------------------------------------------------------------------
   O audio e o relogio mestre: g_aud_frame_pos / audio_rate da a posicao
   em ms. O video mostra o frame cujo timestamp esta mais proximo.
   Sem audio, o relogio e o tempo real desde o arranque.
   
   ---------------------------------------------------------------------------
   PARA QUEM VAI ADAPTAR
   ---------------------------------------------------------------------------
   VP_Decodificar_Frame()  bytes MJPEG -> RGB888 em g_rgb
   VP_Build_Runs()         linha de g_rgb -> runs de cor igual
   VP_Desenhar_Video()     runs -> graphics_fill_rect no ram_buffer
   
   O resto (audio, temporizacao, interface) e independente do codec.
============================================================================ */

#include "../../sdk/libgui.h"
#include "../../../system/graphics.h"
#include "../../../gui/wm.h"
#include "../../../system/string.h"
#include "../../../system/liblib.h"
#include "../../../system/sysutils.h"
#include "../../components/TOS_IPC.h"

#include "VP_CONFIG.H"
#include "VP_RUNTIME.H"
#include "avi_parser.h"
#include "jpeg_dec.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x,int y,int pressed,int button);
extern int64_t sys_gui_get_prop(void* handle,int prop);

/* ============================================================================
   [1] CONSTANTES
============================================================================ */

#define APP_TITLE  CFG_NOME_APP " " CFG_VERSAO

enum {
    AC_PLAY=0, AC_PAUSA, AC_STOP, AC_ANT, AC_PROX,
    AC_REW, AC_FWD, AC_SEEK, AC_INFO,
    AC_VEL_MENOS, AC_VEL_MAIS, AC_VEL_RESET,
    AC_TOTAL
};

#define VP_MAX_LARGURA  640
#define VP_MAX_ALTURA   360

/* fases da abertura incremental */
enum {
    AB_IDLE=0,
    AB_OPEN,        /* avi_open: headers */
    AB_INDEX,       /* avi_build_index */
    AB_ALLOC,       /* alocar buffers e preparar carga */
    AB_PRONTO
};

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] ESTADO
============================================================================ */

typedef struct {
    char     nome[VP_NOME_MAX];
    uint32_t tamanho;
} Entrada;

enum { EST_PARADO=0, EST_TOCANDO, EST_PAUSA };

static Entrada g_lista[VP_MAX_FICH];
static int  g_n_fich=0, g_sel=0, g_topo=0;

/* contentor */
static avi_info_t  g_avi;
static avi_index_t g_idx;          /* grande: static, nunca na pilha */
static int         g_avi_ok=0;
static char        g_nome[VP_NOME_MAX];

/* abertura incremental */
static int      g_ab_fase=AB_IDLE;
static char     g_ab_nome[VP_NOME_MAX];
static int      g_ab_autoplay=0;

/* video em RAM */
static uint8_t* g_vram=NULL;
static uint32_t g_vram_bytes=0;
static uint32_t g_vram_total=0;
static uint32_t g_vframe_off[VP_MAX_FRAMES];

/* audio em RAM */
static uint8_t* g_aram=NULL;
static uint32_t g_aram_bytes=0;
static uint32_t g_aram_total=0;
static uint32_t g_aram_pos=0;

/* carga dos dados */
static int      g_carga_ativa=0;
static int      g_carga_fase=0;    /* 0=video 1=audio */
static uint32_t g_carga_feito=0;
static uint32_t g_carga_alvo=0;
static uint32_t g_carga_frame=0;
static uint32_t g_carga_blocos=0;
static uint64_t g_carga_t0=0;
static uint32_t g_res_ms=0;
static uint32_t g_res_kbps=0;
static int      g_res_valido=0;

/* reproducao */
static int      g_estado=EST_PARADO;
static uint32_t g_frame_actual=0;
static int      g_sid=-1;
static int      g_mudo=0;
static int      g_velocidade=VEL_NORMAL;

static uint32_t g_aud_frame_pos=0;
static uint32_t g_rs_frac=0;
static uint32_t g_duracao_ms=0;

static uint64_t g_play_t0=0;
static uint32_t g_play_ms_base=0;

static uint64_t g_aud_t0=0;
static uint64_t g_aud_ms_feitos=0;
static int      g_aud_ini=0;

static int16_t  g_out[VP_OUT_FRAMES*2] __attribute__((aligned(16)));

/* frame descodificado em RGB888 */
static uint8_t* g_rgb=NULL;
static uint32_t g_rgb_w=0, g_rgb_h=0;

/* ---------------------------------------------------------------------------
   RUNS DE COR
   
   Uma linha escalada e decomposta em sequencias de pixels iguais.
   Cada run vira UMA chamada graphics_fill_rect em vez de N.
   
   Cache por linha de origem: quando ampliamos (320->624) cada linha
   e usada ~2x, e os runs sao reaproveitados.
--------------------------------------------------------------------------- */
typedef struct {
    uint32_t cor;
    uint16_t n;
} run_t;

static run_t    g_runs[VID_W];
static int      g_n_runs=0;
static int      g_runs_sy=-1;

/* rectangulo do video dentro da area */
static int      g_v_dx=0, g_v_dy=0, g_v_dw=0, g_v_dh=0;

/* metricas */
static uint64_t g_frames_desenhados=0;
static uint64_t g_frames_saltados=0;
static uint32_t g_decode_ultimo_us=0;
static uint32_t g_decode_max_us=0;
static uint32_t g_blit_ultimo_us=0;
static uint32_t g_blit_max_us=0;
static uint32_t g_runs_medio=0;
static uint32_t g_jpeg_falhas=0;
static int      g_jpeg_ultimo_erro=0;

static uint64_t g_ring_pedidos=0;
static uint64_t g_ring_aceites=0;

/* debounce */
static uint64_t g_clique_t=0;
static int      g_clique_x=-9999, g_clique_y=-9999;
static uint64_t g_acao_t[AC_TOTAL];
static int      g_btn_flash=-1, g_btn_flash_frames=0;

static int      g_hz=100;
static int      g_hz_fonte=0;

static char     g_msg[96];
static int      g_msg_timer=0;
static int      g_tick=0;

/* ============================================================================
   [3] PROTOTIPOS
============================================================================ */

static void Render_Tudo(void);
static void Flush(void);
static void Msg(const char* m);
static uint32_t ticks_ms(uint64_t t);
static void VP_Recarregar_Lista(void);
static void VP_Fechar(void);
static void VP_Parar(void);
static void VP_Iniciar(const char* nome);
static void VP_Proxima(int dir);
static void VP_Libertar(void);
static uint32_t VP_Pos_ms(void);
static void VP_Desenhar_Video(void);
static void VP_Abertura_Passo(void);

/* ============================================================================
   [4] HELPERS
============================================================================ */

static void s_copy(char* o,size_t n,const char* i){
    if(!o||n==0)return;
    if(!i)i="";
    strncpy(o,i,n-1); o[n-1]='\0';
}
static void s_cat(char* o,size_t n,const char* i){
    if(!o||n==0||!i)return;
    size_t u=strlen(o);
    if(u>=n-1)return;
    strncat(o,i,n-u-1); o[n-1]='\0';
}
static void num_cat(char* o,size_t n,int v){
    char b[16]; itoa((uint64_t)(uint32_t)v,b,10); s_cat(o,n,b);
}
static void Msg(const char* m){ s_copy(g_msg,sizeof(g_msg),m); g_msg_timer=120; }

static int str_igual(const char* a,const char* b){
    if(!a||!b)return 0;
    while(*a&&*b){ if(*a!=*b)return 0; a++;b++; }
    return (*a=='\0'&&*b=='\0');
}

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
    if(w<=0||h<=0)return;
    graphics_fill_rect(x,y,w,1,cor);
    graphics_fill_rect(x,y+h-1,w,1,cor);
    graphics_fill_rect(x,y,1,h,cor);
    graphics_fill_rect(x+w-1,y,1,h,cor);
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

static uint32_t ticks_ms(uint64_t t){
    if(g_hz<=0)return 0;
    return (uint32_t)((t*1000ULL)/(uint64_t)g_hz);
}
static uint64_t agora_ms(void){ return ticks_ms(get_system_ticks()); }

static void Detectar_Hz(void){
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

static int clique_aceite(int x,int y){
    uint64_t t=agora_ms();
    int dx=x-g_clique_x, dy=y-g_clique_y;
    if(dx<0)dx=-dx; if(dy<0)dy=-dy;
    int moveu=(dx>CLIQUE_DIST||dy>CLIQUE_DIST);
    int passou=(t-g_clique_t)>=CLIQUE_MS;
    if(!moveu&&!passou)return 0;
    g_clique_t=t; g_clique_x=x; g_clique_y=y;
    return 1;
}
static int acao_pronta(int id){
    if(id<0||id>=AC_TOTAL)return 0;
    uint64_t t=agora_ms();
    if((t-g_acao_t[id])<ACAO_MS)return 0;
    g_acao_t[id]=t;
    return 1;
}
static void btn_flash(int i){ g_btn_flash=i; g_btn_flash_frames=8; }

static int eh_avi(const char* n){
    int len=(int)strlen(n);
    if(len<4)return 0;
    const char* e=n+len-4;
    if(e[0]!='.')return 0;
    char a=e[1],b=e[2],c=e[3];
    if(a>='A'&&a<='Z')a+=32;
    if(b>='A'&&b<='Z')b+=32;
    if(c>='A'&&c<='Z')c+=32;
    return a=='a'&&b=='v'&&c=='i';
}

/* ============================================================================
   [5] LISTA DE FICHEIROS
============================================================================ */

static void VP_Recarregar_Lista(void){
    g_n_fich=0; g_sel=0; g_topo=0;

    char nome[VP_NOME_MAX];
    file_info_t fi;

    for(int i=0;i<512&&g_n_fich<VP_MAX_FICH;i++){
        int r=sys_fat_readdir(i,nome,&fi);
        if(r<=0)break;
        if(fi.attributes & ATTR_DIR)continue;
        if(!eh_avi(nome))continue;
        s_copy(g_lista[g_n_fich].nome,VP_NOME_MAX,nome);
        g_lista[g_n_fich].tamanho=fi.size;
        g_n_fich++;
    }

    if(g_n_fich==0) Msg("Nenhum .avi neste directorio");
    else{
        char m[64]; m[0]='\0';
        num_cat(m,sizeof(m),g_n_fich);
        s_cat(m,sizeof(m)," ficheiro(s) AVI");
        Msg(m);
    }
}

/* ============================================================================
   [6] LIBERTAR
============================================================================ */

static void VP_Libertar(void){
    if(g_vram){ free(g_vram); g_vram=NULL; }
    if(g_aram){ free(g_aram); g_aram=NULL; }
    if(g_rgb){ free(g_rgb); g_rgb=NULL; }
    g_vram_bytes=0; g_vram_total=0;
    g_aram_bytes=0; g_aram_total=0; g_aram_pos=0;
    g_rgb_w=0; g_rgb_h=0;
    g_carga_ativa=0; g_carga_blocos=0;
    g_carga_alvo=0;
    g_avi_ok=0;
    g_runs_sy=-1;
    g_n_runs=0;
    g_v_dw=0; g_v_dh=0;
    memset(&g_idx,0,sizeof(g_idx));
}

/* ============================================================================
   [7] ABERTURA INCREMENTAL
   
   Cada fase corre num frame, com desenho pelo meio. Evita a janela
   congelada durante as dezenas de leituras de headers e do indice.
============================================================================ */

static void VP_Abertura_Iniciar(const char* nome,int autoplay){
    VP_Parar();
    VP_Libertar();
    s_copy(g_ab_nome,VP_NOME_MAX,nome);
    s_copy(g_nome,VP_NOME_MAX,nome);
    g_ab_autoplay=autoplay;
    g_ab_fase=AB_OPEN;
    Msg("A abrir...");
}

static void VP_Abertura_Passo(void){
    if(g_ab_fase==AB_IDLE) return;

    /* ---- FASE 1: headers ---- */
    if(g_ab_fase==AB_OPEN){
        if(!avi_open(g_ab_nome,&g_avi)){
            Msg("Nao e um AVI valido");
            g_ab_fase=AB_IDLE;
            return;
        }
        if(g_avi.video_fourcc!=AVI_FOURCC_MJPG){
            char fcc[8]; avi_fourcc_str(g_avi.video_fourcc,fcc);
            char m[80]; m[0]='\0';
            s_copy(m,sizeof(m),"Codec ");
            s_cat(m,sizeof(m),fcc);
            s_cat(m,sizeof(m)," nao suportado");
            Msg(m);
            g_ab_fase=AB_IDLE;
            return;
        }
        if(g_avi.largura>VP_MAX_LARGURA||g_avi.altura>VP_MAX_ALTURA){
            Msg("Resolucao max 640x360");
            g_ab_fase=AB_IDLE;
            return;
        }
        g_ab_fase=AB_INDEX;
        Msg("A indexar frames...");
        return;
    }

    /* ---- FASE 2: indice ---- */
    if(g_ab_fase==AB_INDEX){
        if(!avi_build_index(g_ab_nome,&g_avi,&g_idx)){
            Msg("Falha a construir o indice");
            g_ab_fase=AB_IDLE;
            return;
        }
        if(g_idx.n_video==0){
            Msg("Indice sem frames");
            g_ab_fase=AB_IDLE;
            return;
        }
        g_ab_fase=AB_ALLOC;
        Msg("A preparar buffers...");
        return;
    }

    /* ---- FASE 3: alocar e arrancar a carga ---- */
    if(g_ab_fase==AB_ALLOC){
        g_avi_ok=1;

        if(g_avi.audio_ok && g_avi.audio_pcm && g_idx.audio_ms_total>0)
            g_duracao_ms=g_idx.audio_ms_total;
        else
            g_duracao_ms=(uint32_t)(((uint64_t)g_idx.n_video*g_avi.us_por_frame)/1000ULL);

        g_rgb_w=g_avi.largura;
        g_rgb_h=g_avi.altura;
        g_rgb=(uint8_t*)malloc(g_rgb_w*g_rgb_h*3);
        if(!g_rgb){
            Msg("Sem RAM para o frame");
            VP_Libertar();
            g_ab_fase=AB_IDLE;
            return;
        }
        memset(g_rgb,32,g_rgb_w*g_rgb_h*3);

        uint64_t vt=0;
        for(uint32_t i=0;i<g_idx.n_video;i++) vt+=g_idx.video[i].size;

        if(vt>0 && vt<=VP_RAM_MAX){
            g_vram=(uint8_t*)malloc((uint32_t)vt);
            if(g_vram){
                g_vram_total=(uint32_t)vt;
                uint32_t off=0;
                for(uint32_t i=0;i<g_idx.n_video;i++){
                    g_vframe_off[i]=off;
                    off+=g_idx.video[i].size;
                }
            }
        }

        if(g_avi.audio_ok && g_avi.audio_pcm &&
           g_idx.audio_bytes_total>0 &&
           g_idx.audio_bytes_total<=VP_AUD_RAM_MAX){
            g_aram=(uint8_t*)malloc((uint32_t)g_idx.audio_bytes_total);
            if(g_aram) g_aram_total=(uint32_t)g_idx.audio_bytes_total;
        }

        g_jpeg_falhas=0;
        g_jpeg_ultimo_erro=0;
        g_frames_desenhados=0;
        g_frames_saltados=0;

        g_carga_ativa=1;
        g_carga_fase=0;
        g_carga_feito=0;
        g_carga_frame=0;
        g_carga_blocos=0;
        g_carga_t0=get_system_ticks();
        g_res_valido=0;
        g_carga_alvo=g_vram_total+g_aram_total;

        if(g_carga_alvo==0){
            g_carga_ativa=0;
            g_res_valido=1;
            g_res_ms=0; g_res_kbps=0;
            if(g_ab_autoplay){
                g_estado=EST_TOCANDO;
                g_play_t0=get_system_ticks();
                g_play_ms_base=0;
            }
        } else {
            g_estado=EST_PARADO;
            Msg("A carregar...");
        }

        g_ab_fase=AB_IDLE;
        return;
    }
}

/* ============================================================================
   [8] CARGA DOS DADOS — um passo por frame
============================================================================ */

/* ============================================================================
   [8] CARGA DOS DADOS
   
   ---------------------------------------------------------------------------
   [FIX] LOTES GRANDES, NAO FRAME A FRAME
   ---------------------------------------------------------------------------
   Antes: um frame de video por iteracao do loop principal. Como cada
   iteracao desenha a interface completa (video com runs, lista, painel)
   e faz flip, custava centenas de ms. Para 380 frames = minutos.
   
   Agora: acumulamos ate VP_CARGA_LOTE bytes por iteracao. O numero de
   voltas cai de 380 para ~32 num ficheiro de 8 MB.
   
   O audio ja usava blocos de 32 KB; subimos para o mesmo lote.
   
   ---------------------------------------------------------------------------
   Porque isto funciona
   ---------------------------------------------------------------------------
   O storage tem cache read-ahead. Leituras sequenciais de frames
   vizinhos acertam no cache e sao servidas por memcpy. Agrupar
   varias numa iteracao aproveita isso sem pagar o desenho entre elas.
============================================================================ */

/* bytes a ler por iteracao do loop principal durante a carga */
#define VP_CARGA_LOTE   (256u*1024u)

static int VP_Carga_Passo(void){
    if(!g_carga_ativa) return 0;

    /* ---- FASE 0: VIDEO — varios frames por chamada ---- */
    if(g_carga_fase==0){
        if(!g_vram || g_carga_frame>=g_idx.n_video){
            g_vram_bytes=g_vram_total;
            g_carga_fase=1;
            g_carga_feito=0;
            return 1;
        }

        uint32_t acumulado=0;

        while(g_carga_frame<g_idx.n_video && acumulado<VP_CARGA_LOTE){
            uint32_t i=g_carga_frame;
            uint32_t sz=g_idx.video[i].size;
            uint32_t off=g_vframe_off[i];

            if(sz==0 || off+sz>g_vram_total){
                g_carga_frame++;
                continue;
            }

            if(sys_fat_read_at(g_nome,g_vram+off,sz,g_idx.video[i].off)!=0){
                Msg("Carga do video interrompida");
                g_carga_ativa=0;
                return 0;
            }
            acumulado+=sz;
            g_carga_feito+=sz;
            g_carga_frame++;
            g_carga_blocos++;
        }

        if(g_carga_frame>=g_idx.n_video){
            g_vram_bytes=g_vram_total;
            g_carga_fase=1;
            g_carga_feito=0;
        }
        return 1;
    }

    /* ---- FASE 1: AUDIO — blocos grandes ---- */
    if(g_carga_fase==1){
        if(!g_aram || g_aram_bytes>=g_aram_total){
            g_aram_bytes=g_aram_total;
            g_carga_ativa=0;

            uint32_t dt=ticks_ms(get_system_ticks()-g_carga_t0);
            g_res_ms=dt;
            uint64_t total=(uint64_t)g_vram_bytes+g_aram_bytes;
            g_res_kbps = dt>0 ? (uint32_t)((total*1000ULL)/dt/1024ULL) : 0;
            g_res_valido=1;

            g_frame_actual=0;
            g_aud_frame_pos=0;
            g_aram_pos=0;
            g_rs_frac=0;
            g_aud_ini=0;
            g_play_t0=get_system_ticks();
            g_play_ms_base=0;
            g_frames_desenhados=0;
            g_frames_saltados=0;

            if(g_ab_autoplay){
                g_estado=EST_TOCANDO;
                char m[80]; m[0]='\0';
                s_copy(m,sizeof(m),"Carregado em ");
                { char t[16]; tempo_curto(dt,t,sizeof(t)); s_cat(m,sizeof(m),t); }
                Msg(m);
            } else {
                g_estado=EST_PARADO;
                Msg("Pronto — ESPACO para tocar");
            }
            return 0;
        }

        uint32_t falta=g_aram_total-g_aram_bytes;
        uint32_t ler=(falta<VP_CARGA_LOTE)?falta:VP_CARGA_LOTE;
        if(g_avi.audio_block_align>0)
            ler=(ler/g_avi.audio_block_align)*g_avi.audio_block_align;
        if(ler==0) ler=falta;

        uint32_t copiado=0;
        while(copiado<ler){
            /* encontra o bloco de audio que contem o byte alvo */
            uint64_t alvo=(uint64_t)g_aram_bytes+copiado;
            uint64_t acc=0;
            uint32_t bi=0;
            for(bi=0;bi<g_idx.n_audio;bi++){
                if(alvo<acc+g_idx.audio[bi].size) break;
                acc+=g_idx.audio[bi].size;
            }
            if(bi>=g_idx.n_audio) break;

            uint32_t dentro=(uint32_t)(alvo-acc);
            uint32_t disp=g_idx.audio[bi].size-dentro;
            uint32_t n=ler-copiado;
            if(n>disp)n=disp;
            if(n==0)break;

            if(sys_fat_read_at(g_nome,g_aram+g_aram_bytes+copiado,n,
                               g_idx.audio[bi].off+dentro)!=0){
                Msg("Carga do audio interrompida");
                g_carga_ativa=0;
                return 0;
            }
            copiado+=n;
            g_carga_blocos++;
        }
        if(copiado==0){ g_carga_ativa=0; return 0; }
        g_aram_bytes+=copiado;
        g_carga_feito+=copiado;
        return 1;
    }

    g_carga_ativa=0;
    return 0;
}

/* ============================================================================
   [9] DECODIFICAR
============================================================================ */

static int VP_Decodificar_Frame(const uint8_t* jpg,uint32_t n){
    if(!jpg||n==0||!g_rgb) return 0;

    uint64_t t0=get_system_ticks();

    jpeg_info_t ji;
    int ok=jpeg_decode(jpg,n,g_rgb,g_rgb_w*g_rgb_h*3,&ji);

    uint32_t dt=(uint32_t)(get_system_ticks()-t0);
    g_decode_ultimo_us=dt*1000;
    if(g_decode_ultimo_us>g_decode_max_us) g_decode_max_us=g_decode_ultimo_us;

    if(!ok){
        g_jpeg_falhas++;
        g_jpeg_ultimo_erro=ji.ultimo_erro;
        return 0;
    }
    return 1;
}

static const uint8_t* VP_Frame_Bytes(uint32_t i,uint8_t* tmp,uint32_t cap,uint32_t* out_n){
    if(i>=g_idx.n_video) return NULL;
    uint32_t sz=g_idx.video[i].size;
    if(out_n)*out_n=sz;

    if(g_vram && i<VP_MAX_FRAMES){
        uint32_t off=g_vframe_off[i];
        if(off+sz<=g_vram_bytes) return g_vram+off;
    }
    if(sz>cap) return NULL;
    if(sys_fat_read_at(g_nome,tmp,sz,g_idx.video[i].off)!=0) return NULL;
    return tmp;
}

/* ============================================================================
   [10] DESENHAR O VIDEO
   
   ---------------------------------------------------------------------------
   DESTINO: ram_buffer, via graphics_fill_rect
   
   Igual ao resto da interface. Nada de buffer_ptr — era isso que
   causava o piscar entre a imagem e a tela preta.
   
   ---------------------------------------------------------------------------
   RUNS DE COR IGUAL
   
   Percorremos a linha escalada e agrupamos pixels consecutivos da
   mesma cor. Cada grupo vira uma chamada fill_rect(x,y,n,1,cor).
   
   Em video real isto reduz muito: fundos e areas planas dao runs
   longos. Uma linha de 624 px pode ter 50-200 runs.
   
   ---------------------------------------------------------------------------
   CACHE POR LINHA DE ORIGEM
   
   Quando ampliamos, varias linhas de destino mapeiam para a mesma
   linha de origem. Os runs sao construidos uma vez e reutilizados.
============================================================================ */

static void VP_Calc_Rect(void){
    if(!g_rgb||g_rgb_w==0||g_rgb_h==0){
        g_v_dw=0; g_v_dh=0;
        return;
    }
    int dw,dh;
    if(Cfg.escalar){
        uint32_t ex=(uint32_t)VID_W*1000/g_rgb_w;
        uint32_t ey=(uint32_t)VID_H*1000/g_rgb_h;
        uint32_t e=(ex<ey)?ex:ey;
        dw=(int)(g_rgb_w*e/1000);
        dh=(int)(g_rgb_h*e/1000);
    } else {
        dw=(int)g_rgb_w; dh=(int)g_rgb_h;
    }
    if(dw>VID_W)dw=VID_W;
    if(dh>VID_H)dh=VID_H;
    if(dw<1)dw=1;
    if(dh<1)dh=1;

    g_v_dw=dw;
    g_v_dh=dh;
    g_v_dx=VID_X+(VID_W-dw)/2;
    g_v_dy=VID_Y+(VID_H-dh)/2;
}

static void VP_Build_Runs(int sy){
    if(sy<0)sy=0;
    if(sy>=(int)g_rgb_h)sy=(int)g_rgb_h-1;

    const uint8_t* ln=g_rgb+(uint32_t)sy*g_rgb_w*3;
    int dw=g_v_dw;

    g_n_runs=0;
    uint32_t cor_ant=0xFFFFFFFFu;
    int inicio=0;

    for(int x=0;x<dw;x++){
        uint32_t sx=(uint32_t)x*g_rgb_w/(uint32_t)dw;
        if(sx>=g_rgb_w)sx=g_rgb_w-1;
        const uint8_t* p=ln+sx*3;
        uint32_t cor=((uint32_t)p[0]<<16)|((uint32_t)p[1]<<8)|p[2];

        if(cor!=cor_ant){
            /* fecha o run anterior */
            if(g_n_runs>0){
                int n=x-inicio;
                if(n>0 && n<=65535)
                    g_runs[g_n_runs-1].n=(uint16_t)n;
            }
            if(g_n_runs<VID_W){
                g_runs[g_n_runs].cor=cor;
                g_runs[g_n_runs].n=1;
                g_n_runs++;
                inicio=x;
            }
            cor_ant=cor;
        }
    }
    /* fecha o ultimo */
    if(g_n_runs>0){
        int n=dw-inicio;
        if(n>0 && n<=65535)
            g_runs[g_n_runs-1].n=(uint16_t)n;
    }

    g_runs_sy=sy;
}

static void VP_Desenhar_Video(void){
    /* fundo e moldura da area */
    graphics_fill_rect(VID_X,VID_Y,VID_W,VID_H,COR_VIDEO_BG);
    Borda(VID_X,VID_Y,VID_W,VID_H,COR_BORDA);

    if(!g_rgb||g_rgb_w==0||g_rgb_h==0){
        const char* t;
        if(g_ab_fase!=AB_IDLE)  t="A abrir o ficheiro...";
        else if(g_carga_ativa)  t="A carregar...";
        else if(!g_avi_ok)      t="Selecciona um .avi e carrega ESPACO";
        else                    t="Pronto";
        sys_draw_string(VID_X+VID_W/2-(int)strlen(t)*4,
                        VID_Y+VID_H/2-4,(char*)t,0x506878,1);
        return;
    }

    VP_Calc_Rect();
    if(g_v_dw<=0||g_v_dh<=0) return;

    uint64_t tb=get_system_ticks();
    uint32_t total_runs=0;

    g_runs_sy=-1;   /* invalida no inicio de cada desenho */

    for(int y=0;y<g_v_dh;y++){
        int sy=(int)((uint32_t)y*g_rgb_h/(uint32_t)g_v_dh);
        if(sy>=(int)g_rgb_h)sy=(int)g_rgb_h-1;

        if(sy!=g_runs_sy) VP_Build_Runs(sy);

        int x=g_v_dx;
        int yy=g_v_dy+y;
        for(int r=0;r<g_n_runs;r++){
            int n=g_runs[r].n;
            if(n<=0) continue;
            graphics_fill_rect(x,yy,n,1,g_runs[r].cor);
            x+=n;
        }
        total_runs+=(uint32_t)g_n_runs;
    }

    uint32_t dt=(uint32_t)(get_system_ticks()-tb);
    g_blit_ultimo_us=dt*1000;
    if(g_blit_ultimo_us>g_blit_max_us) g_blit_max_us=g_blit_ultimo_us;
    g_runs_medio = g_v_dh>0 ? total_runs/(uint32_t)g_v_dh : 0;

    /* overlay opcional (tecla I) */
    if(Cfg.mostrar_info && g_avi_ok){
        char l[80]; l[0]='\0';
        num_cat(l,sizeof(l),(int)g_frame_actual);
        s_cat(l,sizeof(l),"/");
        num_cat(l,sizeof(l),(int)g_idx.n_video);
        s_cat(l,sizeof(l),"  ");
        num_cat(l,sizeof(l),(int)g_rgb_w);
        s_cat(l,sizeof(l),"x");
        num_cat(l,sizeof(l),(int)g_rgb_h);
        graphics_fill_rect(VID_X+4,VID_Y+4,(int)strlen(l)*8+8,14,0x000000);
        sys_draw_string(VID_X+8,VID_Y+7,l,0xFFFFFF,1);

        if(g_jpeg_falhas>0){
            char av[96]; av[0]='\0';
            s_copy(av,sizeof(av),"falhas ");
            num_cat(av,sizeof(av),(int)g_jpeg_falhas);
            s_cat(av,sizeof(av),": ");
            s_cat(av,sizeof(av),jpeg_erro_str(g_jpeg_ultimo_erro));
            int tw=(int)strlen(av)*8;
            graphics_fill_rect(VID_X+VID_W/2-tw/2-6,VID_Y+VID_H-22,tw+12,16,0x201000);
            sys_draw_string(VID_X+VID_W/2-tw/2,VID_Y+VID_H-19,av,COR_ERRO,1);
        }
    }
}

/* ============================================================================
   [11] AUDIO
   
   Conversor identico ao do WavPlay: PCM do AVI -> 48 kHz stereo 16-bit.
   Reamostragem por interpolacao linear em ponto fixo 16.16.
============================================================================ */

static inline int amostra_pcm(const uint8_t* p){
    if(g_avi.audio_bits==8) return ((int)p[0]-128)*256;
    return (int)(int16_t)((uint32_t)p[0]|((uint32_t)p[1]<<8));
}

static uint32_t VP_Converter_Audio(void){
    if(!g_aram||g_avi.audio_block_align==0) return 0;
    if(g_aram_pos>=g_aram_bytes) return 0;

    uint32_t bs=g_avi.audio_bits/8;
    uint32_t bf=(uint32_t)g_avi.audio_canais*bs;
    if(bf==0) return 0;

    const uint8_t* base=g_aram+g_aram_pos;
    uint32_t in_frames=(g_aram_bytes-g_aram_pos)/bf;
    if(in_frames<2) return 0;

    uint32_t passo=(uint32_t)(((uint64_t)g_avi.audio_rate<<16)/VP_SAIDA_HZ);
    if(passo==0)passo=1;

    uint32_t produzidos=0,consumidos=0;
    uint32_t limite=VP_BLOCO_FRAMES;
    if(limite>VP_OUT_FRAMES)limite=VP_OUT_FRAMES;

    int32_t ganho=(int32_t)((g_mudo?0:Cfg.volume)*256/100);

    while(produzidos<limite){
        uint32_t i0=consumidos,i1=i0+1;
        if(i1>=in_frames)break;

        const uint8_t* p0=base+i0*bf;
        const uint8_t* p1=base+i1*bf;

        int L0,R0,L1,R1;
        if(g_avi.audio_canais==1){
            L0=R0=amostra_pcm(p0);
            L1=R1=amostra_pcm(p1);
        } else {
            L0=amostra_pcm(p0); R0=amostra_pcm(p0+bs);
            L1=amostra_pcm(p1); R1=amostra_pcm(p1+bs);
        }

        uint32_t f=g_rs_frac>>16;
        int L=L0+(int)(((int64_t)(L1-L0)*(int64_t)f)>>16);
        int R=R0+(int)(((int64_t)(R1-R0)*(int64_t)f)>>16);

        L=(int)(((int64_t)L*ganho)>>8);
        R=(int)(((int64_t)R*ganho)>>8);

        if(L>32767)L=32767; if(L<-32768)L=-32768;
        if(R>32767)R=32767; if(R<-32768)R=-32768;

        g_out[produzidos*2]  =(int16_t)L;
        g_out[produzidos*2+1]=(int16_t)R;
        produzidos++;

        g_rs_frac+=passo;
        consumidos+=g_rs_frac>>16;
        g_rs_frac&=0xFFFF;
    }

    g_aram_pos      += consumidos*bf;
    g_aud_frame_pos += consumidos;
    return produzidos;
}

/* envio nao-blocante: aceita o parcial e sai, nunca insiste */
static void VP_Enviar(int16_t* buf,uint32_t bytes){
    if(g_sid<0){
        int s=sys_audio_open();
        if(s<0)return;
        g_sid=s;
        sys_audio_set_volume((uint8_t)Cfg.volume,g_mudo?true:false);
    }
    g_ring_pedidos+=bytes;

    uint32_t off=0;
    while(off<bytes){
        uint32_t resto=bytes-off;
        uint32_t chunk=resto<4096?resto:4096;
        chunk &= ~3u;
        if(chunk==0)break;
        int w=sys_audio_write(g_sid,(uint8_t*)buf+off,chunk);
        if(w<=0)break;
        off+=(uint32_t)w;
        g_ring_aceites+=(uint64_t)w;
        if(w<(int)chunk)break;
    }
}

static int VP_Passo_Audio(void){
    if(!g_aram||g_aram_pos>=g_aram_bytes)return 0;
    uint32_t n=VP_Converter_Audio();
    if(n==0)return 0;
    VP_Enviar(g_out,n*4);
    return 1;
}

/* ============================================================================
   [12] POSICAO E SEEK
============================================================================ */

static uint32_t VP_Pos_ms(void){
    if(!g_avi_ok) return 0;
    if(g_aram && g_avi.audio_rate>0)
        return (uint32_t)(((uint64_t)g_aud_frame_pos*1000ULL)/g_avi.audio_rate);
    if(g_estado==EST_TOCANDO){
        uint64_t d=ticks_ms(get_system_ticks()-g_play_t0);
        return g_play_ms_base+(uint32_t)((d*(uint64_t)g_velocidade)/100ULL);
    }
    return g_play_ms_base;
}

static void VP_Seek_ms(uint32_t ms){
    if(!g_avi_ok)return;
    if(ms>g_duracao_ms)ms=g_duracao_ms;

    if(g_avi.us_por_frame>0){
        uint32_t f=(uint32_t)(((uint64_t)ms*1000ULL)/g_avi.us_por_frame);
        if(f>=g_idx.n_video)f=g_idx.n_video-1;
        g_frame_actual=f;
    }
    if(g_aram && g_avi.audio_bytes_sec>0){
        uint64_t byte=((uint64_t)ms*g_avi.audio_bytes_sec)/1000ULL;
        if(g_avi.audio_block_align>0)
            byte=(byte/g_avi.audio_block_align)*g_avi.audio_block_align;
        if(byte>g_aram_bytes)byte=g_aram_bytes;
        g_aram_pos=(uint32_t)byte;
        if(g_avi.audio_block_align>0)
            g_aud_frame_pos=(uint32_t)(byte/g_avi.audio_block_align);
    }
    g_rs_frac=0;
    g_aud_ini=0;
    g_play_t0=get_system_ticks();
    g_play_ms_base=ms;
    g_frames_desenhados=0;   /* forca redesenho do frame actual */
}

static void VP_Saltar(int seg){
    if(!g_avi_ok)return;
    int64_t nova=(int64_t)VP_Pos_ms()+(int64_t)seg*1000;
    if(nova<0)nova=0;
    if(nova>(int64_t)g_duracao_ms)nova=g_duracao_ms;
    VP_Seek_ms((uint32_t)nova);
    char m[48]; m[0]='\0';
    if(seg>0)s_copy(m,sizeof(m),"+");
    num_cat(m,sizeof(m),seg);
    s_cat(m,sizeof(m)," s");
    Msg(m);
}

/* ============================================================================
   [13] CONTROLOS
============================================================================ */

static void VP_Parar(void){
    g_estado=EST_PARADO;
    if(g_sid>=0){
        memset(g_out,0,sizeof(g_out));
        VP_Enviar(g_out,4096);
        sys_audio_close(g_sid);
        g_sid=-1;
    }
    g_aud_ini=0;
    g_frame_actual=0;
    g_aud_frame_pos=0;
    g_aram_pos=0;
    g_rs_frac=0;
    g_play_ms_base=0;
}

static void VP_Iniciar(const char* nome){
    VP_Abertura_Iniciar(nome,1);
}

static void VP_Tocar(void){
    if(g_carga_ativa||g_ab_fase!=AB_IDLE)return;
    if(g_estado==EST_TOCANDO)return;

    if(g_estado==EST_PAUSA){
        g_estado=EST_TOCANDO;
        g_aud_ini=0;
        g_play_t0=get_system_ticks();
        Msg("A tocar");
        return;
    }
    if(g_avi_ok){
        g_estado=EST_TOCANDO;
        g_aud_ini=0;
        g_play_t0=get_system_ticks();
        g_play_ms_base=0;
        g_frame_actual=0;
        g_aud_frame_pos=0;
        g_aram_pos=0;
        g_rs_frac=0;
        g_frames_desenhados=0;
        Msg("A tocar");
    } else if(g_n_fich>0){
        VP_Iniciar(g_lista[g_sel].nome);
    }
}

static void VP_Pausar(void){
    if(g_carga_ativa)return;
    if(g_estado!=EST_TOCANDO)return;
    g_play_ms_base=VP_Pos_ms();
    g_estado=EST_PAUSA;
    Msg("Pausa");
}

static void VP_Toggle(void){
    if(g_carga_ativa||g_ab_fase!=AB_IDLE)return;
    if(g_estado==EST_TOCANDO)VP_Pausar();
    else VP_Tocar();
}

static void VP_Stop_Completo(void){
    VP_Parar();
    VP_Libertar();
    g_ab_fase=AB_IDLE;
    g_nome[0]='\0';
    Msg("Parado");
}

static void VP_Proxima(int dir){
    if(g_n_fich==0)return;
    if(g_carga_ativa||g_ab_fase!=AB_IDLE)return;
    int novo=g_sel+dir;
    if(novo<0)novo=g_n_fich-1;
    if(novo>=g_n_fich)novo=0;
    g_sel=novo;
    if(g_sel<g_topo)g_topo=g_sel;
    if(g_sel>=g_topo+LIST_LINHAS)g_topo=g_sel-LIST_LINHAS+1;
    if(Cfg.autoplay||g_estado!=EST_PARADO)VP_Iniciar(g_lista[g_sel].nome);
}

static void VP_Velocidade(int delta){
    int nova=g_velocidade+delta;
    if(nova<VEL_MIN)nova=VEL_MIN;
    if(nova>VEL_MAX)nova=VEL_MAX;
    if(nova==g_velocidade)return;
    g_play_ms_base=VP_Pos_ms();
    g_play_t0=get_system_ticks();
    g_velocidade=nova;
    g_aud_ini=0;
    char m[48]; m[0]='\0';
    s_copy(m,sizeof(m),"Velocidade ");
    num_cat(m,sizeof(m),g_velocidade);
    s_cat(m,sizeof(m),"%");
    Msg(m);
}

static void VP_Vel_Reset(void){
    if(g_velocidade==VEL_NORMAL)return;
    g_play_ms_base=VP_Pos_ms();
    g_play_t0=get_system_ticks();
    g_velocidade=VEL_NORMAL;
    g_aud_ini=0;
    Msg("Velocidade 100%");
}

static void VP_Volume(int delta){
    Cfg.volume+=delta;
    if(Cfg.volume<0)Cfg.volume=0;
    if(Cfg.volume>100)Cfg.volume=100;
    sys_audio_set_volume((uint8_t)Cfg.volume,g_mudo?true:false);
    char m[32]; m[0]='\0';
    s_copy(m,sizeof(m),"Volume ");
    num_cat(m,sizeof(m),Cfg.volume);
    s_cat(m,sizeof(m),"%");
    Msg(m);
}

static void VP_Fechar(void){
    VP_Parar();
    VP_Libertar();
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
   [14] UPDATE
============================================================================ */

static void VP_Update(void){
    g_tick++;
    if(g_msg_timer>0)g_msg_timer--;
    if(g_btn_flash_frames>0){
        g_btn_flash_frames--;
        if(g_btn_flash_frames==0)g_btn_flash=-1;
    }

    /* abertura: uma fase por frame */
    if(g_ab_fase!=AB_IDLE){
        VP_Abertura_Passo();
        return;
    }

    /* carga: um passo por frame */
    if(g_carga_ativa){
        VP_Carga_Passo();
        return;
    }

    if(g_estado!=EST_TOCANDO||!g_avi_ok)return;

    /* ---- AUDIO: orcamento temporal ---- */
    int tem_audio=(g_aram && g_aram_total>0);
    if(tem_audio){
        uint64_t agora=get_system_ticks();
        if(!g_aud_ini){
            g_aud_t0=agora;
            g_aud_ms_feitos=0;
            g_aud_ini=1;
            for(int b=0;b<VP_ARRANQUE_BLOCOS;b++){
                if(!VP_Passo_Audio())break;
                g_aud_ms_feitos+=40;
            }
        } else {
            uint64_t passou=ticks_ms(agora-g_aud_t0);
            uint64_t alvo=(passou*(uint64_t)g_velocidade)/100ULL;
            if(alvo>g_aud_ms_feitos){
                uint64_t falta=alvo-g_aud_ms_feitos;
                if(falta>VP_SOLUCO_MAX_MS){
                    g_aud_t0=agora;
                    g_aud_ms_feitos=0;
                    for(int b=0;b<VP_ARRANQUE_BLOCOS;b++){
                        if(!VP_Passo_Audio())break;
                        g_aud_ms_feitos+=40;
                    }
                } else {
                    int blocos=(int)(falta/40ULL);
                    if(blocos>VP_MAX_BLOCOS)blocos=VP_MAX_BLOCOS;
                    for(int b=0;b<blocos;b++){
                        if(!VP_Passo_Audio())break;
                    }
                    if(blocos>0)g_aud_ms_feitos+=(uint64_t)(blocos*40);
                }
            }
        }
    }

    /* ---- VIDEO: frame pelo timestamp ---- */
    uint32_t ms=VP_Pos_ms();

    if(ms>=g_duracao_ms && g_duracao_ms>0){
        if(Cfg.repeat==1) VP_Seek_ms(0);
        else if(Cfg.repeat==2) VP_Proxima(1);
        else {
            g_estado=EST_PARADO;
            Msg("Fim do video");
            if(g_sid>=0){ sys_audio_close(g_sid); g_sid=-1; }
        }
        return;
    }

    uint32_t alvo_frame=0;
    if(g_avi.us_por_frame>0)
        alvo_frame=(uint32_t)(((uint64_t)ms*1000ULL)/g_avi.us_por_frame);
    if(alvo_frame>=g_idx.n_video)alvo_frame=g_idx.n_video-1;

    if(alvo_frame!=g_frame_actual || g_frames_desenhados==0){
        if(alvo_frame>g_frame_actual+1)
            g_frames_saltados+=(alvo_frame-g_frame_actual-1);

        g_frame_actual=alvo_frame;

        static uint8_t tmp[65536];
        uint32_t n=0;
        const uint8_t* jpg=VP_Frame_Bytes(g_frame_actual,tmp,sizeof(tmp),&n);
        if(jpg){
            if(VP_Decodificar_Frame(jpg,n)) g_frames_desenhados++;
        }
    }
}

/* ============================================================================
   [15] RENDER
============================================================================ */

#define VELBX  (TRANS_X+250)
#define VELBY  (TRANS_Y+8)
#define VELBW  26
#define VELBH  16

static void Render_Cenario(void){
    /* fundo em gradiente — barato, sempre */
    for(int i=0;i<10;i++){
        int fh=GH/10, fy=GY+i*fh;
        if(i==9)fh=GH-9*(GH/10);
        graphics_fill_rect(GX,fy,GW,fh,Mistura(0x081018,0x101C2C,i*100/9));
    }

    /* ------------------------------------------------------------------
       MODO CARGA
       
       Durante a abertura ou carga nao ha video para mostrar. Desenhar
       a lista, o transporte e os runs de video custa centenas de ms
       por iteracao — e eram essas iteracoes que faziam a carga durar
       minutos.
       
       Aqui desenhamos SO a caixa de progresso. O resto fica para
       quando a carga terminar.
    ------------------------------------------------------------------ */
    int modo_carga=(g_carga_ativa||g_ab_fase!=AB_IDLE);

    if(modo_carga){
        /* area de video vazia */
        graphics_fill_rect(VID_X,VID_Y,VID_W,VID_H,COR_VIDEO_BG);
        Borda(VID_X,VID_Y,VID_W,VID_H,COR_BORDA);

        /* caixa de progresso */
        int cx=VID_X+VID_W/2, cy=VID_Y+VID_H/2;
        int bw=400,bh=120;
        int bx=cx-bw/2,by=cy-bh/2;

        graphics_fill_rect(bx,by,bw,bh,0x102040);
        Borda(bx,by,bw,bh,Cfg_Acento());
        Borda(bx+2,by+2,bw-4,bh-4,Shade(Cfg_Acento(),-60));

        const char* tit;
        if(g_ab_fase==AB_OPEN)       tit="A LER CABECALHOS";
        else if(g_ab_fase==AB_INDEX) tit="A INDEXAR FRAMES";
        else if(g_ab_fase==AB_ALLOC) tit="A PREPARAR BUFFERS";
        else if(g_carga_fase==0)     tit="A CARREGAR VIDEO";
        else                         tit="A CARREGAR AUDIO";

        int tw=(int)strlen(tit)*8;
        sys_draw_string(cx-tw/2,by+14,tit,0xFFFFFF,1);

        int px=bx+20,pw=bw-40;
        graphics_fill_rect(px,by+38,pw,14,0x203040);

        if(g_ab_fase!=AB_IDLE){
            int w=pw*((int)g_ab_fase)/3;
            graphics_fill_rect(px,by+38,w,14,Cfg_Acento());
        } else if(g_carga_alvo>0){
            uint64_t feito=(g_carga_fase==0)?g_carga_feito
                                           :((uint64_t)g_vram_bytes+g_carga_feito);
            int w=(int)((feito*(uint64_t)pw)/g_carga_alvo);
            graphics_fill_rect(px,by+38,w,14,Cfg_Acento());
        }
        Borda(px,by+38,pw,14,0x384858);

        if(g_ab_fase==AB_IDLE && g_carga_alvo>0){
            uint64_t feito=(g_carga_fase==0)?g_carga_feito
                                           :((uint64_t)g_vram_bytes+g_carga_feito);
            uint32_t pct=(uint32_t)((feito*100ULL)/g_carga_alvo);

            char l[80]; l[0]='\0';
            num_cat(l,sizeof(l),(int)pct);
            s_cat(l,sizeof(l),"%   ");
            num_cat(l,sizeof(l),(int)(feito/1024));
            s_cat(l,sizeof(l)," / ");
            num_cat(l,sizeof(l),(int)(g_carga_alvo/1024));
            s_cat(l,sizeof(l)," KB");
            tw=(int)strlen(l)*8;
            sys_draw_string(cx-tw/2,by+58,l,0x8FA8C0,1);

            uint32_t dec=ticks_ms(get_system_ticks()-g_carga_t0);
            uint32_t kbps=dec>0?(uint32_t)((feito*1000ULL)/dec/1024ULL):0;
            l[0]='\0';
            s_copy(l,sizeof(l),"tempo ");
            { char t[16]; tempo_curto(dec,t,sizeof(t)); s_cat(l,sizeof(l),t); }
            s_cat(l,sizeof(l),"   ");
            num_cat(l,sizeof(l),(int)kbps);
            s_cat(l,sizeof(l)," KB/s");
            tw=(int)strlen(l)*8;
            sys_draw_string(cx-tw/2,by+76,l,0x60C0E0,1);

            l[0]='\0';
            s_copy(l,sizeof(l),"leituras ");
            num_cat(l,sizeof(l),(int)g_carga_blocos);
            tw=(int)strlen(l)*8;
            sys_draw_string(cx-tw/2,by+94,l,0x708090,1);
        } else {
            const char* sub="a preparar o ficheiro...";
            tw=(int)strlen(sub)*8;
            sys_draw_string(cx-tw/2,by+70,sub,0x708090,1);
        }

        /* nome do ficheiro, para contexto */
        {
            char nm[48];
            s_copy(nm,sizeof(nm),g_nome);
            if(strlen(g_nome)>36){ nm[33]='.';nm[34]='.';nm[35]='.';nm[36]='\0'; }
            tw=(int)strlen(nm)*8;
            sys_draw_string(cx-tw/2,VID_Y+VID_H+16,nm,0x607080,1);
        }

        Borda(GX-2,GY-2,GW+4,GH+4,0x506890);
        Borda(GX-1,GY-1,GW+2,GH+2,0x283848);
        return;      /* nada mais e desenhado durante a carga */
    }

    /* ==================================================================
       MODO NORMAL — interface completa
    ================================================================== */

    VP_Desenhar_Video();

    /* ---- LISTA ---- */
    sys_draw_string(LIST_X,LIST_Y-16,"FICHEIROS AVI",Cfg_Acento(),1);
    {
        char c[32]; c[0]='\0';
        num_cat(c,sizeof(c),g_n_fich);
        s_cat(c,sizeof(c)," encontrados");
        sys_draw_string(LIST_X+180,LIST_Y-16,c,COR_TEXTO_DIM,1);
    }
    Borda(LIST_X-2,LIST_Y-4,LIST_W+4,LIST_LINHAS*LIST_LH+8,COR_BORDA);

    if(g_n_fich==0){
        sys_draw_string(LIST_X+16,LIST_Y+20,"Nenhum ficheiro .avi aqui.",0x708090,1);
        sys_draw_string(LIST_X+16,LIST_Y+38,"ffmpeg -c:v mjpeg -c:a pcm_s16le saida.avi",0x506070,1);
    } else {
        for(int i=0;i<LIST_LINHAS;i++){
            int idx=g_topo+i;
            if(idx>=g_n_fich)break;
            int y=LIST_Y+i*LIST_LH;
            bool sel=(idx==g_sel);
            bool tocando=(sel&&g_estado!=EST_PARADO&&g_avi_ok&&
                          str_igual(g_nome,g_lista[idx].nome));

            if(sel){
                graphics_fill_rect(LIST_X,y-2,LIST_W,LIST_LH-2,0x182838);
                Borda(LIST_X,y-2,LIST_W,LIST_LH-2,Cfg_Acento());
            }

            uint32_t ic=tocando?Cfg_Destaque():0x506878;
            graphics_fill_rect(LIST_X+8,y+3,10,10,ic);
            graphics_fill_rect(LIST_X+10,y+5,6,6,0x0A0E18);

            char nm[VP_NOME_MAX+8];
            s_copy(nm,sizeof(nm),g_lista[idx].nome);
            sys_draw_string(LIST_X+26,y+2,nm,sel?0xFFFFFF:0x90A0B0,1);

            char kb[24]; kb[0]='\0';
            num_cat(kb,sizeof(kb),(int)(g_lista[idx].tamanho/1024));
            s_cat(kb,sizeof(kb)," KB");
            int tw=(int)strlen(kb)*8;
            sys_draw_string(LIST_X+LIST_W-tw-10,y+2,kb,COR_TEXTO_DIM,1);
        }
    }

    /* ---- TRANSPORTE ---- */
    {
        graphics_fill_rect(TRANS_X,TRANS_Y,TRANS_W,TRANS_H,0x0A1220);
        Borda(TRANS_X,TRANS_Y,TRANS_W,TRANS_H,COR_BORDA);

        int bx=TRANS_X+10,by=TRANS_Y+12;
        const char* lbl[]={"|<","<<",">","||",">>","[]"};
        for(int i=0;i<6;i++){
            int x=bx+i*38;
            bool act=(i==2&&g_estado==EST_TOCANDO)||(i==3&&g_estado==EST_PAUSA);
            bool fl=(g_btn_flash==i);
            uint32_t fundo=fl?Shade(Cfg_Acento(),20):act?Shade(Cfg_Acento(),-40):0x182430;
            graphics_fill_rect(x,by,32,20,fundo);
            Borda(x,by,32,20,(act||fl)?Cfg_Destaque():0x384858);
            sys_draw_string(x+8,by+6,lbl[i],(act||fl)?0xFFFFFF:0x8090A0,1);
        }

        {
            int vx=VELBX,vy=VELBY;
            bool fm=(g_btn_flash==100),fp=(g_btn_flash==101);
            graphics_fill_rect(vx,vy,VELBW,VELBH,fm?Shade(Cfg_Acento(),20):0x182430);
            Borda(vx,vy,VELBW,VELBH,fm?Cfg_Destaque():0x384858);
            sys_draw_string(vx+9,vy+4,"-",fm?0xFFFFFF:0x90A0B0,1);

            char vt[24]; vt[0]='\0';
            num_cat(vt,sizeof(vt),g_velocidade);
            s_cat(vt,sizeof(vt),"%");
            uint32_t vc=(g_velocidade==VEL_NORMAL)?COR_OK:COR_AVISO;
            int tw=(int)strlen(vt)*8;
            sys_draw_string(vx+VELBW+22-tw/2,vy+4,vt,vc,1);

            int p2=vx+VELBW+44;
            graphics_fill_rect(p2,vy,VELBW,VELBH,fp?Shade(Cfg_Acento(),20):0x182430);
            Borda(p2,vy,VELBW,VELBH,fp?Cfg_Destaque():0x384858);
            sys_draw_string(p2+9,vy+4,"+",fp?0xFFFFFF:0x90A0B0,1);
        }

        char t1[16],t2[16],tt[48];
        tempo_txt(VP_Pos_ms(),t1,sizeof(t1));
        tempo_txt(g_duracao_ms,t2,sizeof(t2));
        tt[0]='\0';
        s_copy(tt,sizeof(tt),t1);
        s_cat(tt,sizeof(tt)," / ");
        s_cat(tt,sizeof(tt),t2);
        sys_draw_string(TRANS_X+380,TRANS_Y+12,tt,COR_TEXTO,1);

        int px=TRANS_X+380,pw=TRANS_W-392;
        if(pw>40){
            graphics_fill_rect(px,TRANS_Y+28,pw,7,0x203040);
            if(g_duracao_ms>0){
                int w=(int)(((uint64_t)VP_Pos_ms()*(uint64_t)pw)/g_duracao_ms);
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
    graphics_fill_rect(PX,PY,PW,GH,COR_PAINEL);
    Borda(PX,PY,PW,GH,0x405070);

    int y=PY+10;
    char b[96];

    sys_draw_string(PX+12,y,"VID PLAYER",Cfg_Acento(),1); y+=13;
    sys_draw_string(PX+12,y,"LBF " CFG_VERSAO,COR_TEXTO_DIM,1);
    graphics_fill_rect(PX+PW-30,y-1,18,10,Cfg_Acento());
    Borda(PX+PW-31,y-2,20,12,0x506878);
    y+=20;

    /* ------------------------------------------------------------------
       MODO CARGA: painel minimo
       
       So estado, nome e progresso. As dezenas de linhas de diagnostico
       custam tempo de desenho que queremos dedicar a leitura.
    ------------------------------------------------------------------ */
    if(g_carga_ativa||g_ab_fase!=AB_IDLE){
        const char* en=(g_ab_fase!=AB_IDLE)?"A ABRIR":"CARREGANDO";
        sys_draw_string(PX+12,y,"ESTADO",0x8090A0,1);
        sys_draw_string(PX+80,y,en,COR_AVISO,1);
        y+=18;

        char nm[32];
        s_copy(nm,sizeof(nm),g_nome);
        if(strlen(g_nome)>20){ nm[17]='.';nm[18]='.';nm[19]='.';nm[20]='\0'; }
        sys_draw_string(PX+12,y,nm,0xFFFFFF,1); y+=16;

        if(g_avi_ok){
            b[0]='\0';
            num_cat(b,sizeof(b),(int)g_avi.largura);
            s_cat(b,sizeof(b),"x");
            num_cat(b,sizeof(b),(int)g_avi.altura);
            s_cat(b,sizeof(b),"  ");
            num_cat(b,sizeof(b),(int)(g_avi.fps_x100/100));
            s_cat(b,sizeof(b)," fps");
            sys_draw_string(PX+12,y,b,0x60C0E0,1); y+=14;

            b[0]='\0';
            num_cat(b,sizeof(b),(int)g_idx.n_video);
            s_cat(b,sizeof(b)," frames");
            sys_draw_string(PX+12,y,b,COR_TEXTO_DIM,1); y+=16;
        }

        if(g_carga_alvo>0){
            uint64_t feito=(uint64_t)g_vram_bytes+g_aram_bytes;
            b[0]='\0';
            num_cat(b,sizeof(b),(int)(feito/1024));
            s_cat(b,sizeof(b),"/");
            num_cat(b,sizeof(b),(int)(g_carga_alvo/1024));
            s_cat(b,sizeof(b)," KB");
            sys_draw_string(PX+12,y,b,COR_AVISO,1); y+=12;

            graphics_fill_rect(PX+12,y,PW-24,6,0x203040);
            int w=(int)((feito*(uint64_t)(PW-24))/g_carga_alvo);
            graphics_fill_rect(PX+12,y,w,6,COR_AVISO);
            y+=16;

            uint32_t dec=ticks_ms(get_system_ticks()-g_carga_t0);
            uint32_t kbps=dec>0?(uint32_t)((feito*1000ULL)/dec/1024ULL):0;
            b[0]='\0';
            num_cat(b,sizeof(b),(int)kbps);
            s_cat(b,sizeof(b)," KB/s");
            sys_draw_string(PX+12,y,b,0x60C0E0,1); y+=14;
        }

        sys_draw_string(PX+12,y+10,"ESC cancela",COR_TEXTO_DIM,1);
        return;
    }

    /* ==================================================================
       MODO NORMAL — painel completo (codigo existente continua aqui)
    ================================================================== */

    const char* en=g_estado==EST_TOCANDO?"A TOCAR":
                   g_estado==EST_PAUSA?"PAUSA":"PARADO";
    /* ... resto igual ao que ja tens ... */

                   g_carga_ativa?"CARREGANDO":
                   g_estado==EST_TOCANDO?"A TOCAR":
                   g_estado==EST_PAUSA?"PAUSA":"PARADO";
    uint32_t ec=(g_ab_fase!=AB_IDLE||g_carga_ativa)?COR_AVISO:
                g_estado==EST_TOCANDO?Cfg_Destaque():
                g_estado==EST_PAUSA?COR_AVISO:0x708090;
    sys_draw_string(PX+12,y,"ESTADO",0x8090A0,1);
    sys_draw_string(PX+80,y,en,ec,1);
    y+=16;

    if(g_avi_ok){
        char nm[32];
        s_copy(nm,sizeof(nm),g_nome);
        if(strlen(g_nome)>20){ nm[17]='.';nm[18]='.';nm[19]='.';nm[20]='\0'; }
        sys_draw_string(PX+12,y,nm,0xFFFFFF,1); y+=12;

        b[0]='\0';
        num_cat(b,sizeof(b),(int)g_avi.largura);
        s_cat(b,sizeof(b),"x");
        num_cat(b,sizeof(b),(int)g_avi.altura);
        s_cat(b,sizeof(b),"  ");
        num_cat(b,sizeof(b),(int)(g_avi.fps_x100/100));
        s_cat(b,sizeof(b)," fps");
        sys_draw_string(PX+12,y,b,0x60C0E0,1); y+=11;

        char fcc[8]; avi_fourcc_str(g_avi.video_fourcc,fcc);
        b[0]='\0'; s_copy(b,sizeof(b),"video "); s_cat(b,sizeof(b),fcc);
        sys_draw_string(PX+12,y,b,COR_OK,1); y+=11;

        if(g_avi.audio_ok){
            b[0]='\0';
            s_copy(b,sizeof(b),"audio ");
            num_cat(b,sizeof(b),(int)g_avi.audio_rate);
            s_cat(b,sizeof(b),"Hz ");
            num_cat(b,sizeof(b),g_avi.audio_bits);
            s_cat(b,sizeof(b),"b ");
            s_cat(b,sizeof(b),g_avi.audio_canais==1?"mono":"stereo");
            sys_draw_string(PX+12,y,b,g_avi.audio_pcm?COR_OK:COR_ERRO,1);
        } else sys_draw_string(PX+12,y,"audio ausente",COR_AVISO,1);
        y+=13;

        sys_draw_string(PX+12,y,"FRAMES",0x8090A0,1); y+=11;
        b[0]='\0';
        num_cat(b,sizeof(b),(int)g_frame_actual);
        s_cat(b,sizeof(b),"/");
        num_cat(b,sizeof(b),(int)g_idx.n_video);
        sys_draw_string(PX+12,y,b,COR_TEXTO,1); y+=10;

        graphics_fill_rect(PX+12,y,PW-24,4,0x203040);
        if(g_idx.n_video>0){
            int w=(int)(((uint64_t)g_frame_actual*(uint64_t)(PW-24))/g_idx.n_video);
            graphics_fill_rect(PX+12,y,w,4,Cfg_Acento());
        }
        y+=10;

        b[0]='\0'; s_copy(b,sizeof(b),"ok ");
        num_cat(b,sizeof(b),(int)g_frames_desenhados);
        s_cat(b,sizeof(b),"  salt ");
        num_cat(b,sizeof(b),(int)g_frames_saltados);
        sys_draw_string(PX+12,y,b,COR_TEXTO_DIM,1); y+=10;

        if(g_jpeg_falhas>0){
            b[0]='\0'; s_copy(b,sizeof(b),"FALHAS ");
            num_cat(b,sizeof(b),(int)g_jpeg_falhas);
            sys_draw_string(PX+12,y,b,COR_ERRO,1); y+=10;
            sys_draw_string(PX+12,y,jpeg_erro_str(g_jpeg_ultimo_erro),COR_ERRO,1);
            y+=10;
        } else y+=4;
    } else {
        sys_draw_string(PX+12,y,"(sem video)",0x506070,1); y+=14;
    }

    sys_draw_string(PX+12,y,"VELOCIDADE",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),g_velocidade); s_cat(b,sizeof(b),"%");
    sys_draw_string(PX+100,y,b,g_velocidade==VEL_NORMAL?COR_OK:COR_AVISO,1);
    y+=11;
    {
        int pw=PW-24;
        graphics_fill_rect(PX+12,y,pw,4,0x203040);
        int pos=(g_velocidade-VEL_MIN)*pw/(VEL_MAX-VEL_MIN);
        graphics_fill_rect(PX+12,y,pos,4,g_velocidade==VEL_NORMAL?COR_OK:COR_AVISO);
        int m100=(VEL_NORMAL-VEL_MIN)*pw/(VEL_MAX-VEL_MIN);
        graphics_fill_rect(PX+12+m100,y-1,1,6,COR_TEXTO_DIM);
    }
    y+=12;

    sys_draw_string(PX+12,y,"CARGA",0x8090A0,1); y+=11;
    if(g_carga_alvo>0){
        uint64_t feito=(uint64_t)g_vram_bytes+g_aram_bytes;
        b[0]='\0';
        num_cat(b,sizeof(b),(int)(feito/1024));
        s_cat(b,sizeof(b),"/");
        num_cat(b,sizeof(b),(int)(g_carga_alvo/1024));
        s_cat(b,sizeof(b)," KB");
        sys_draw_string(PX+12,y,b,g_carga_ativa?COR_AVISO:COR_OK,1); y+=10;

        graphics_fill_rect(PX+12,y,PW-24,4,0x203040);
        int w=(int)((feito*(uint64_t)(PW-24))/g_carga_alvo);
        graphics_fill_rect(PX+12,y,w,4,g_carga_ativa?COR_AVISO:COR_OK);
        y+=9;

        if(g_res_valido){
            b[0]='\0'; s_copy(b,sizeof(b),"tempo ");
            { char t[16]; tempo_curto(g_res_ms,t,sizeof(t)); s_cat(b,sizeof(b),t); }
            s_cat(b,sizeof(b),"  ");
            num_cat(b,sizeof(b),(int)g_res_kbps);
            s_cat(b,sizeof(b)," KB/s");
            sys_draw_string(PX+12,y,b,COR_OK,1); y+=10;
        }
    } else {
        sys_draw_string(PX+12,y,"(sem carga)",0x506070,1); y+=10;
    }
    y+=3;

    sys_draw_string(PX+12,y,"VOLUME",0x8090A0,1);
    b[0]='\0'; num_cat(b,sizeof(b),Cfg.volume); s_cat(b,sizeof(b),"%");
    sys_draw_string(PX+100,y,g_mudo?"MUDO":b,g_mudo?COR_ERRO:0xFFFFFF,1);
    y+=11;
    graphics_fill_rect(PX+12,y,PW-24,4,0x203040);
    graphics_fill_rect(PX+12,y,(PW-24)*Cfg.volume/100,4,g_mudo?0x604040:Cfg_Acento());
    y+=12;

    sys_draw_string(PX+12,y,"DIAGNOSTICO",0x8090A0,1); y+=10;
    b[0]='\0'; s_copy(b,sizeof(b),"PIT ");
    num_cat(b,sizeof(b),g_hz); s_cat(b,sizeof(b),"Hz");
    sys_draw_string(PX+12,y,b,COR_TEXTO_DIM,1); y+=10;

    b[0]='\0'; s_copy(b,sizeof(b),"decode ");
    num_cat(b,sizeof(b),(int)g_decode_ultimo_us);
    s_cat(b,sizeof(b),"us");
    sys_draw_string(PX+12,y,b,COR_TEXTO_DIM,1); y+=10;

    b[0]='\0'; s_copy(b,sizeof(b),"draw ");
    num_cat(b,sizeof(b),(int)g_blit_ultimo_us);
    s_cat(b,sizeof(b),"us");
    sys_draw_string(PX+12,y,b,COR_TEXTO_DIM,1); y+=10;

    b[0]='\0'; s_copy(b,sizeof(b),"runs/linha ");
    num_cat(b,sizeof(b),(int)g_runs_medio);
    sys_draw_string(PX+12,y,b,COR_TEXTO_DIM,1); y+=10;

    if(g_ring_pedidos>0){
        uint32_t taxa=(uint32_t)((g_ring_aceites*100ULL)/g_ring_pedidos);
        b[0]='\0'; s_copy(b,sizeof(b),"ring ");
        num_cat(b,sizeof(b),(int)taxa); s_cat(b,sizeof(b),"%");
        sys_draw_string(PX+12,y,b,taxa<90?COR_AVISO:COR_TEXTO_DIM,1); y+=10;
    }

    if(g_sid>=0)sys_draw_string(PX+12,y,"HDA activo",COR_OK,1);
    else sys_draw_string(PX+12,y,"stream fechado",0x706060,1);
    y+=13;

    sys_draw_string(PX+12,y,"CONTROLOS",0x8090A0,1); y+=10;
    sys_draw_string(PX+12,y,"ESP   tocar/pausa",COR_TEXTO_DIM,1); y+=9;
    sys_draw_string(PX+12,y,"[ ]   velocidade",0xE0C060,1); y+=9;
    sys_draw_string(PX+12,y,"kp+/- vol  M mute",COR_TEXTO_DIM,1); y+=9;
    sys_draw_string(PX+12,y,"I     info overlay",COR_TEXTO_DIM,1); y+=9;
    sys_draw_string(PX+12,y,"S     parar  R lista",COR_TEXTO_DIM,1); y+=9;
    sys_draw_string(PX+12,y,"setas nav/+-10s",COR_TEXTO_DIM,1); y+=9;
    sys_draw_string(PX+12,y,"ESC   sair",COR_TEXTO_DIM,1);
}

static void Render_Tudo(void){
    Render_Cenario();
    Render_Painel();
}

/* ---------------------------------------------------------------------------
   FLUSH — ordem do guia do SDK
   
   1. gui_draw_form      prepara
   2. gui_render_form    fundo completo + controlos (APAGA o anterior)
   3. Render_Tudo        desenho proprio por cima, no ram_buffer
   4. flip
   
   Nada e pintado entre 1 e 2.
--------------------------------------------------------------------------- */
static void Flush(void){
    if(my_app_slot<0||!MyApp.MainWindow)return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);
    Render_Tudo();
    OS_IPC_FlipBuffers(my_app_slot,WIN_W,WIN_H);
}

/* ============================================================================
   [16] MAIN
============================================================================ */

int main(int argc,char** argv){
    (void)argc;(void)argv;

    graphics_init_app(WIN_W,WIN_H);
    wm_init();

    my_app_slot=OS_IPC_RegisterApp(APP_TITLE,WIN_W,WIN_H);
    if(my_app_slot==-1)return -1;

    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp,my_app_slot,APP_TITLE,WIN_W,WIN_H);
    if(MyApp.MainWindow)gui_set_prop(MyApp.MainWindow,PROP_COLOR,COR_FUNDO);

    Detectar_Hz();
    for(int i=0;i<AC_TOTAL;i++)g_acao_t[i]=0;
    g_clique_t=0;

    Cfg_Carregar();
    VP_Recarregar_Lista();
    Flush();

    bool ultimo_foco=false;
    uint64_t kb_ant=0;
    static int mouse_down=0,click_quiet=3;
    static int ultimo_x=0,ultimo_y=0;

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active==0){ VP_Fechar(); break; }

        bool focado=(IPC_CONTROL->active_focus_slot==my_app_slot);
        if(focado!=ultimo_foco){
            ultimo_foco=focado;
            if(MyApp.MainWindow)((TForm*)MyApp.MainWindow)->ActiveFocus=focado;
            if(!focado)kb_ant=0;
        }

        uint64_t kb=0;
        if(focado)kb=sys_key_state();

        int ocupado=(g_carga_ativa||g_ab_fase!=AB_IDLE);

        /* ---------------- TECLADO ---------------- */
        if(focado){
            if(!ocupado){
                if(kb_press(kb,kb_ant,KB_UP)){
                    if(g_sel>0){g_sel--;if(g_sel<g_topo)g_topo=g_sel;}
                }
                if(kb_press(kb,kb_ant,KB_DOWN)){
                    if(g_sel<g_n_fich-1){
                        g_sel++;
                        if(g_sel>=g_topo+LIST_LINHAS)g_topo=g_sel-LIST_LINHAS+1;
                    }
                }
                if(kb_press(kb,kb_ant,KB_LEFT)){
                    if(acao_pronta(AC_REW))VP_Saltar(-10);
                }
                if(kb_press(kb,kb_ant,KB_RIGHT)){
                    if(acao_pronta(AC_FWD))VP_Saltar(+10);
                }
                if(kb_press(kb,kb_ant,KB_SPACE)||kb_press(kb,kb_ant,KB_ENTER)){
                    if(acao_pronta(AC_PLAY))VP_Toggle();
                }
                if(kb_press(kb,kb_ant,KB_N)){
                    if(acao_pronta(AC_PROX))VP_Proxima(1);
                }
                if(kb_press(kb,kb_ant,KB_P)){
                    if(acao_pronta(AC_ANT))VP_Proxima(-1);
                }
                if(kb_press(kb,kb_ant,KB_R))VP_Recarregar_Lista();
                if(kb_press(kb,kb_ant,KB_KP_PLUS))VP_Volume(+5);
                if(kb_press(kb,kb_ant,KB_KP_MINUS))VP_Volume(-5);
                if(kb_press(kb,kb_ant,KB_M)){
                    g_mudo=!g_mudo;
                    sys_audio_set_volume((uint8_t)Cfg.volume,g_mudo?true:false);
                    Msg(g_mudo?"Silenciado":"Som ligado");
                }
                if(kb_press(kb,kb_ant,KB_I)){
                    Cfg.mostrar_info=!Cfg.mostrar_info;
                    Msg(Cfg.mostrar_info?"Info ligada":"Info desligada");
                }
#ifdef KB_LBRACKET
                if(kb_press(kb,kb_ant,KB_LBRACKET)){
                    if(acao_pronta(AC_VEL_MENOS))VP_Velocidade(-VEL_PASSO);
                }
#endif
#ifdef KB_RBRACKET
                if(kb_press(kb,kb_ant,KB_RBRACKET)){
                    if(acao_pronta(AC_VEL_MAIS))VP_Velocidade(+VEL_PASSO);
                }
#endif
#ifdef KB_BACKSLASH
                if(kb_press(kb,kb_ant,KB_BACKSLASH)){
                    if(acao_pronta(AC_VEL_RESET))VP_Vel_Reset();
                }
#endif
            }

            if(kb_press(kb,kb_ant,KB_S)){
                if(acao_pronta(AC_STOP))VP_Stop_Completo();
            }
            if(kb_press(kb,kb_ant,KB_ESC)||kb_press(kb,kb_ant,KB_F1)){
                if(ocupado){
                    g_carga_ativa=0;
                    g_ab_fase=AB_IDLE;
                    Msg("Cancelado");
                } else { VP_Fechar(); break; }
            }
            kb_ant=kb;
        }

        /* ---------------- RATO ---------------- */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event==1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event=0;
            click_quiet=0;

            int rx=IPC_WINDOW_LIST[my_app_slot].local_click_x;
            int ry=IPC_WINDOW_LIST[my_app_slot].local_click_y;
            ultimo_x=rx;ultimo_y=ry;mouse_down=1;

            if(focado&&!ocupado&&clique_aceite(rx,ry)){
                /* velocidade */
                if(ry>=VELBY&&ry<VELBY+VELBH){
                    if(rx>=VELBX&&rx<VELBX+VELBW){
                        btn_flash(100);
                        if(acao_pronta(AC_VEL_MENOS))VP_Velocidade(-VEL_PASSO);
                    }
                    else if(rx>=VELBX+VELBW+44&&rx<VELBX+VELBW+44+VELBW){
                        btn_flash(101);
                        if(acao_pronta(AC_VEL_MAIS))VP_Velocidade(+VEL_PASSO);
                    }
                    else if(rx>=VELBX+VELBW&&rx<VELBX+VELBW+44){
                        if(acao_pronta(AC_VEL_RESET))VP_Vel_Reset();
                    }
                }
                /* lista */
                else if(rx>=LIST_X&&rx<LIST_X+LIST_W&&
                        ry>=LIST_Y&&ry<LIST_Y+LIST_LINHAS*LIST_LH){
                    int i=(ry-LIST_Y)/LIST_LH;
                    int idx=g_topo+i;
                    if(idx>=0&&idx<g_n_fich){
                        if(idx==g_sel){
                            if(acao_pronta(AC_PLAY))VP_Toggle();
                        } else {
                            g_sel=idx;
                            if(Cfg.autoplay){
                                if(acao_pronta(AC_PLAY))VP_Iniciar(g_lista[g_sel].nome);
                            }
                        }
                    }
                }
                /* transporte */
                else if(ry>=TRANS_Y+10&&ry<TRANS_Y+34&&
                        rx>=TRANS_X+10&&rx<TRANS_X+10+6*38){
                    int b=(rx-(TRANS_X+10))/38;
                    if(b>=0&&b<6){
                        btn_flash(b);
                        switch(b){
                            case 0:if(acao_pronta(AC_ANT))VP_Proxima(-1);break;
                            case 1:if(acao_pronta(AC_REW))VP_Saltar(-10);break;
                            case 2:if(acao_pronta(AC_PLAY))VP_Tocar();break;
                            case 3:if(acao_pronta(AC_PAUSA))VP_Pausar();break;
                            case 4:if(acao_pronta(AC_FWD))VP_Saltar(+10);break;
                            case 5:if(acao_pronta(AC_STOP))VP_Stop_Completo();break;
                        }
                    }
                }
                /* seek pela barra */
                else if(ry>=TRANS_Y+26&&ry<TRANS_Y+38&&
                        rx>=TRANS_X+380&&g_duracao_ms>0){
                    int pw=TRANS_W-392;
                    if(pw>40&&acao_pronta(AC_SEEK)){
                        int rel=rx-(TRANS_X+380);
                        if(rel<0)rel=0;
                        if(rel>pw)rel=pw;
                        VP_Seek_ms((uint32_t)(((uint64_t)rel*g_duracao_ms)/pw));
                        Msg("Posicionado");
                    }
                }

                events_process_mouse(rx,ry,1,0);
                GUI_ProcessMouseClick(&MyApp,rx,ry);
            }
        } else {
            if(click_quiet<3)click_quiet++;
        }

        if(click_quiet>=3&&mouse_down){
            events_process_mouse(ultimo_x,ultimo_y,0,0);
            GUI_MouseRelease(&MyApp);
            mouse_down=0;
        }

        VP_Update();
        Flush();
        sys_sleep(ocupado?1:(focado?16:32));
    }

    sys_exit();
    return 0;
}
