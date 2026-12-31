/* ============================================================================
   APIC — implementacao
   
   MAPA DE MEMORIA
   O LBF-OS usa identity map (vmm_init_identity). O Local APIC vive em
   0xFEE00000 e o I/O APIC em 0xFEC00000 — ambos dentro dos 4 GB que o
   PMM gere. Ainda assim, TUDO e verificado com vmm_is_mapped() antes
   de qualquer leitura. Se nao estiver mapeado, o modulo desiste com
   mensagem clara em vez de rebentar com #PF.
============================================================================ */
#include "apic.h"
#include "../mem/vmm.h"
#include "../mem/spinlock.h"
#include "../util/string.h"
#include "timer.h"
#include "smp.h"

extern void kdebug_print(const char* s);

/* ---------------------------------------------------------------------------
   [1] REGISTOS DO LOCAL APIC
--------------------------------------------------------------------------- */
#define LAPIC_ID          0x020
#define LAPIC_VER         0x030
#define LAPIC_TPR         0x080
#define LAPIC_EOI         0x0B0
#define LAPIC_LDR         0x0D0
#define LAPIC_DFR         0x0E0
#define LAPIC_SPURIOUS    0x0F0
#define LAPIC_ISR0        0x100
#define LAPIC_ICR_LO      0x300
#define LAPIC_ICR_HI      0x310
#define LAPIC_LVT_TIMER   0x320
#define LAPIC_LVT_THERM   0x330
#define LAPIC_LVT_PERF    0x340
#define LAPIC_LVT_LINT0   0x350
#define LAPIC_LVT_LINT1   0x360
#define LAPIC_LVT_ERROR   0x370
#define LAPIC_TMR_INIT    0x380
#define LAPIC_TMR_CUR     0x390
#define LAPIC_TMR_DIV     0x3E0

#define MSR_APIC_BASE     0x0000001B
#define MSR_EFER          0xC0000080
#define APIC_BASE_ENABLE  (1ull << 11)

#define LVT_MASKED        0x00010000u

static uint64_t g_lapic_virt = 0;      /* = phys, identity map */
static uint64_t g_lapic_phys = 0x00000000FEE00000ull;
static int      g_lapic_ok   = 0;

/* ---------------------------------------------------------------------------
   [2] HELPERS
--------------------------------------------------------------------------- */
static void ap_hex(char* d, int cap, uint64_t v){
    static const char hx[] = "0123456789ABCDEF";
    if(cap < 3) return;
    d[0]='0'; d[1]='x';
    int i=2;
    for(int k=15;k>=0 && i<cap-1;k--) d[i++]=hx[(v>>(k*4))&0xF];
    d[i]='\0';
}
static void ap_num(char* d, int cap, uint64_t v){
    char t[24]; int n=0;
    if(cap<2) return;
    if(v==0){ d[0]='0'; d[1]='\0'; return; }
    while(v>0 && n<23){ t[n++]=(char)('0'+(v%10)); v/=10; }
    int i=0;
    while(n>0 && i<cap-1) d[i++]=t[--n];
    d[i]='\0';
}
static void ap_puts(const char* a){ kdebug_print(a); }
static void ap_putn(uint64_t v){ char b[24]; ap_num(b,sizeof(b),v); kdebug_print(b); }
static void ap_puth(uint64_t v){ char b[24]; ap_hex(b,sizeof(b),v); kdebug_print(b); }

static uint64_t ap_rdmsr(uint32_t msr){
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}
static void ap_wrmsr(uint32_t msr, uint64_t v){
    uint32_t lo=(uint32_t)v, hi=(uint32_t)(v>>32);
    __asm__ volatile("wrmsr" :: "c"(msr), "a"(lo), "d"(hi));
}

/* microsegundos por TSC. O timer do kernel ja estimou a frequencia. */
static void ap_udelay(uint32_t us){
    timer_stats_t ts;
    uint64_t hz = 0;
    timer_get_stats(&ts);
    hz = ts.tsc_freq_est;
    if(hz < 100000000ull) hz = 2000000000ull;   /* fallback 2 GHz */
    uint64_t alvo = (hz / 1000000ull) * (uint64_t)us;
    uint64_t t0 = klock_tsc();
    while((klock_tsc() - t0) < alvo) klock_relax();
}

