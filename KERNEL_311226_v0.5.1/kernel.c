/**
 * ============================================================================
 * KERNEL MAIN — PONTO DE ENTRADA DO SISTEMA OPERACIONAL
 * LBF-OS64  |  Kernel 4.9 (OPTIMIZED BOOT)
 * ============================================================================
 *
 * ESTRATÉGIA DE BOOT VISUAL:
 * 1. Fases 1-5 (CPU/Mem/Video/PCI): Silenciosas. Apenas boot_mark no canto.
 *    São tão rápidas que desenhar gastaria mais tempo que o trabalho.
 * 
 * 2. Fase 6 (SATA): O ÚNICO PONTO DE FEEDBACK VISUAL.
 *    Aqui o sistema desenha a tela de progresso bonita.
 *    Motivo: A deteção de disco é o passo mais lento e crítico.
 *    Se travar aqui, o utilizador vê onde foi. Se passar, vê "Sucesso".
 * 
 * 3. Fases 7-11 (FS/USB/Audio/Rede/Tarefas): Silenciosas em background.
 *    A tela permanece congelada na imagem da Fase 6 ("54% - Discos SATA").
 *    Isto evita flickering e múltiplas atualizações de vídeo desnecessárias.
 *    O kernel termina o trabalho "invisível" e entrega o desktop pronto.
 *
 * ---------------------------------------------------------------------------
 * [FIX 4.6] CORREÇÕES TÉCNICAS MANTIDAS
 * ---------------------------------------------------------------------------
 * 1. Loop de repouso sem revalidação constante HDA.
 * 2. Servidor de áudio publicado só depois do RUN confirmado.
 * 3. Memtest cobre região AHCI (0x02000000).
 * 4. Estado correcto quando HDA falha (distinção falha vs ausente).
 * 5. Aviso explícito no memtest_rw sobre destruição de dados.
 * ============================================================================
 */

/* --- Sistema e Memoria --- */
#include "mem/gdt.h"
#include "mem/pmm.h"
#include "mem/vmm.h"
#include "mem/heap.h"
#include "mem/e820.h"

/* --- Hardware e Arquitectura --- */
#include "drivers/idt.h"
#include "drivers/timer.h"
#include "drivers/keyboard.h"
#include "drivers/syscall.h"
#include "drivers/hw/ps2.h"
#include "drivers/pci/barramento_pci.h"
#include "drivers/kernel_try.h"

/* --- Video e Interface --- */
#include "drivers/video.h"
#include "drivers/desktop.h"
#include "drivers/mouse.h"
#include "drivers/double_buffering.h"
#include "drivers/bga.h"

/* --- Processos e Apps --- */
#include "drivers/proc.h"
#include "drivers/apps.h"
#include "drivers/shell/shell.h"
#include "include/elf.h"

/* --- Armazenamento e Filesystem --- */
#include "drivers/vfs.h"
#include "fs/fat32.h"
#include "util/string.h"
#include "drivers/hw/disk.h"
#include "drivers/hw/ahci_pci.h"
#include "drivers/hw/ahci_vmm.h"
#include "drivers/hw/ahci_reset.h"
#include "drivers/hw/ahci_mem.h"
#include "drivers/hw/ahci_cmd.h"
#include "drivers/hw/ahci_hal.h"
#include "drivers/pd/storage.h"
#include "drivers/pd/ehci_pci.h"
#include "drivers/pd/ehci_core.h"
#include "drivers/pd/ehci_storage.h"

/* --- Audio e Rede --- */
#include "drivers/audio/ac97_pci.h"
#include "drivers/audio/hda_pci.h"
#include "drivers/audio/hda_corb_rirb.h"
#include "drivers/audio/hda_codec.h"
#include "drivers/audio/hda_dma.h"
#include "drivers/audio/audio_server.h"
#include "drivers/net/net_driver_e1000.h"
#include "drivers/net/net_pci.h"
#include "version.h"
#include "drivers/smp.h"
#include "drivers/apic.h"
#include "drivers/smp_work.h"

#define SMP_SCHED_AP   1

/* ============================================================================
   [0] INTERRUPTORES DE DIAGNOSTICO
============================================================================ */
#define BOOT_MEMTEST   1
#define HDA_VERBOSE    0

/* ============================================================================
   [1] GLOBAIS
============================================================================ */
__attribute__((aligned(16))) uint8_t kernel_stack[16384];
uint64_t stack_top = (uint64_t)&kernel_stack[16384];

uint8_t boot_sector[512];
__attribute__((aligned(4096))) static uint8_t teste_mbr_buffer[512];

extern volatile int vga_ring0_enabled;
extern void db_swap_buffers(void);
extern void desktop_update(void);

extern int  fat32_mount(uint8_t dev_id);
extern void fat32_test_early_write(void);

/* ============================================================================
   [2] AUDIO
============================================================================ */
static hda_hardware_context_t hw;
static hda_corb_rirb_t        ring;
static hda_codec_t            codec;
static audio_server_t         audio_server;

audio_server_t* g_audio_server = NULL;
ac97_hardware_context_t ac97_ctx;

/* ============================================================================
   [3] ADAPTADOR AHCI -> STORAGE
============================================================================ */
#define SATA_DEV_LOGICO   0

static int sata_stor_read(uint32_t lba, uint32_t count, void* buffer) {
    int rc = ahci_hal_ler(SATA_DEV_LOGICO, (uint64_t)lba, count, buffer);
    return (rc == 0) ? 1 : 0;
}

static int sata_stor_write(uint32_t lba, uint32_t count, const void* buffer) {
    int rc = ahci_hal_escrever(SATA_DEV_LOGICO, (uint64_t)lba, count, buffer);
    return (rc == 0) ? 1 : 0;
}

/* ============================================================================
   [4] MARCADOR DE PROGRESSO NO CANTO (DEBUG FISICO)
   Sempre ativo, mesmo sem splash screen. Útil se o kernel morrer cedo.
============================================================================ */
#define VGA_MEM     ((volatile uint16_t*)0xB8000)
#define VGA_COLS    80

static void boot_mark(char c, uint8_t attr) {
    VGA_MEM[78] = (uint16_t)((attr << 8) | '|');
    VGA_MEM[79] = (uint16_t)((attr << 8) | (uint8_t)c);
}

/* ============================================================================
   [5] SPLASH DE ARRANQUE (APENAS PARA FASE 6)
============================================================================ */
#define BOOT_N_FASES   11

