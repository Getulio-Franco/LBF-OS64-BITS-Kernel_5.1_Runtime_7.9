/* ============================================================================
   SMPCALC v1.0 - LBF-OS64BITS
   Nativo Ring 3 - sem libc

   Medidor de carga por nucleo: corre um calculo fixo e mostra o tempo
   em M ciclos (RDTSC). O MESMO binario com dois nomes:
     BSPCALC.ELF  corre no CPU 0 (o kernel cria no BSP)
     SMPCALC.ELF  nome comeca por "smp": o kernel manda para um AP

   A medicao usa RDTSC directamente, sem syscall dentro da medicao.
============================================================================ */
#include "sdk/libgui.h"
#include "../system/graphics.h"
#include "../gui/wm.h"
#include "../system/string.h"
#include "../system/liblib.h"
#include "components/TOS_IPC.h"

void gui_draw_form(TForm* form);
void gui_render_form(TForm* form);
extern void events_process_mouse(int x, int y, int pressed, int button);

/* ============================================================================
   [1] CONFIGURACAO
============================================================================ */
#define APP_TITLE  "SMP Calc"
#define WIN_W      440
#define WIN_H      280
#define ITERACOES  20000000u

int my_app_slot = -1;
TGUIEnvironment MyApp;

/* ============================================================================
   [2] MEDICAO
============================================================================ */
static uint64_t tsc(void){
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

/* calculo puro: sem memoria partilhada, sem syscalls, sem video */
static uint32_t calcular(void){
    uint32_t x = 1u;
    for(uint32_t i = 0; i < ITERACOES; i++){
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    }
    return x;
}

/* ============================================================================
   [3] DESENHO
============================================================================ */
static void texto(int x, int y, const char* s, uint32_t cor){
    while(*s){ sys_draw_char(x, y, *s++, cor, 1); x += 9; }
}

static void linha_num(int y, const char* rotulo, uint64_t v){
    char b[24];
    int i = 23;
    b[i] = '\0';
    if(v == 0){ b[--i] = '0'; }
    else { do { b[--i] = (char)('0' + v % 10); v /= 10; } while(v); }
    texto(20,  y, rotulo, 0x00000000);
    texto(250, y, &b[i],  0x00408040);
}

static void Desenhar_Conteudo(uint64_t voltas, uint64_t ultimo,
                              uint64_t melhor, uint64_t media){
    if(my_app_slot < 0 || !MyApp.MainWindow) return;
    gui_draw_form((TForm*)MyApp.MainWindow);
    gui_render_form((TForm*)MyApp.MainWindow);

    texto(20, 32, APP_TITLE " - medidor de carga", 0x00202060);
    linha_num( 60, "Voltas:",            voltas);
    linha_num( 90, "Ultima (M ciclos):", ultimo);
    linha_num(120, "Melhor (M ciclos):", melhor);
    linha_num(150, "Media  (M ciclos):", media);
    texto(20, 185, "BSPCALC=CPU0  SMPCALC=AP", 0x00606060);

    OS_IPC_FlipBuffers(my_app_slot, WIN_W, WIN_H);
}

static void Tratar_Fechamento_Software(void){
    if(my_app_slot < 0) return;
    if(MyApp.MainWindow) gui_set_prop(MyApp.MainWindow, PROP_VISIBLE, 0);
    uint32_t* b0 = (uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_0;
    uint32_t* b1 = (uint32_t*)(uintptr_t)IPC_WINDOW_LIST[my_app_slot].buffer_ptr_1;
    if(b0) memset(b0, 0, WIN_W * WIN_H * 4);
    if(b1) memset(b1, 0, WIN_W * WIN_H * 4);
    IPC_WINDOW_LIST[my_app_slot].is_active = 0;
    sys_sleep(50);
}

/* ============================================================================
   [4] MAIN
============================================================================ */
int main(int argc, char* argv[]){
    (void)argc; (void)argv;

    graphics_init_app(WIN_W, WIN_H);
    wm_init();
    my_app_slot = OS_IPC_RegisterApp(APP_TITLE, WIN_W, WIN_H);
    if(my_app_slot == -1) return -1;
    graphics_set_slot(my_app_slot);
    GUI_InitApplication(&MyApp, my_app_slot, APP_TITLE, WIN_W, WIN_H);

    if(MyApp.MainWindow)
        gui_set_prop(MyApp.MainWindow, PROP_COLOR, 0xC0C0C0);

    uint64_t voltas = 0, ultimo = 0, melhor = 0, soma = 0;
    int premido = 0;

    while(1){
        if(IPC_WINDOW_LIST[my_app_slot].is_active == 0){
            Tratar_Fechamento_Software();
            break;
        }

        /* --- medicao: so' RDTSC e calculo, nada mais --- */
        uint64_t t0 = tsc();
        volatile uint32_t r = calcular();
        uint64_t t1 = tsc();
        (void)r;
        ultimo = (t1 - t0) / 1000000;

        voltas++;
        soma += ultimo;
        if(melhor == 0 || ultimo < melhor) melhor = ultimo;

        /* --- clique: botao de fechar da janela --- */
        if(IPC_WINDOW_LIST[my_app_slot].has_click_event == 1){
            IPC_WINDOW_LIST[my_app_slot].has_click_event = 0;
            int rx = IPC_WINDOW_LIST[my_app_slot].local_click_x;
            int ry = IPC_WINDOW_LIST[my_app_slot].local_click_y;
            events_process_mouse(rx, ry, 1, 0);
            premido = 1;
            GUI_ProcessMouseClick(&MyApp, rx, ry);
        }else if(premido){
            events_process_mouse(0, 0, 0, 0);
            premido = 0;
        }

        Desenhar_Conteudo(voltas, ultimo, melhor,
                          voltas ? soma / voltas : 0);

        sys_sleep(16);
    }

    sys_exit();
    return 0;
}