/* ---------------------------------------------------------------------------
   [3] ACESSO AO LOCAL APIC
--------------------------------------------------------------------------- */
uint32_t lapic_read(uint32_t reg){
    if(!g_lapic_virt) return 0;
    return *(volatile uint32_t*)(uintptr_t)(g_lapic_virt + reg);
}
void lapic_write(uint32_t reg, uint32_t val){
    if(!g_lapic_virt) return;
    *(volatile uint32_t*)(uintptr_t)(g_lapic_virt + reg) = val;
    (void)*(volatile uint32_t*)(uintptr_t)(g_lapic_virt + LAPIC_ID);
}
uint32_t lapic_id(void){
    return (lapic_read(LAPIC_ID) >> 24) & 0xFFu;
}
void lapic_eoi(void){
    lapic_write(LAPIC_EOI, 0);
}

/* Configuracao comum a BSP e AP. Nao mexe em globais.
   
   [FIX] LINT0 NAO PODE SER MASCARADO.
   Com o Local APIC ligado, o pino INTR do CPU entra por LINT0.
   Mascarar LINT0 corta o caminho do PIC 8259 -> sem timer, sem
   teclado, sem escalonador. O kernel fica em hlt para sempre.
   ExtINT (delivery mode 111) mantem o PIC legado a entregar. */
static void lapic_config_local(uint8_t spurious_vec){
    lapic_write(LAPIC_TPR, 0);
    lapic_write(LAPIC_DFR, 0xFFFFFFFFu);      /* flat model */
    lapic_write(LAPIC_LDR, 0x00000000u);

    /* fontes locais mascaradas: nao usamos timer/perf/termico do APIC */
    lapic_write(LAPIC_LVT_TIMER, LVT_MASKED);
    lapic_write(LAPIC_LVT_THERM, LVT_MASKED);
    lapic_write(LAPIC_LVT_PERF,  LVT_MASKED);
    lapic_write(LAPIC_LVT_ERROR, LVT_MASKED);

    /* LINT0 = ExtINT, edge, activo alto, NAO mascarado.
       O vector e ignorado neste modo: vem do 8259. */
    lapic_write(LAPIC_LVT_LINT0, 0x00000700u);

    /* LINT1 fica mascarado: nao precisamos do pino de NMI externo
       e evita NMIs espurias em hardware que o deixa flutuante. */
    lapic_write(LAPIC_LVT_LINT1, LVT_MASKED);

    lapic_write(LAPIC_TMR_DIV, 0x03);         /* divide por 16 */
    lapic_write(LAPIC_TMR_INIT, 0);

    lapic_write(LAPIC_SPURIOUS, 0x100u | spurious_vec);  /* bit8 = enable */
    lapic_write(LAPIC_EOI, 0);
}

int lapic_init(void){
    uint64_t base = ap_rdmsr(MSR_APIC_BASE);

    /* bit11 = global enable; preserva o endereco fisico */
    base |= APIC_BASE_ENABLE;
    ap_wrmsr(MSR_APIC_BASE, base);
    base = ap_rdmsr(MSR_APIC_BASE);

    g_lapic_phys = base & 0x00000000FFFFF000ull;
    if(g_lapic_phys == 0) g_lapic_phys = 0xFEE00000ull;

    if(!vmm_is_mapped(g_lapic_phys)){
        ap_puts("[APIC] MMIO do Local APIC NAO MAPEADO em ");
        ap_puth(g_lapic_phys);
        ap_puts("\n[APIC] Adiciona o mapeamento em vmm_init_identity().\n");
        g_lapic_ok = 0;
        return 0;
    }
    g_lapic_virt = g_lapic_phys;              /* identity map */

    lapic_config_local(APIC_VEC_SPURIOUS);

    g_lapic_ok = 1;
    ap_puts("[APIC] Local APIC activo  base=");
    ap_puth(g_lapic_phys);
    ap_puts("  id=");
    ap_putn(lapic_id());
    ap_puts("  versao=");
    ap_puth(lapic_read(LAPIC_VER) & 0xFF);
    ap_puts("\n");
    return 1;
}