typedef struct {
    const char* nome;
    uint64_t    tsc_ini;
    uint64_t    tsc_fim;
    int         estado;      /* 0 pendente, 1 ok, 2 falhou, 3 ausente */
} boot_fase_t;

static boot_fase_t g_boot[BOOT_N_FASES] = {
    { "Arquitectura da CPU",        0,0,0 },
    { "Memoria fisica e paginacao", 0,0,0 },
    { "Heap do kernel",             0,0,0 },
    { "Video e interface",          0,0,0 },
    { "Barramentos PCI e PS2",      0,0,0 },
    { "Discos SATA",                0,0,0 }, /* <-- O HEROI */
    { "Sistema de arquivos",        0,0,0 },
    { "Discos USB",                 0,0,0 },
    { "Audio",                      0,0,0 },
    { "Rede",                       0,0,0 },
    { "Tarefas do sistema",         0,0,0 }
};

static uint64_t g_boot_tsc0 = 0;
static int      g_boot_video_pronto = 0;

static inline uint64_t boot_tsc(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

/* --- helpers locais --- */

static volatile int g_smp_sched_ready = 0;

static uint64_t apic_sched_tick_hook(uint64_t rsp) {
#if SMP_SCHED_AP
    if (!g_smp_sched_ready) {
        return rsp;
    }
    int cpu = smp_cpu_index();
    int bsp = apic_bsp_index();
    if (bsp < 0) bsp = 0;

    if (cpu >= 0 && cpu != bsp && head != NULL) {
        return schedule(rsp);
    }
#endif
    return rsp;
}
static void bs_num(char* d, int cap, uint64_t v) {
    char t[24]; int n = 0;
    if (cap < 2) return;
    if (v == 0) { d[0]='0'; d[1]='\0'; return; }
    while (v > 0 && n < 23) { t[n++] = (char)('0' + (v % 10)); v /= 10; }
    int i = 0;
    while (n > 0 && i < cap-1) d[i++] = t[--n];
    d[i] = '\0';
}


static void bs_hex(char* d, int cap, uint64_t v) {
    static const char hx[] = "0123456789ABCDEF";
    if (cap < 3) return;
    d[0] = '0'; d[1] = 'x';
    int i = 2;
    for (int k = 7; k >= 0 && i < cap-1; k--)
        d[i++] = hx[(v >> (k*4)) & 0xF];
    d[i] = '\0';
}

static int bs_strlen(const char* s) { int i=0; while(s&&s[i])i++; return i; }

/* ---------------------------------------------------------------------------
   5.1 VGA TEXTO — Fallback se o modo gráfico falhar
--------------------------------------------------------------------------- */
static void vga_linha(int linha, const char* txt, uint8_t attr) {
    if (linha < 0 || linha > 24) return;
    volatile uint16_t* p = VGA_MEM + linha * VGA_COLS;
    int c = 0;
    for (; c < VGA_COLS; c++) p[c] = (uint16_t)((attr << 8) | ' ');
    c = 0;
    while (txt[c] && c < VGA_COLS - 1) {
        p[c] = (uint16_t)((attr << 8) | (uint8_t)txt[c]);
        c++;
    }
}

static void splash_texto(int fase, const char* extra) {
    char l[80];
    int i = 0;

    vga_linha(22, "LBF-OS 64  |  Kernel 5.0  |  a iniciar o sistema", 0x1F);

    {
        char n[16];
        const char* pre = "  [";
        while (*pre && i<78) l[i++] = *pre++;
        bs_num(n,sizeof(n),(uint64_t)fase);
        for (int k=0; n[k] && i<78; k++) l[i++]=n[k];
        if (i<78) l[i++]='/';
        bs_num(n,sizeof(n),BOOT_N_FASES);
        for (int k=0; n[k] && i<78; k++) l[i++]=n[k];
        if (i<78) l[i++]=']';
        if (i<78) l[i++]=' ';
        const char* nm = g_boot[fase-1].nome;
        while (*nm && i<78) l[i++] = *nm++;
        if (extra && *extra) {
            if (i<78) l[i++]=' ';
            if (i<78) l[i++]='-';
            if (i<78) l[i++]=' ';
            while (*extra && i<78) l[i++] = *extra++;
        }
        l[i]='\0';
    }
    vga_linha(23, l, 0x1E);

    {
        int feitos = (fase * 60) / BOOT_N_FASES;
        char b[80];
        int k = 0;
        b[k++]=' '; b[k++]=' '; b[k++]='[';
        for (int j=0;j<60;j++) b[k++] = (j<feitos) ? '#' : '.';
        b[k++]=']'; b[k++]=' ';
        char n[16];
        bs_num(n,sizeof(n),(uint64_t)(fase*100/BOOT_N_FASES));
        for (int j=0;n[j]&&k<78;j++) b[k++]=n[j];
        if (k<78) b[k++]='%';
        b[k]='\0';
        vga_linha(24, b, 0x1B);
    }
}

/* ---------------------------------------------------------------------------
   5.2 GRAFICO — A TELA BONITA
--------------------------------------------------------------------------- */
static void bs_ret(int x,int y,int w,int h,uint32_t c){
    if(w>0&&h>0) draw_rect(x,y,w,h,c);
}
static void bs_borda(int x,int y,int w,int h,uint32_t c){
    bs_ret(x,y,w,1,c); bs_ret(x,y+h-1,w,1,c);
    bs_ret(x,y,1,h,c); bs_ret(x+w-1,y,1,h,c);
}
static void bs_centro(int cx,int y,const char* s,uint32_t c,int sc){
    draw_string(cx - bs_strlen(s)*8*sc/2, y, (char*)s, c, sc);
}
static uint32_t bs_mix(uint32_t a,uint32_t b,int pct){
    int ar=(a>>16)&0xFF, ag=(a>>8)&0xFF, ab=a&0xFF;
    int br=(b>>16)&0xFF, bg=(b>>8)&0xFF, bb=b&0xFF;
    int r=ar+(br-ar)*pct/100;
    int g=ag+(bg-ag)*pct/100;
    int l=ab+(bb-ab)*pct/100;
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)l;
}