int lapic_enable_ap(void){
    if(!g_lapic_virt) return 0;
    uint64_t base = ap_rdmsr(MSR_APIC_BASE);
    base |= APIC_BASE_ENABLE;
    ap_wrmsr(MSR_APIC_BASE, base);
    lapic_config_local(APIC_VEC_SPURIOUS);
    /* [SMP] o PIC 8259 e' so' do BSP: um AP com IF=1 nao o pode receber */
    lapic_write(LAPIC_LVT_LINT0, LVT_MASKED);
    return 1;
}

/* ---------------------------------------------------------------------------
   [4] IPI
--------------------------------------------------------------------------- */
int lapic_ipi_idle(uint32_t timeout_us){
    uint32_t passos = timeout_us / 10u;
    if(passos == 0) passos = 1;
    for(uint32_t i=0;i<passos;i++){
        if(!(lapic_read(LAPIC_ICR_LO) & (1u << 12))) return 1;  /* delivery */
        ap_udelay(10);
    }
    return (lapic_read(LAPIC_ICR_LO) & (1u << 12)) ? 0 : 1;
}

static void lapic_icr(uint8_t apic_id, uint32_t lo){
    lapic_write(LAPIC_ICR_HI, ((uint32_t)apic_id) << 24);
    lapic_write(LAPIC_ICR_LO, lo);
    lapic_ipi_idle(20000);
}

void lapic_send_init(uint8_t apic_id){
    /* [FIX] SEM destination shorthand e SEM modo logico.
       O valor antigo usava (0x02<<18) = 10b = "all INCLUDING self":
       o INIT era entregue ao proprio BSP e reiniciava a maquina.
       Agora: destino fisico unico no ICR_HI, shorthand 00.
       Sequencia INIT assert -> de-assert, como manda o SDM. */
    lapic_write(LAPIC_ICR_HI, ((uint32_t)apic_id) << 24);
    lapic_write(LAPIC_ICR_LO, 0x00004500u);   /* INIT, level-assert */
    lapic_ipi_idle(20000);
    lapic_write(LAPIC_ICR_LO, 0x00008500u);   /* INIT, level-deassert */
    lapic_ipi_idle(20000);
}

void lapic_send_startup(uint8_t apic_id, uint8_t vector){
    /* SIPI: delivery 110 + level-assert (0x4600) + vector da pagina */
    lapic_write(LAPIC_ICR_HI, ((uint32_t)apic_id) << 24);
    lapic_write(LAPIC_ICR_LO, 0x00004600u | (uint32_t)vector);
    lapic_ipi_idle(20000);
}

void lapic_send_fixed(uint8_t apic_id, uint8_t vector){
    lapic_icr(apic_id, APIC_DM_FIXED | (uint32_t)vector);
}

/* ---------------------------------------------------------------------------
   [5] TIMER DO LOCAL APIC (Etapa C — nao chamado na Etapa A/B)
--------------------------------------------------------------------------- */
void lapic_timer_start(uint32_t hz, uint8_t vector){
    if(!g_lapic_ok || hz == 0) return;

    /* calibracao contra o TSC: conta ticks do APIC em 10 ms */
    lapic_write(LAPIC_TMR_DIV, 0x03);
    lapic_write(LAPIC_LVT_TIMER, LVT_MASKED);
    lapic_write(LAPIC_TMR_INIT, 0xFFFFFFFFu);

    timer_stats_t ts; timer_get_stats(&ts);
    uint64_t fhz = ts.tsc_freq_est;
    if(fhz < 100000000ull) fhz = 2000000000ull;
    uint64_t t0 = klock_tsc();
    uint64_t alvo = fhz / 100ull;                 /* 10 ms */
    while((klock_tsc() - t0) < alvo) klock_relax();

    uint32_t gasto = 0xFFFFFFFFu - lapic_read(LAPIC_TMR_CUR);
    lapic_write(LAPIC_TMR_INIT, 0);
    if(gasto == 0) return;

    uint64_t por_segundo = (uint64_t)gasto * 100ull;
    uint32_t intervalo = (uint32_t)(por_segundo / hz);
    if(intervalo < 16) intervalo = 16;

    lapic_write(LAPIC_TMR_DIV, 0x03);
    lapic_write(LAPIC_LVT_TIMER, 0x20000u | vector);   /* periodic */
    lapic_write(LAPIC_TMR_INIT, intervalo);
}
void lapic_timer_stop(void){
    lapic_write(LAPIC_LVT_TIMER, LVT_MASKED);
    lapic_write(LAPIC_TMR_INIT, 0);
}