static void splash_grafico(int fase, const char* extra) {
    int sw = video_get_width();
    int sh = video_get_height();

    if (!ram_buffer || sw < 640 || sh < 400) return;
    if (fase < 1 || fase > BOOT_N_FASES) return;

    int bw = 600, bh = 210;
    if (bw > sw - 40) bw = sw - 40;
    if (bh > sh - 40) bh = sh - 40;

    int bx = (sw - bw)/2;
    int by = (sh - bh)/2;
    int cx = bx + bw/2;

    /* Fundo da caixa */
    bs_ret(bx+5,by+5,bw,bh,0x05080C);

    /* Gradiente de fundo */
    for (int i=0;i<8;i++){
        int fh = bh/8;
        int fy = by + i*fh;
        if (i==7) fh = bh - 7*(bh/8);
        bs_ret(bx,fy,bw,fh, bs_mix(0x16233C,0x0A1220,i*100/7));
    }
    
    /* Molduras */
    bs_borda(bx,by,bw,bh,0x4080D0);
    bs_borda(bx+2,by+2,bw-4,bh-4,0x1C3050);
    bs_ret(bx+3,by+3,bw-6,4,0xFF9030); /* Topo laranja */

    int y = by + 20;

    /* Titulos */
    bs_centro(cx,y,"LBF-OS 64",0xFF9030,3);   y += 34;
    bs_centro(cx,y,"KERNEL 5.0",0x607890,1);  y += 22;

    /* Texto da fase actual */
    {
        char l[96]; int i=0;
        const char* nm = g_boot[fase-1].nome;
        while (*nm && i<94) l[i++]=*nm++;
        if (extra && *extra) {
            if(i<94) l[i++]=' ';
            if(i<94) l[i++]='-';
            if(i<94) l[i++]=' ';
            while (*extra && i<94) l[i++]=*extra++;
        }
        l[i]='\0';
        bs_centro(cx,y,l,0xFFFFFF,1);
    }
    y += 20;

    /* Barra de Progresso */
    int px = bx+34, pw = bw-68, ph = 16;
    bs_ret(px,y,pw,ph,0x18242F); /* Fundo da barra */
    bs_borda(px,y,pw,ph,0x405878);

    /* Lógica Visual da Barra:
       - Fases 1-6: Progresso real (0% a 54%).
       - Fases 7-11: Salto visual para 95%-100% ("Carregando Interface").
       Isto evita flickering nas fases rápidas de RAM/USB/Audio. */
    int pct_visual = (fase * 100) / BOOT_N_FASES;
    if (fase > 6) {
        /* Após o SATA, simulamos um carregamento rápido da UI */
        /* Fase 7=85%, 8=90%, 9=95%, 10=98%, 11=100% */
        pct_visual = 85 + (fase - 7) * 4; 
        if (pct_visual > 100) pct_visual = 100;
    }
    
    int wf = ((pw-2) * pct_visual) / 100;
    if (wf > 0) {
        bs_ret(px+1,y+1,wf,ph-2,0x2E86C8);
        bs_ret(px+1,y+1,wf,(ph-2)/2,0x4FA8E8); /* Brilho superior */
    }
    
    /* Divisórias da barra */
    for (int k=1;k<BOOT_N_FASES;k++)
        bs_ret(px + (pw*k)/BOOT_N_FASES, y+1, 1, ph-2, 0x101C28);
    
    y += ph + 10;

    /* Percentagem e Texto */
    {
        char l[64]; int i=0;
        char n[16];
        int pct = (fase*100/BOOT_N_FASES);
        if (fase > 6) {
             pct = 85 + (fase - 7) * 4;
             if (pct > 100) pct = 100;
        }
        
        bs_num(n,sizeof(n),(uint64_t)pct);
        for (int k=0;n[k]&&i<62;k++) l[i++]=n[k];
        l[i++]='%'; l[i++]=' '; l[i++]=' ';
        const char* f="fase ";
        while(*f&&i<62) l[i++]=*f++;
        bs_num(n,sizeof(n),(uint64_t)fase);
        for (int k=0;n[k]&&i<62;k++) l[i++]=n[k];
        l[i++]='/';
        bs_num(n,sizeof(n),BOOT_N_FASES);
        for (int k=0;n[k]&&i<62;k++) l[i++]=n[k];
        l[i]='\0';
        bs_centro(cx,y,l,0x8FA8C0,1);
    }
    y += 18;

    /* Indicadores de Estado (Dots) */
    {
        int gap = 22;
        int total = BOOT_N_FASES * gap;
        int sx = cx - total/2 + gap/2;
        for (int k=0;k<BOOT_N_FASES;k++){
            uint32_t c;
            switch (g_boot[k].estado) {
                case 1:  c = 0x40C070; break; /* Verde OK */
                case 2:  c = 0xD05040; break; /* Vermelho Falha */
                case 3:  c = 0x706878; break; /* Cinza Ausente */
                default: 
                    /* Amarelo para a fase actual, cinza escuro para o resto */
                    c = (k == fase-1) ? 0xFFC040 : 0x28323C; 
                    break;
            }
            bs_ret(sx + k*gap - 4, y, 9, 9, c);
            bs_borda(sx + k*gap - 4, y, 9, 9, 0x0C141C);
        }
    }

    video_flush();
}

/* ---------------------------------------------------------------------------
   5.3 API INTERNA (SIMPLIFICADA)
   Agora só usamos isto para marcar tempos internamente, sem desenhar.
--------------------------------------------------------------------------- */
static void boot_registar_inicio(int fase) {
    if (fase < 1 || fase > BOOT_N_FASES) return;
    g_boot[fase-1].tsc_ini = boot_tsc();
}

static void boot_registar_fim(int fase, int estado) {
    if (fase < 1 || fase > BOOT_N_FASES) return;
    g_boot[fase-1].tsc_fim = boot_tsc();
    g_boot[fase-1].estado  = estado;
}

static void boot_sumario(void) {
    uint64_t total = boot_tsc() - g_boot_tsc0;
    char n[24];

    timer_stats_t ts;
    timer_get_stats(&ts);
    uint64_t hz = ts.tsc_freq_est;

    kdebug_print("\n[BOOT] ---- sumario do arranque ----\n");
    for (int k=0;k<BOOT_N_FASES;k++){
        uint64_t d = (g_boot[k].tsc_fim > g_boot[k].tsc_ini)
                   ? (g_boot[k].tsc_fim - g_boot[k].tsc_ini) : 0;
        kdebug_print("[BOOT] ");
        kdebug_print(g_boot[k].nome);
        kdebug_print(": ");
        if (hz > 0) {
            bs_num(n,sizeof(n), (d * 1000ULL) / hz);
            kdebug_print(n);
            kdebug_print(" ms  ");
        } else {
            bs_num(n,sizeof(n), d/1000000ULL);
            kdebug_print(n);
            kdebug_print(" M ciclos  ");
        }
        switch (g_boot[k].estado) {
            case 1:  kdebug_print("OK\n");      break;
            case 2:  kdebug_print("FALHOU\n");  break;
            case 3:  kdebug_print("ausente\n"); break;
            default: kdebug_print("-\n");       break;
        }
    }
    kdebug_print("[BOOT] TOTAL: ");
    if (hz > 0) {
        bs_num(n,sizeof(n), (total * 1000ULL) / hz);
        kdebug_print(n); kdebug_print(" ms\n");
    } else {
        bs_num(n,sizeof(n), total/1000000ULL);
        kdebug_print(n); kdebug_print(" M ciclos\n");
    }
    kdebug_print("[BOOT] -----------------------------\n");
}

/* ============================================================================
   [6] SONDA BGA COM REPETICAO
============================================================================ */
static int bga_probe_retry(void) {
    for (int t = 0; t < 3; t++) {
        if (bga_is_available()) {
            if (t > 0) {
                char n[8];
                kdebug_print("[VIDEO] BGA detectado na tentativa ");
                bs_num(n,sizeof(n),(uint64_t)(t+1));
                kdebug_print(n);
                kdebug_print("\n");
            }
            return 1;
        }
        for (int k = 0; k < 200000; k++) __asm__ volatile("pause");
    }
    kdebug_print("[VIDEO] BGA ausente apos 3 tentativas — modo VBE mantido.\n");
    return 0;
}

/* ============================================================================
   [7] TESTE DAS REGIOES DMA
============================================================================ */
#if BOOT_MEMTEST
static uint32_t memtest_rw(const char* nome, uint64_t base, uint32_t bytes) {
    volatile uint16_t* p = (volatile uint16_t*)(uintptr_t)base;
    uint32_t n = bytes / 2u;
    uint32_t falhas = 0;
    char nb[24];

    if (!vmm_is_mapped(base)) {
        kdebug_print("[MEMTEST] ");
        kdebug_print(nome);
        kdebug_print(" base=");
        bs_hex(nb,sizeof(nb),base);
        kdebug_print(nb);
        kdebug_print("  NAO MAPEADO — teste saltado\n");
        return 0;
    }

    for (uint32_t k = 0; k < n; k += 256u)
        p[k] = (uint16_t)(0xA500u ^ (uint16_t)k);
    __asm__ volatile("mfence" ::: "memory");
    for (uint32_t k = 0; k < n; k += 256u) {
        uint16_t esp = (uint16_t)(0xA500u ^ (uint16_t)k);
        if (p[k] != esp) falhas++;
    }

    for (uint32_t k = 0; k < n; k += 256u)
        p[k] = (uint16_t)(0x5AF0u ^ (uint16_t)k);
    __asm__ volatile("mfence" ::: "memory");
    for (uint32_t k = 0; k < n; k += 256u) {
        uint16_t esp = (uint16_t)(0x5AF0u ^ (uint16_t)k);
        if (p[k] != esp) falhas++;
    }

    for (uint32_t k = 0; k < n; k += 256u) p[k] = 0;
    __asm__ volatile("mfence" ::: "memory");

    kdebug_print("[MEMTEST] ");
    kdebug_print(nome);
    kdebug_print(" base=");
    bs_hex(nb,sizeof(nb),base);
    kdebug_print(nb);
    kdebug_print(" bytes=");
    bs_num(nb,sizeof(nb),(uint64_t)bytes);
    kdebug_print(nb);
    if (falhas) {
        kdebug_print("  >>> ");
        bs_num(nb,sizeof(nb),(uint64_t)falhas);
        kdebug_print(nb);
        kdebug_print(" FALHAS — NAO E RAM\n");
    } else {
        kdebug_print("  RAM OK\n");
    }
    return falhas;
}

static void memtest_ro(const char* nome, uint64_t base) {
    volatile uint16_t* p = (volatile uint16_t*)(uintptr_t)base;
    char nb[24];
    uint16_t v0 = p[0];
    uint16_t v1 = p[1];

    kdebug_print("[MEMTEST] ");
    kdebug_print(nome);
    kdebug_print(" base=");
    bs_hex(nb,sizeof(nb),base);
    kdebug_print(nb);
    kdebug_print(" leu ");
    bs_hex(nb,sizeof(nb),(uint64_t)v0);
    kdebug_print(nb);
    kdebug_print(" ");
    bs_hex(nb,sizeof(nb),(uint64_t)v1);
    kdebug_print(nb);
    kdebug_print((v0 == 0xFFFFu && v1 == 0xFFFFu)
                 ? "  (0xFFFF: ROM ou area nao-RAM, como esperado)\n"
                 : "  (valor diferente do esperado — mapa pode ter mudado)\n");
}

static void memtest_boot(void) {
    uint32_t total = 0;

    kdebug_print("\n[MEMTEST] ==== verificacao das regioes DMA ====\n");

    for (uint64_t a = 0x02000000ULL;
         a < 0x02000000ULL + 0x410000u; a += PAGE_SIZE) {
        pmm_mark_block((void*)(uintptr_t)a);
    }
    kdebug_print("[MEMTEST] regiao AHCI reservada no PMM\n");
    total += memtest_rw("AHCI", 0x02000000ULL, 0x410000u);

    for (uint64_t a = HDA_DMA_BASE_PHYS;
         a < HDA_DMA_BASE_PHYS + HDA_REGION_BYTES; a += PAGE_SIZE) {
        pmm_mark_block((void*)(uintptr_t)a);
    }
    kdebug_print("[MEMTEST] regiao HDA reservada no PMM\n");
    total += memtest_rw("HDA", HDA_DMA_BASE_PHYS, HDA_REGION_BYTES);

    for (uint64_t a = 0x4000000ULL;
         a < 0x4000000ULL + 0x10000u; a += PAGE_SIZE) {
        pmm_mark_block((void*)(uintptr_t)a);
    }
    kdebug_print("[MEMTEST] regiao EHCI reservada no PMM\n");
    total += memtest_rw("EHCI", 0x4000000ULL, 0x10000u);

    memtest_ro("BURACO LEGADO (so leitura)", 0xB0000ULL);

    if (total == 0) {
        kdebug_print("[MEMTEST] regioes DMA verificadas.\n");
        boot_mark('m', 0x1A);
    } else {
        char nb[24];
        kdebug_print("[MEMTEST] >>> ");
        bs_num(nb,sizeof(nb),(uint64_t)total);
        kdebug_print(nb);
        kdebug_print(" falhas. Disco/Audio/USB podem falhar.\n");
        boot_mark('M', 0x4E);
    }
    kdebug_print("[MEMTEST] =====================================\n\n");
}
#endif