/* ============================================================================
   [6] ACPI — RSDP -> RSDT/XSDT -> MADT
============================================================================ */
typedef struct __attribute__((packed)) {
    char     sig[4];
    uint32_t length;
    uint8_t  revision;
    uint8_t  checksum;
    char     oem_id[6];
    char     oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} acpi_hdr_t;

static apic_cpu_t      g_cpu[APIC_MAX_CPUS];
static int             g_cpu_n   = 0;
static int             g_bsp_idx = -1;
static apic_ioapic_t   g_io[APIC_MAX_IOAPIC];
static int             g_io_n = 0;
static apic_override_t g_ov[APIC_MAX_OVERRIDE];
static int             g_ov_n = 0;
static uint64_t        g_madt_lapic = 0;
static int             g_pcat = 0;

int apic_cpu_count(void){ return g_cpu_n; }
const apic_cpu_t* apic_cpu(int i){ return (i>=0 && i<g_cpu_n) ? &g_cpu[i] : 0; }
int apic_bsp_index(void){ return g_bsp_idx; }
int apic_ioapic_count(void){ return g_io_n; }
const apic_ioapic_t* apic_ioapic(int i){ return (i>=0 && i<g_io_n) ? &g_io[i] : 0; }
int apic_override_count(void){ return g_ov_n; }
const apic_override_t* apic_override(int i){ return (i>=0 && i<g_ov_n) ? &g_ov[i] : 0; }
uint64_t apic_lapic_phys(void){ return g_madt_lapic ? g_madt_lapic : g_lapic_phys; }

static int ap_checksum(const void* p, uint32_t n){
    const uint8_t* b = (const uint8_t*)p;
    uint8_t s = 0;
    for(uint32_t i=0;i<n;i++) s = (uint8_t)(s + b[i]);
    return s == 0;
}
static int ap_sig4(const char* a, const char* b){
    return a[0]==b[0] && a[1]==b[1] && a[2]==b[2] && a[3]==b[3];
}
static int ap_mapped(uint64_t phys, uint32_t len){
    /* verifica a primeira e a ultima pagina do bloco */
    if(!vmm_is_mapped(phys)) return 0;
    if(len > 4096 && !vmm_is_mapped(phys + len - 1)) return 0;
    return 1;
}

/* RSDP: 1 KB do EBDA + faixa 0xE0000..0xFFFFF, alinhado a 16 */
static uint64_t ap_find_rsdp(void){
    uint64_t ebda_seg = *(volatile uint16_t*)(uintptr_t)0x40E;
    uint64_t ebda = ebda_seg << 4;
    if(ebda >= 0x80000 && ebda < 0xA0000){
        if(ap_mapped(ebda, 1024)){
            for(uint64_t a = ebda; a < ebda + 1024; a += 16){
                const char* s = (const char*)(uintptr_t)a;
                if(ap_sig4(s,"RSD ") && ap_sig4(s+4,"PTR ")){
                    if(ap_checksum((const void*)(uintptr_t)a, 20)) return a;
                }
            }
        }
    }
    if(ap_mapped(0xE0000, 0x20000)){
        for(uint64_t a = 0xE0000; a < 0x100000; a += 16){
            const char* s = (const char*)(uintptr_t)a;
            if(ap_sig4(s,"RSD ") && ap_sig4(s+4,"PTR ")){
                if(ap_checksum((const void*)(uintptr_t)a, 20)) return a;
            }
        }
    }
    return 0;
}