/* ============================================================================
   [8] DEBUG DO INTEL HDA
============================================================================ */
#if HDA_VERBOSE
static void hda_dbg_passo(int n, const char* txt) {
    char b[8];
    kdebug_print("[HDA ");
    bs_num(b,sizeof(b),(uint64_t)n);
    kdebug_print(b);
    kdebug_print("] ");
    kdebug_print(txt);
    kdebug_print("...\n");
}
static void hda_dbg_ok(int n) {
    char b[8];
    kdebug_print("[HDA ");
    bs_num(b,sizeof(b),(uint64_t)n);
    kdebug_print(b);
    kdebug_print("] OK\n");
}
static void hda_dbg_fail(int n, const char* motivo) {
    char b[8];
    kdebug_print("[HDA ");
    bs_num(b,sizeof(b),(uint64_t)n);
    kdebug_print(b);
    kdebug_print("] FALHOU: ");
    kdebug_print(motivo);
    kdebug_print("\n");
}
#else
#define hda_dbg_passo(a,b) ((void)0)
#define hda_dbg_ok(a)      ((void)0)
#define hda_dbg_fail(a,b)  ((void)0)
#endif

#define HDA_SD_CTL    0x00
#define HDA_SD_STS    0x03
#define HDA_SD_LPIB   0x04

static void hda_diag_stream(const char* momento) {
#if HDA_VERBOSE
    char n[24];
    kdebug_print("[HDA_DIAG] ---- ");
    kdebug_print(momento);
    kdebug_print(" ----\n");
    if (!g_hda_stream) { kdebug_print("  g_hda_stream == NULL\n"); return; }
    if (!g_hda_stream->hw) { kdebug_print("  stream->hw == NULL\n"); return; }

    kdebug_print("  struct="); bs_hex(n,sizeof(n),(uint64_t)(uintptr_t)g_hda_stream); kdebug_print(n);
    kdebug_print(" mmio="); bs_hex(n,sizeof(n),(uint64_t)g_hda_stream->hw->mmio_virt); kdebug_print(n);
    kdebug_print(" offset="); bs_hex(n,sizeof(n),(uint64_t)g_hda_stream->stream_offset); kdebug_print(n);
    kdebug_print(" tag="); bs_num(n,sizeof(n),(uint64_t)g_hda_stream->stream_tag); kdebug_print(n); kdebug_print("\n");

    uintptr_t base = g_hda_stream->hw->mmio_virt + g_hda_stream->stream_offset;
    if (!vmm_is_mapped((uint64_t)base)) { kdebug_print("  MMIO NAO MAPEADO\n"); return; }

    uint64_t flags;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(flags));

    volatile uint32_t* p_ctl  = (volatile uint32_t*)(base + HDA_SD_CTL);
    volatile uint8_t*  p_sts  = (volatile uint8_t*) (base + HDA_SD_STS);
    volatile uint32_t* p_lpib = (volatile uint32_t*)(base + HDA_SD_LPIB);

    uint32_t ctl1  = *p_ctl;
    uint32_t lpib1 = *p_lpib;
    uint8_t  sts1  = *p_sts;

    for (volatile int k = 0; k < 20000; k++) __asm__ volatile("pause");
    uint32_t lpib2 = *p_lpib;

    __asm__ volatile("push %0; popfq" :: "r"(flags));

    kdebug_print("  CTL="); bs_hex(n,sizeof(n),(uint64_t)ctl1); kdebug_print(n);
    kdebug_print(" RUN="); bs_num(n,sizeof(n),(uint64_t)((ctl1 >> 1) & 1)); kdebug_print(n);
    kdebug_print(" tag_hw="); bs_num(n,sizeof(n),(uint64_t)((ctl1 >> 20) & 0xF)); kdebug_print(n); kdebug_print("\n");

    kdebug_print("  STS="); bs_hex(n,sizeof(n),(uint64_t)sts1); kdebug_print(n);
    if (sts1 & 0x04) kdebug_print(" BCIS");
    if (sts1 & 0x08) kdebug_print(" FIFOE");
    if (sts1 & 0x10) kdebug_print(" DESE");
    kdebug_print("\n");

    kdebug_print("  LPIB "); bs_num(n,sizeof(n),(uint64_t)lpib1); kdebug_print(n);
    kdebug_print(" -> "); bs_num(n,sizeof(n),(uint64_t)lpib2); kdebug_print(n);
    kdebug_print(lpib1 != lpib2 ? "  >>> DMA ATIVO\n" : "  >>> DMA PARADO\n");

    kdebug_print("  running="); bs_num(n,sizeof(n),(uint64_t)(g_hda_stream->is_running ? 1 : 0)); kdebug_print(n);
    kdebug_print(" irq="); bs_num(n,sizeof(n),(uint64_t)g_hda_stream->irq_count); kdebug_print(n);
    kdebug_print(" buf_size="); bs_num(n,sizeof(n),(uint64_t)g_hda_stream->pcm_buffer_size); kdebug_print(n); kdebug_print("\n");

    if (g_hda_stream->bdl_table) {
        kdebug_print("  bdl="); bs_hex(n,sizeof(n),(uint64_t)g_hda_stream->bdl_phys_addr); kdebug_print(n);
        kdebug_print(" A="); bs_hex(n,sizeof(n),(uint64_t)g_hda_stream->bdl_table[0].phys_addr); kdebug_print(n);
        kdebug_print(" len="); bs_num(n,sizeof(n),(uint64_t)g_hda_stream->bdl_table[0].length); kdebug_print(n); kdebug_print("\n");
    }
#else
    (void)momento;
#endif
}

static void hda_diag_codec(void) {
#if HDA_VERBOSE
    char n[24]; uint32_t resp = 0;
    kdebug_print("[HDA_DIAG] ---- path do codec ----\n");
    if (!codec.is_initialized || !codec.ring) { kdebug_print("  codec nao inicializado\n"); return; }

    kdebug_print("  afg="); bs_num(n,sizeof(n),(uint64_t)codec.afg_node); kdebug_print(n);
    kdebug_print(" dac="); bs_num(n,sizeof(n),(uint64_t)codec.dac_node); kdebug_print(n);
    kdebug_print(" pin="); bs_num(n,sizeof(n),(uint64_t)codec.pin_node); kdebug_print(n); kdebug_print("\n");

    resp = 0;
    if (hda_send_verb(codec.ring, codec.codec_addr, hda_make_verb(codec.dac_node, 0xF06, 0), &resp)) {
        kdebug_print("  DAC stream="); bs_num(n,sizeof(n),(uint64_t)((resp >> 4) & 0xF)); kdebug_print(n);
        kdebug_print(" ch="); bs_num(n,sizeof(n),(uint64_t)(resp & 0xF)); kdebug_print(n);
        kdebug_print(((resp >> 4) & 0xF) ? "  OK\n" : "  >>> SEM STREAM\n");
    }
    resp = 0;
    if (hda_send_verb(codec.ring, codec.codec_addr, hda_make_verb(codec.dac_node, 0xA00, 0), &resp)) {
        kdebug_print("  DAC format="); bs_hex(n,sizeof(n),(uint64_t)resp); kdebug_print(n); kdebug_print("\n");
    }
    resp = 0;
    if (hda_send_verb(codec.ring, codec.codec_addr, hda_make_verb(codec.pin_node, 0xF07, 0), &resp)) {
        kdebug_print("  PIN ctrl="); bs_hex(n,sizeof(n),(uint64_t)resp); kdebug_print(n);
        kdebug_print(" OUT="); bs_num(n,sizeof(n),(uint64_t)((resp >> 6) & 1)); kdebug_print(n);
        kdebug_print(((resp >> 6) & 1) ? "  OK\n" : "  >>> DESLIGADO\n");
    }
    resp = 0;
    if (hda_send_verb(codec.ring, codec.codec_addr, hda_make_verb(codec.pin_node, 0xF01, 0), &resp)) {
        kdebug_print("  PIN conn_sel="); bs_num(n,sizeof(n),(uint64_t)(resp & 0xFF)); kdebug_print(n); kdebug_print("\n");
    }
#endif
}

/* ============================================================================
   [9] INICIALIZACAO DE AUDIO
============================================================================ */
static int init_audio_driver(void) {
    char n[24];
    kdebug_print("\n[AUDIO] ==== Intel HDA: inicio ====\n");

    hda_dbg_passo(1, "hda_pci_init");
    if (!hda_pci_init(&hw)) { hda_dbg_fail(1, "HDA ausente"); return 0; }
    hda_dbg_ok(1);

    kdebug_print("  PCI "); bs_num(n,sizeof(n),(uint64_t)hw.bus); kdebug_print(n);
    kdebug_print(":"); bs_num(n,sizeof(n),(uint64_t)hw.slot); kdebug_print(n);
    kdebug_print("."); bs_num(n,sizeof(n),(uint64_t)hw.function); kdebug_print(n);
    kdebug_print(" irq="); bs_num(n,sizeof(n),(uint64_t)hw.irq_line); kdebug_print(n);
    kdebug_print(" codecs="); bs_hex(n,sizeof(n),(uint64_t)hw.codec_mask); kdebug_print(n); kdebug_print("\n");

    kdebug_print("  mmio="); bs_hex(n,sizeof(n),(uint64_t)hw.mmio_virt); kdebug_print(n);
    kdebug_print(" size="); bs_num(n,sizeof(n),(uint64_t)hw.mmio_size); kdebug_print(n);
    kdebug_print(" in="); bs_num(n,sizeof(n),(uint64_t)hw.num_input_streams); kdebug_print(n);
    kdebug_print(" out="); bs_num(n,sizeof(n),(uint64_t)hw.num_output_streams); kdebug_print(n);
    kdebug_print(" bidir="); bs_num(n,sizeof(n),(uint64_t)hw.num_bidir_streams); kdebug_print(n); kdebug_print("\n");

    if (!vmm_is_mapped((uint64_t)hw.mmio_virt)) { hda_dbg_fail(1, "MMIO nao mapeado"); return 0; }

    hda_dbg_passo(2, "hda_corb_rirb_init");
    if (!hda_corb_rirb_init(&ring, &hw)) { hda_dbg_fail(2, "CORB/RIRB falhou"); return 0; }
    hda_dbg_ok(2);

    hda_dbg_passo(3, "codec_mask");
    if (!(hw.codec_mask & 0x01)) { hda_dbg_fail(3, "sem codec slot 0"); return 0; }
    hda_dbg_ok(3);

    hda_dbg_passo(4, "hda_codec_init");
    if (!hda_codec_init(&codec, &ring, 0)) { hda_dbg_fail(4, "codec nao respondeu"); return 0; }
    hda_dbg_ok(4);

    kdebug_print("  vendor="); bs_hex(n,sizeof(n),(uint64_t)codec.vendor_id); kdebug_print(n);
    kdebug_print(" afg="); bs_num(n,sizeof(n),(uint64_t)codec.afg_node); kdebug_print(n);
    kdebug_print(" dac="); bs_num(n,sizeof(n),(uint64_t)codec.dac_node); kdebug_print(n);
    kdebug_print(" pin="); bs_num(n,sizeof(n),(uint64_t)codec.pin_node); kdebug_print(n); kdebug_print("\n");

    hda_dbg_passo(5, "hda_dma_init");
    if (!hda_dma_init(g_hda_stream, &hw, &codec)) {
        hda_dbg_fail(5, "DMA falhou"); hda_diag_stream("apos falha init"); return 0;
    }
    hda_dbg_ok(5);
    hda_diag_stream("antes start");

    hda_dbg_passo(6, "hda_dma_sane");
    if (!hda_dma_sane(g_hda_stream)) {
        hda_dbg_fail(6, "stream invalido");
        kdebug_print("[AUDIO] Sistema continua sem HDA.\n"); return 0;
    }
    hda_dbg_ok(6);

    hda_dbg_passo(7, "hda_dma_start");
    hda_dma_start(g_hda_stream);
    hda_dbg_ok(7);

    hda_dbg_passo(8, "diagnostico final");
    hda_diag_stream("apos start");
    hda_diag_codec();
    hda_dbg_ok(8);

    if (!g_hda_stream->is_running) {
        kdebug_print("[AUDIO] AVISO: RUN nao pegou.\n"); return 0;
    }

    hda_dbg_passo(9, "audio_server_init");
    if (!audio_server_init(&audio_server, g_hda_stream)) { hda_dbg_fail(9, "servidor falhou"); return 0; }
    hda_dbg_ok(9);

    g_audio_server = &audio_server;
    kdebug_print("  g_audio_server publicado\n");
    kdebug_print("[AUDIO] Intel HDA operacional.\n");
    return 1;
}