static void ap_parse_madt(uint64_t phys){
    if(!ap_mapped(phys, sizeof(acpi_hdr_t))) return;
    const acpi_hdr_t* h = (const acpi_hdr_t*)(uintptr_t)phys;
    if(h->length < sizeof(acpi_hdr_t) + 8) return;
    if(!ap_mapped(phys, h->length)) return;
    if(!ap_checksum(h, h->length)){
        ap_puts("[APIC] MADT com checksum invalido — ignorado\n");
        return;
    }

    const uint8_t* base = (const uint8_t*)(uintptr_t)phys;
    g_madt_lapic = *(const uint32_t*)(base + sizeof(acpi_hdr_t));
    uint32_t flags = *(const uint32_t*)(base + sizeof(acpi_hdr_t) + 4);
    g_pcat = (flags & 1u) ? 1 : 0;

    const uint8_t* p   = base + sizeof(acpi_hdr_t) + 8;
    const uint8_t* end = base + h->length;

    while(p + 2 <= end){
        uint8_t type = p[0];
        uint8_t len  = p[1];
        if(len < 2 || p + len > end) break;

        switch(type){
        case 0: {   /* Processor Local APIC */
            if(len >= 8 && g_cpu_n < APIC_MAX_CPUS){
                uint8_t  uid = p[2];
                uint8_t  id  = p[3];
                uint32_t fl  = *(const uint32_t*)(p + 4);
                /* bit0 enabled; bit1 online-capable (ACPI 6.3+) */
                if(fl & 0x3u){
                    g_cpu[g_cpu_n].apic_id  = id;
                    g_cpu[g_cpu_n].acpi_uid = uid;
                    g_cpu[g_cpu_n].flags    = fl;
                    g_cpu[g_cpu_n].enabled  = (fl & 1u) ? 1 : 0;
                    g_cpu[g_cpu_n].is_bsp   = 0;
                    g_cpu_n++;
                }
            }
            break; }
        case 1: {   /* I/O APIC */
            if(len >= 12 && g_io_n < APIC_MAX_IOAPIC){
                g_io[g_io_n].id       = p[2];
                g_io[g_io_n].phys     = *(const uint32_t*)(p + 4);
                g_io[g_io_n].gsi_base = *(const uint32_t*)(p + 8);
                g_io[g_io_n].max_redir= 0;
                g_io_n++;
            }
            break; }
        case 2: {   /* Interrupt Source Override */
            if(len >= 10 && g_ov_n < APIC_MAX_OVERRIDE){
                g_ov[g_ov_n].source_irq = p[3];
                g_ov[g_ov_n].gsi        = *(const uint32_t*)(p + 4);
                g_ov[g_ov_n].flags      = *(const uint16_t*)(p + 8);
                g_ov_n++;
            }
            break; }
        case 5: {   /* Local APIC Address Override (64-bit) */
            if(len >= 12) g_madt_lapic = *(const uint64_t*)(p + 4);
            break; }
        case 9: {   /* x2APIC — nao suportado nesta etapa */
            ap_puts("[APIC] entrada x2APIC ignorada (usa xAPIC)\n");
            break; }
        default: break;
        }
        p += len;
    }
}