static int init_audio(void) {
    if (ac97_pci_init(&ac97_ctx)) {
        kdebug_print("[AUDIO] AC97 operacional.\n");
        return 1;
    }
    return 0;
}

/* ============================================================================
   [10] SSE
============================================================================ */
void init_sse(void) {
    uint64_t cr0, cr4;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~(1ULL << 2); cr0 |= (1ULL << 1);
    __asm__ volatile("mov %0, %%cr0" : : "r"(cr0));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ULL << 9) | (1ULL << 10);
    __asm__ volatile("mov %0, %%cr4" : : "r"(cr4));
}

/* ============================================================================
   [11] ENTRY POINT — LOGICA DE BOOT OTIMIZADA
============================================================================ */
void kernel_main(void) {
    __asm__ volatile("cli");
    kdebug_print("\n=== " OS_BUILD_STR " ===\n");
    g_boot_tsc0 = boot_tsc();

    /* ====================================================================
       FASES 1-5: SILENCIOSAS (Apenas boot_mark para debug)
       Estas fases são tão rápidas que desenhar gastaria mais tempo.
    ==================================================================== */
    
    // FASE 1: CPU
    boot_mark('1', 0x1F);
    boot_registar_inicio(1);
    gdt_init(); init_idt(); init_syscall_msrs(); init_sse();
    boot_registar_fim(1, 1);

    // FASE 2: MEMORIA
    boot_mark('2', 0x1F);
    boot_registar_inicio(2);
    pmm_init(4294967296ULL, (void*)0x200000);
    detect_memory_from_e820();
    int vmm_ok = 0;
    K_TRY { vmm_init_identity(); vmm_ok = 1; boot_mark('3', 0x1F); } 
    K_EXCEPT { boot_mark('V', 0x4E); kdebug_print("[Warning] VMM excecao.\n"); } K_END_TRY
    boot_registar_fim(2, vmm_ok ? 1 : 2);

    // FASE 3: HEAP
    boot_registar_inicio(3);
    int heap_ok = 0;
    K_TRY { heap_init(); heap_ok = 1; boot_mark('4', 0x1F); } 
    K_EXCEPT { 
        boot_mark('H', 0x4F); 
        kdebug_print("[Fatal] Heap falhou!\n");
        vga_linha(23, "ERRO FATAL: HEAP", 0x4F);
        for(;;) __asm__ volatile("cli; hlt"); 
    } K_END_TRY
    boot_registar_fim(3, heap_ok ? 1 : 2);

    // FASE 4: VIDEO (Inicializa hardware, mas NÃO desenha splash ainda)
    boot_registar_inicio(4);
    uint32_t fb_raw = *((uint32_t*)0x508);
    uint16_t pitch_raw = *((uint16_t*)0x50C);
    uint16_t width_raw = *((uint16_t*)0x510);
    uint16_t height_raw = *((uint16_t*)0x514);
    uint8_t bpp_raw = *((uint8_t*)0x518);
    int video_ok = 0;

    K_TRY {
        if (fb_raw != 0 && fb_raw != 0xFFFFFFFFu) {
            if (bga_probe_retry()) {
                boot_mark('A', 0x1F);
                bga_set_video_mode(1900, 985, 32);
                width_raw=1900; height_raw=985; pitch_raw=1900*4; bpp_raw=32;
            } else { boot_mark('B', 0x4E); }
            
            video_init((void*)(uintptr_t)fb_raw, width_raw, height_raw, pitch_raw, bpp_raw);
            
            if (ram_buffer && video_get_width() >= 640) {
                g_boot_video_pronto = 1;
                video_ok = 1;
                boot_mark('C', 0x1F);
                // NÃO chamamos splash_grafico aqui ainda!
            }
            desktop_init(width_raw, height_raw);
            mouse_set_screen_size(width_raw, height_raw);
            boot_mark('D', 0x1F);
        }
    } K_EXCEPT { kdebug_print("[Warning] Video falhou.\n"); } K_END_TRY
    boot_registar_fim(4, video_ok ? 1 : 2);

    // MEMTEST (Silencioso)
#if BOOT_MEMTEST
    K_TRY { memtest_boot(); } K_EXCEPT { boot_mark('m', 0x4E); } K_END_TRY
#endif

    // FASE 5: BARRAMENTOS
    boot_mark('P', 0x1F);
    boot_registar_inicio(5);
    int bus_ok = 0;
    K_TRY { ps2_bus_init(); pci_iniciar_barramento(); bus_ok = 1; } 
    K_EXCEPT { kdebug_print("[Warning] PCI/PS2 falhou.\n"); } K_END_TRY
    boot_registar_fim(5, bus_ok ? 1 : 2);

    /* ====================================================================
       FASE 6: DISCOS SATA — O MOMENTO DA VERDADE
       Aqui desenhamos a tela bonita pela PRIMEIRA E ÚNICA VEZ.
    ==================================================================== */
    boot_mark('S', 0x1F);
    boot_registar_inicio(6);
    int sata_disco = 0;
    
    // DESENHA A TELA AGORA (Fase 6)
    if (g_boot_video_pronto) {
        splash_grafico(6, "AHCI: reset e deteccao...");
    } else {
        splash_texto(6, "AHCI: reset e deteccao...");
    }

    K_TRY {
        storage_init();
        if (ahci_hal_inicializar()) {
            storage_register_device(0, "SATA HDD", 200000, 512, sata_stor_read, sata_stor_write);
            sata_disco = 1;
            boot_mark('S', 0x1F); // Sucesso
            
            // Atualiza estado interno para o sumário, mas NÃO redesenha a tela
            g_boot[5].estado = 1; 
        } else {
            g_boot[5].estado = 3; // Ausente
            if(g_boot_video_pronto) {
                 // Opcional: Poderias atualizar o texto para "Falha", 
                 // mas vamos manter simples e deixar o desktop lidar com erros depois.
            }
        }
    } K_EXCEPT {
        boot_mark('!', 0x4E);
        g_boot[5].estado = 2; // Falha
        kdebug_print("[Warning] SATA excecao.\n");
    } K_END_TRY
    
    boot_registar_fim(6, g_boot[5].estado);

    /* ====================================================================
       FASES 7-11: BACKGROUND SILENCIOSO
       A tela permanece congelada na imagem da Fase 6 ("54% - Discos SATA").
       O kernel trabalha rápido nos bastidores sem atualizar o vídeo.
    ==================================================================== */
    
    // FASE 7: FS
    boot_mark('F', 0x1F);
    boot_registar_inicio(7);
    int mount_ok = 0;
    K_TRY {
        if (sata_disco && fat32_mount(0)) {
            mount_ok = 1;
            fat32_mudar_disco_ativo(0);
            boot_mark('M', 0x1F);
        }
    } K_EXCEPT { } K_END_TRY
    boot_registar_fim(7, mount_ok ? 1 : 3);

    // FASE 8: USB
    boot_mark('U', 0x1F);
    boot_registar_inicio(8);
    int usb_ok = 0;
    K_TRY {
        if (ehci_pci_init() && ehci_core_init()) {
            ehci_detectar_dispositivos();
            if(ehci_bus_ready()) { usb_ok = 1; boot_mark('U', 0x1F); }
        }
    } K_EXCEPT { } K_END_TRY
    boot_registar_fim(8, usb_ok ? 1 : 3);

    // FASE 9: AUDIO
    boot_mark('a', 0x1E);
    boot_registar_inicio(9);
    int audio_ok = 0;
    K_TRY { if(init_audio()) audio_ok = 1; } K_EXCEPT { } K_END_TRY
    
    int hda_falhou = 0;
    K_TRY { 
        if(init_audio_driver()) audio_ok = 1; 
        else hda_falhou = 1; // Distinção falha vs ausente
    } K_EXCEPT { 
        g_audio_server = NULL; 
        hda_falhou = 1; 
    } K_END_TRY
    
    if (audio_ok) boot_mark('A', 0x1F);
    boot_registar_fim(9, audio_ok ? 1 : (hda_falhou ? 2 : 3));

    // FASE 10: REDE
    boot_mark('N', 0x1F);
    boot_registar_inicio(10);
    int net_ok = 0;
    K_TRY { e1000_validate_ring0(); net_ok = 1; boot_mark('N', 0x1F); } 
    K_EXCEPT { } K_END_TRY
    boot_registar_fim(10, net_ok ? 1 : 3);
    
    //SMP 10.1 - Multicores
    /* ====================================================================
       FASE 10b: SMP — Etapa A (descoberta) e Etapa B (APs estacionados)
       
       Corre com interrupcoes DESLIGADAS. Os APs arrancam, registam-se
       e param em cli;hlt. O escalonador continua a ser single-core.
    ==================================================================== */
    boot_mark('C', 0x1F);
    K_TRY {
        int ncpus = smp_init();
        if (ncpus > 1) { smp_start_aps(); smp_dump(); }
    }
    K_EXCEPT {
        boot_mark('c', 0x4E);
        kdebug_print("[Kernel Warning] SMP falhou — single-core.\n");
    }
    K_END_TRY    

    // FASE 11: TAREFAS
    boot_mark('T', 0x1F);
    boot_registar_inicio(11);
    int tasks_ok = 0;
    K_TRY {
        scheduler_init();
        uint64_t k_cr3 = read_cr3();
        create_process(task_a, RING0, "Kernel_Task", k_cr3);
        create_process(task_b, RING0, "Zombie_Reaper", k_cr3);
        uint64_t shell_pid = create_process(shell_task, RING0, "Shell", k_cr3);
        process_t* shell_proc = find_process_by_pid(shell_pid);
        if(shell_proc) { 
            extern process_t* foreground_process; 
            shell_proc->is_foreground = 1; 
            foreground_process = shell_proc; 
        }
        create_process(task_c, RING0, "App_Launcher", k_cr3);
        create_process(task_d, RING0, "App_Exec", k_cr3);
        /*#if SMP_SCHED_AP
            smp_work_start(k_cr3);
        #endif*/
        tasks_ok = 1;
        boot_mark('T', 0x1F);
    } K_EXCEPT { boot_mark('E', 0x4E); } K_END_TRY
    boot_registar_fim(11, tasks_ok ? 1 : 2);

    /* ====================================================================
       FINALIZAÇÃO
    ==================================================================== */
    timer_init(1000);
    __asm__ volatile("sti");

    apic_set_tick_hook(apic_sched_tick_hook); //ativar os 4 nucleos do CPU

    boot_mark('Z', 0x1A); /* Z = Pronto */
    
    K_TRY { smp_ipi_selftest(); } K_EXCEPT { } K_END_TRY
    g_smp_sched_ready = 1;
    
    /* --- TELA FINAL DE BOOT ---
       Força o desenho da Fase 11 (100%) uma última vez.
       Isto garante que o utilizador vê "Sistema Pronto" antes
       do Explorer assumir a tela. */
    if (g_boot_video_pronto) {
        splash_grafico(11, "Sistema Pronto");
    } else {
        splash_texto(11, "Sistema Pronto");
    }
    
    // Registo final no serial (não afeta vídeo)
    boot_sumario();
    kdebug_print("[KERNEL] LBF-OS 64 pronto. Kernel 5.0 operacional.\n");

    /* ====================================================================
       LOOP DE REPOUSO
    ==================================================================== */
    int audio_loop_ok = 0;
    if (g_audio_server && hda_dma_sane(g_hda_stream)) {
        audio_loop_ok = 1;
        kdebug_print("[KERNEL] loop de audio armado.\n");
    } else {
        kdebug_print("[KERNEL] loop de audio DESARMADO.\n");
    }

    for (;;) {
        if (audio_loop_ok) {
            hda_dma_poll(g_hda_stream);
            audio_server_poll(g_audio_server);
            if (!g_hda_stream->hw) { 
                audio_loop_ok = 0; 
                g_audio_server = NULL; 
            }
        }

        if (vga_ring0_enabled) {
            db_swap_buffers();
        }

        __asm__ volatile("hlt");
    }
}