int apic_acpi_init(void){
    g_cpu_n = 0; g_io_n = 0; g_ov_n = 0; g_bsp_idx = -1;

    uint64_t rsdp = ap_find_rsdp();
    if(!rsdp){
        ap_puts("[APIC] RSDP nao encontrado — sem ACPI, SMP indisponivel\n");
        return 0;
    }
    const uint8_t* r = (const uint8_t*)(uintptr_t)rsdp;
    uint8_t rev = r[15];

    uint64_t root = 0;
    int      wide = 0;
    if(rev >= 2){
        uint64_t xsdt = *(const uint64_t*)(r + 24);
        if(xsdt && ap_mapped(xsdt, sizeof(acpi_hdr_t))){
            const acpi_hdr_t* xh = (const acpi_hdr_t*)(uintptr_t)xsdt;
            if(ap_sig4(xh->sig,"XSDT") && ap_mapped(xsdt, xh->length)
               && ap_checksum(xh, xh->length)){
                root = xsdt; wide = 1;
            }
        }
    }
    if(!root){
        uint32_t rsdt32 = *(const uint32_t*)(r + 16);
        uint64_t rsdt = rsdt32;
        if(rsdt && ap_mapped(rsdt, sizeof(acpi_hdr_t))){
            const acpi_hdr_t* rh = (const acpi_hdr_t*)(uintptr_t)rsdt;
            if(ap_sig4(rh->sig,"RSDT") && ap_mapped(rsdt, rh->length)
               && ap_checksum(rh, rh->length)){
                root = rsdt; wide = 0;
            }
        }
    }
    if(!root){
        ap_puts("[APIC] RSDT/XSDT invalido\n");
        return 0;
    }

    const acpi_hdr_t* rh = (const acpi_hdr_t*)(uintptr_t)root;
    uint32_t n = (rh->length - sizeof(acpi_hdr_t)) / (wide ? 8u : 4u);
    const uint8_t* arr = (const uint8_t*)(uintptr_t)(root + sizeof(acpi_hdr_t));

    for(uint32_t i=0;i<n;i++){
        uint64_t ent = wide ? *(const uint64_t*)(arr + i*8)
                            : *(const uint32_t*)(arr + i*4);
        if(!ent || !ap_mapped(ent, sizeof(acpi_hdr_t))) continue;
        const acpi_hdr_t* eh = (const acpi_hdr_t*)(uintptr_t)ent;
        if(ap_sig4(eh->sig,"APIC")){
            ap_parse_madt(ent);
            break;
        }
    }

    if(g_cpu_n == 0){
        ap_puts("[APIC] MADT sem CPUs habilitados\n");
        return 0;
    }

    /* identifica o BSP: o LAPIC ID do CPU que esta a correr.
       Se o LAPIC ainda nao foi ligado, usa o MSR (bit8 do APIC_BASE
       indica BSP) e compara por ordem do MADT como recurso. */
    uint64_t ab = ap_rdmsr(MSR_APIC_BASE);
    int bsp_flag = (ab & (1ull << 8)) ? 1 : 0;
    if(g_lapic_ok){
        uint32_t meu = lapic_id();
        for(int i=0;i<g_cpu_n;i++)
            if(g_cpu[i].apic_id == meu){ g_bsp_idx = i; break; }
    }
    if(g_bsp_idx < 0){
        g_bsp_idx = 0;                 /* convencao: primeiro da lista */
        if(!bsp_flag)
            ap_puts("[APIC] aviso: BSP nao confirmado pelo MSR\n");
    }
    g_cpu[g_bsp_idx].is_bsp = 1;

    ap_puts("[APIC] MADT: ");
    ap_putn((uint64_t)g_cpu_n); ap_puts(" CPU(s), ");
    ap_putn((uint64_t)g_io_n);  ap_puts(" I/O APIC, ");
    ap_putn((uint64_t)g_ov_n);  ap_puts(" override(s)");
    ap_puts(g_pcat ? "  [PIC 8259 presente]\n" : "  [sem PIC]\n");
    return 1;
}

void apic_dump(void){
    ap_puts("[APIC] ---- topologia ----\n");
    for(int i=0;i<g_cpu_n;i++){
        ap_puts("  CPU "); ap_putn((uint64_t)i);
        ap_puts("  apic_id="); ap_putn(g_cpu[i].apic_id);
        ap_puts("  uid="); ap_putn(g_cpu[i].acpi_uid);
        ap_puts(g_cpu[i].is_bsp ? "  BSP" : "  AP ");
        ap_puts(g_cpu[i].enabled ? "  enabled\n" : "  online-capable\n");
    }
    for(int i=0;i<g_io_n;i++){
        ap_puts("  IOAPIC "); ap_putn(g_io[i].id);
        ap_puts(" @ "); ap_puth(g_io[i].phys);
        ap_puts("  gsi_base="); ap_putn(g_io[i].gsi_base);
        ap_puts("  linhas="); ap_putn(g_io[i].max_redir);
        ap_puts("\n");
    }
    for(int i=0;i<g_ov_n;i++){
        ap_puts("  override IRQ"); ap_putn(g_ov[i].source_irq);
        ap_puts(" -> GSI "); ap_putn(g_ov[i].gsi);
        ap_puts("\n");
    }
    ap_puts("[APIC] -------------------\n");
}

/* ============================================================================
   [7] I/O APIC — descoberta + mascara total
============================================================================ */
#define IO_REGSEL   0x00
#define IO_WIN      0x10
#define IO_REG_ID   0x00
#define IO_REG_VER  0x01
#define IO_REDTBL   0x10

static uint32_t io_read(uint64_t base, uint8_t reg){
    *(volatile uint32_t*)(uintptr_t)(base + IO_REGSEL) = reg;
    return *(volatile uint32_t*)(uintptr_t)(base + IO_WIN);
}
static void io_write(uint64_t base, uint8_t reg, uint32_t v){
    *(volatile uint32_t*)(uintptr_t)(base + IO_REGSEL) = reg;
    *(volatile uint32_t*)(uintptr_t)(base + IO_WIN) = v;
}

int ioapic_init(void){
    int ok = 0;
    for(int i=0;i<g_io_n;i++){
        uint64_t b = g_io[i].phys;
        if(!ap_mapped(b, 0x20)){
            ap_puts("[APIC] I/O APIC nao mapeado em "); ap_puth(b); ap_puts("\n");
            continue;
        }
        /* a janela indice/dados pode devolver 0 na primeira leitura
           logo apos o arranque. Tres tentativas com pausa curta. */
        uint32_t ver = 0;
        for(int t=0;t<3;t++){
            ver = io_read(b, IO_REG_VER);
            if((ver & 0x00FF0000u) != 0) break;
            ap_udelay(100);
        }
        uint32_t n = ((ver >> 16) & 0xFFu) + 1u;
        if(n < 2 || n > 24){
            ap_puts("[APIC] I/O APIC versao invalida (");
            ap_puth(ver);
            ap_puts(") — assumo 24 linhas, tudo mascarado\n");
            n = 24;                 /* ICH9/PIIX3 do VirtualBox: 24 */
        }
        g_io[i].max_redir = n;
        ok++;
    }
    ioapic_mask_all();
    if(ok){
        ap_puts("[APIC] I/O APIC descoberto e MASCARADO (PIC continua activo)\n");
    }
    return ok;
}

void ioapic_mask_all(void){
    for(int i=0;i<g_io_n;i++){
        uint64_t b = g_io[i].phys;
        if(!ap_mapped(b, 0x20)) continue;
        for(uint32_t k=0;k<g_io[i].max_redir && k<24;k++){
            io_write(b, (uint8_t)(IO_REDTBL + k*2),     LVT_MASKED);
            io_write(b, (uint8_t)(IO_REDTBL + k*2 + 1), 0);
        }
    }
}

/* Etapa C: routing. NAO chamar enquanto a IDT usar os vectores do PIC. */
void ioapic_route(uint8_t idx, uint8_t irq, uint8_t vector,
                  uint8_t dest_apic, int active_low, int level){
    if(idx >= g_io_n) return;
    uint64_t b = g_io[idx].phys;
    if(!ap_mapped(b, 0x20)) return;
    if(irq >= g_io[idx].max_redir) return;

    uint32_t lo = vector;
    if(active_low) lo |= (1u << 13);
    if(level)      lo |= (1u << 15);
    /* physical destination, fixed delivery, nao mascarado */
    io_write(b, (uint8_t)(IO_REDTBL + irq*2 + 1), ((uint32_t)dest_apic) << 24);
    io_write(b, (uint8_t)(IO_REDTBL + irq*2),     lo);
}

/* ============================================================================
   [8] HANDLERS DOS VECTORES APIC
   
   O EOI e' do LAPIC, NAO do PIC. Estes vectores nao passam pelo 8259.
   
   O timer devolve o RSP: hoje devolve o mesmo, em passo 5 o hook do
   escalonador pode devolver outra pilha — o stub ASM ja' esta preparado.
============================================================================ */
static volatile uint64_t g_apic_ticks[APIC_MAX_CPUS];
static volatile uint64_t g_apic_ipis[APIC_MAX_CPUS];
static uint64_t (*g_tick_hook)(uint64_t rsp) = 0;

void apic_set_tick_hook(uint64_t (*fn)(uint64_t rsp)){ g_tick_hook = fn; }

uint64_t apic_ticks(int cpu){
    if(cpu < 0 || cpu >= APIC_MAX_CPUS) return 0;
    return g_apic_ticks[cpu];
}
uint64_t apic_ipi_count(int cpu){
    if(cpu < 0 || cpu >= APIC_MAX_CPUS) return 0;
    return g_apic_ipis[cpu];
}

uint64_t apic_timer_handler(void* frame){
    uint64_t rsp = (uint64_t)(uintptr_t)frame;
    int cpu = smp_cpu_index();
    if(cpu >= 0 && cpu < APIC_MAX_CPUS) g_apic_ticks[cpu]++;
    lapic_eoi();
    //if(g_tick_hook) rsp = g_tick_hook(rsp);
    if(g_tick_hook) rsp = g_tick_hook(rsp);
    return rsp;
}

void apic_ipi_handler(void){
    int cpu = smp_cpu_index();
    if(cpu >= 0 && cpu < APIC_MAX_CPUS) g_apic_ipis[cpu]++;
    lapic_eoi();
}
