#include "smp.h"
#include "apic.h"
#include "../mem/vmm.h"
#include "../mem/pmm.h"
#include "../mem/spinlock.h"
#include "../util/string.h"
#include "timer.h"
#include "../mem/gdt.h"

/* NÃO incluímos locktest.h nem heap.h se não forem usados */

extern void kdebug_print(const char* s);
extern uint8_t smp_trampoline_start[];
extern uint8_t smp_trampoline_end[];

static smp_percpu_t g_pc[SMP_MAX_CPUS];
static int g_online = 0;
static int g_bsp_cached = 0;

/* STACKS: Usamos a mesma declaração estática que funcionava antes */
__attribute__((aligned(16)))
static uint8_t g_ap_stack[SMP_MAX_CPUS][SMP_AP_STACK_SIZE];

typedef struct __attribute__((packed)) { uint16_t limit; uint64_t base; } descptr_t;
static descptr_t g_gdtr, g_idtr;
static uint16_t  g_kernel_cs = 0x08, g_kernel_ds = 0x10;

static void s_puts(const char* a){ kdebug_print(a); }
static void s_num(uint64_t v){
    char t[24]; int n=0; char b[24];
    if(v==0){ s_puts("0"); return; }
    while(v>0 && n<23){ t[n++]=(char)('0'+(v%10)); v/=10; }
    int i=0; while(n>0 && i<23) b[i++]=t[--n];
    b[i]='\0'; s_puts(b);
}
static void s_hex(uint64_t v){
    static const char hx[]="0123456789ABCDEF";
    char b[24]; b[0]='0'; b[1]='x'; int i=2;
    for(int k=15;k>=0 && i<23;k--) b[i++]=hx[(v>>(k*4))&0xF];
    b[i]='\0'; s_puts(b);
}
static void s_udelay(uint32_t us){
    timer_stats_t ts; timer_get_stats(&ts);
    uint64_t hz = ts.tsc_freq_est;
    if(hz < 100000000ull) hz = 2000000000ull;
    uint64_t alvo = (hz/1000000ull)*(uint64_t)us;
    uint64_t t0 = klock_tsc();
    while((klock_tsc()-t0) < alvo) klock_relax();
}

#define TD_OFF    0xF00u
#define TGDT_OFF  0xE00u
#define TGDTR_OFF 0xF40u

#define TD_GDTR   0x00
#define TD_IDTR   0x08
#define TD_CR3    0x10
#define TD_STACK  0x18
#define TD_ENTRY  0x20
#define TD_INDEX  0x28
#define TD_MAGIC  0x2C
#define TD_KCS    0x30
#define TD_KDS    0x34
#define TRAMP_MAGIC 0x534D5031u

static void tramp_escrever_gdt(void){
    uint8_t* g = (uint8_t*)(uintptr_t)(SMP_TRAMP_PHYS + TGDT_OFF);
    static const uint64_t desc[5] = {
        0x0000000000000000ull,
        0x00CF9A000000FFFFull,
        0x00CF92000000FFFFull,
        0x00AF9A000000FFFFull,
        0x00AF92000000FFFFull
    };
    for(int i=0;i<5;i++){
        uint64_t d = desc[i];
        for(int k=0;k<8;k++) g[i*8+k] = (uint8_t)(d >> (k*8));
    }
    uint8_t* p = (uint8_t*)(uintptr_t)(SMP_TRAMP_PHYS + TGDTR_OFF);
    uint16_t lim = 5*8 - 1;
    uint32_t bas = (uint32_t)(SMP_TRAMP_PHYS + TGDT_OFF);
    p[0]=(uint8_t)lim; p[1]=(uint8_t)(lim>>8);
    for(int k=0;k<4;k++) p[2+k]=(uint8_t)(bas>>(k*8));
}

static void tramp_escrever_dados(uint32_t idx, uint64_t stack){
    uint8_t* d = (uint8_t*)(uintptr_t)(SMP_TRAMP_PHYS + TD_OFF);
    uint64_t q; uint32_t w;

    q = (uint64_t)(uintptr_t)&g_gdtr;  for(int k=0;k<8;k++) d[TD_GDTR+k]=(uint8_t)(q>>(k*8));
    q = (uint64_t)(uintptr_t)&g_idtr;  for(int k=0;k<8;k++) d[TD_IDTR+k]=(uint8_t)(q>>(k*8));
    q = read_cr3();                    for(int k=0;k<8;k++) d[TD_CR3+k] =(uint8_t)(q>>(k*8));
    q = stack;                         for(int k=0;k<8;k++) d[TD_STACK+k]=(uint8_t)(q>>(k*8));
    q = (uint64_t)(uintptr_t)smp_ap_main;
    for(int k=0;k<8;k++) d[TD_ENTRY+k]=(uint8_t)(q>>(k*8));

    w = idx;         for(int k=0;k<4;k++) d[TD_INDEX+k]=(uint8_t)(w>>(k*8));
    w = TRAMP_MAGIC; for(int k=0;k<4;k++) d[TD_MAGIC+k]=(uint8_t)(w>>(k*8));
    w = g_kernel_cs; for(int k=0;k<4;k++) d[TD_KCS+k]  =(uint8_t)(w>>(k*8));
    w = g_kernel_ds; for(int k=0;k<4;k++) d[TD_KDS+k]  =(uint8_t)(w>>(k*8));
}

int smp_init(void){
    for(int i=0;i<256;i++) g_pc[i].apic_id = 0; /* Limpeza segura */
    /* Nota: o loop abaixo já limpa tudo, este acima é redundante mas seguro */
    
    for(int i=0;i<SMP_MAX_CPUS;i++){
        g_pc[i].started = 0;
        g_pc[i].parked  = 0;
        g_pc[i].apic_id = 0;
        g_pc[i].cpu_index = (uint32_t)i;
        g_pc[i].heartbeats = 0;
        g_pc[i].current = 0;
        g_pc[i].runqueue = 0;
        g_pc[i].ticks = 0;
        klock_init(&g_pc[i].lock);
    }

    s_puts("\n[SMP] ==== descoberta de CPUs ====\n");

    if(!apic_acpi_init()){
        s_puts("[SMP] sem MADT — sistema continua single-core\n");
        g_online = 1;
        return 1;
    }
    if(!lapic_init()){
        s_puts("[SMP] Local APIC indisponivel — single-core\n");
        g_online = 1;
        return 1;
    }

    int n = apic_cpu_count();
    if(n > SMP_MAX_CPUS) n = SMP_MAX_CPUS;

    /* Mapeamento APIC ID -> Index */
    static int g_index_por_apic[256]; /* Movido para static local para garantir zero-init */
    for(int i=0;i<256;i++) g_index_por_apic[i] = -1;

    for(int i=0;i<n;i++){
        const apic_cpu_t* c = apic_cpu(i);
        g_index_por_apic[c->apic_id] = i;
        g_pc[i].apic_id = c->apic_id;
    }

    ioapic_init();
    apic_dump();
    g_bsp_cached = (apic_bsp_index() >= 0) ? apic_bsp_index() : 0;
    tss_enable_smp();

    g_online = 1;
    s_puts("[SMP] CPUs no MADT: "); s_num((uint64_t)n); s_puts("\n");
    if(n <= 1){
        s_puts("[SMP] maquina single-core — nada a acordar\n");
    } else {
        s_puts("[SMP] Etapa A completa. Chama smp_start_aps() para a Etapa B.\n");
    }
    s_puts("[SMP] ============================\n\n");
    return n;
}

int smp_start_aps(void){
    int n = apic_cpu_count();
    if(n > SMP_MAX_CPUS) n = SMP_MAX_CPUS;
    if(n <= 1) return 0;

    int bsp = apic_bsp_index();
    if(bsp < 0) bsp = 0;

    if(!vmm_is_mapped(SMP_TRAMP_PHYS)){
        s_puts("[SMP] pagina do trampoline nao mapeada em ");
        s_hex(SMP_TRAMP_PHYS); s_puts("\n");
        return 0;
    }

    __asm__ volatile("sgdt %0" : "=m"(g_gdtr));
    __asm__ volatile("sidt %0" : "=m"(g_idtr));
    __asm__ volatile("mov %%cs, %0" : "=r"(g_kernel_cs));
    __asm__ volatile("mov %%ds, %0" : "=r"(g_kernel_ds));

    uint32_t tam = (uint32_t)(smp_trampoline_end - smp_trampoline_start);
    if(tam == 0 || tam > TGDT_OFF){
        s_puts("[SMP] blob do trampoline com tamanho invalido: ");
        s_num(tam); s_puts("\n");
        return 0;
    }

    s_puts("[SMP] ==== arranque dos APs ====\n");
    s_puts("[SMP] trampoline em "); s_hex(SMP_TRAMP_PHYS);
    s_puts("  vector="); s_num(SMP_TRAMP_VECTOR);
    s_puts("  bytes="); s_num(tam); s_puts("\n");
    
    /* LOCKTEST REMOVIDO AQUI */

    uint8_t* dst = (uint8_t*)(uintptr_t)SMP_TRAMP_PHYS;
    for(uint32_t i=0;i<tam;i++) dst[i] = smp_trampoline_start[i];
    tramp_escrever_gdt();

    int acordados = 0;

    for(int i=0;i<n;i++){
        if(i == bsp) continue;
        const apic_cpu_t* c = apic_cpu(i);
        if(!c->enabled) continue;

        uint64_t stack = (uint64_t)(uintptr_t)&g_ap_stack[i][SMP_AP_STACK_SIZE];
        stack &= ~0xFull;

        g_pc[i].started = 0;
        g_pc[i].parked  = 0;
        g_pc[i].stack_top = stack;
        g_pc[i].cpu_index = (uint32_t)i;

        tramp_escrever_dados((uint32_t)i, stack);
        klock_mb();

        s_puts("[SMP] AP "); s_num((uint64_t)i);
        s_puts(" (apic "); s_num(c->apic_id); s_puts("): INIT...");

        lapic_send_init((uint8_t)c->apic_id);
        s_udelay(10000);

        s_puts(" SIPI...");
        lapic_send_startup((uint8_t)c->apic_id, (uint8_t)SMP_TRAMP_VECTOR);
        s_udelay(200);
        if(!g_pc[i].started){
            lapic_send_startup((uint8_t)c->apic_id, (uint8_t)SMP_TRAMP_VECTOR);
            s_udelay(200);
        }

        for(int t=0; t<100 && !g_pc[i].started; t++) s_udelay(1000);

        if(g_pc[i].started){
            acordados++;
            g_online++;
            s_puts(" OK  apic_id="); s_num(g_pc[i].apic_id);
            s_puts(g_pc[i].parked ? "  estacionado\n" : "  (a chegar ao repouso)\n");
        } else {
            s_puts(" NAO RESPONDEU\n");
        }
    }

    for(int i=0;i<n;i++){
        if(i == bsp || !g_pc[i].started) continue;
        for(int t=0; t<100 && !g_pc[i].parked; t++) s_udelay(1000);
    }

    s_puts("[SMP] APs acordados: "); s_num((uint64_t)acordados);
    s_puts("   online: "); s_num((uint64_t)g_online); s_puts("\n");
    
    /* LOCKTEST REMOVIDO AQUI */
    
    s_puts("[SMP] APs prontos; workers sao lancados a seguir.\n");
    s_puts("[SMP] =========================\n\n");
    return acordados;
}

static void smp_ap_features(void){
    uint64_t cr0, cr4;
    __asm__ volatile("mov %%cr0,%0" : "=r"(cr0));
    cr0 &= ~(1ull << 2);
    cr0 |=  (1ull << 1);
    __asm__ volatile("mov %0,%%cr0" :: "r"(cr0));

    __asm__ volatile("mov %%cr4,%0" : "=r"(cr4));
    cr4 |= (1ull << 9);
    cr4 |= (1ull << 10);
    __asm__ volatile("mov %0,%%cr4" :: "r"(cr4));
    __asm__ volatile("fninit");
}

void smp_ap_main(uint32_t cpu_index){
    __asm__ volatile("cli");
    smp_ap_features();

    if(cpu_index >= SMP_MAX_CPUS){
        for(;;) __asm__ volatile("cli; hlt");
    }

    smp_percpu_t* pc = &g_pc[cpu_index];
    lapic_enable_ap();

    tss_load_cpu((int)cpu_index);
    tss_set_stack_cpu((int)cpu_index, pc->stack_top);
    
    pc->apic_id      = lapic_id();
    pc->tsc_at_start = klock_tsc();
    pc->heartbeats   = 1;
    klock_mb();
    pc->started      = 1;
    klock_mb();

    lapic_timer_start(100, 0xF0);

    /* LOCKTEST REMOVIDO AQUI */

    pc->parked       = 1;
    klock_mb();

    for(;;){
        __asm__ volatile("sti; hlt");
    }
}

int smp_cpu_count(void){ int n=apic_cpu_count(); return n>0?n:1; }
int smp_online_count(void){ return g_online>0?g_online:1; }

int smp_cpu_index(void){
    uint16_t tr;
    __asm__ volatile("str %0" : "=r"(tr));
    if (tr < GDT_TSS_SEL(0)) return g_bsp_cached;
    return (tr - GDT_TSS_SEL(0)) >> 4;
}
int smp_is_bsp(void){ return smp_cpu_index() == apic_bsp_index(); }

smp_percpu_t* smp_percpu(int idx){
    if(idx < 0 || idx >= SMP_MAX_CPUS) return 0;
    return &g_pc[idx];
}
smp_percpu_t* smp_this(void){ return smp_percpu(smp_cpu_index()); }

void smp_dump(void){
    s_puts("[SMP] ---- estado por CPU ----\n");
    int n = apic_cpu_count();
    if(n > SMP_MAX_CPUS) n = SMP_MAX_CPUS;
    if(n < 1) n = 1;
    for(int i=0;i<n;i++){
        s_puts("  CPU "); s_num((uint64_t)i);
        s_puts("  apic="); s_num(g_pc[i].apic_id);
        s_puts("  started="); s_num(g_pc[i].started);
        s_puts("  parked="); s_num(g_pc[i].parked);
        s_puts("  stack="); s_hex(g_pc[i].stack_top);
        s_puts("\n");
    }
    s_puts("[SMP] online="); s_num((uint64_t)smp_online_count());
    s_puts("  cpu_actual="); s_num((uint64_t)smp_cpu_index());
    s_puts("\n[SMP] -----------------------\n");
}

void smp_set_bsp_fast(int on){ (void)on; }

int smp_ipi_selftest(void){
    uint64_t f;
    __asm__ volatile("pushfq; pop %0" : "=r"(f));
    if(!(f & (1ull << 9))){
        s_puts("[SMP] selftest: IF=0 — adiado\n");
        return -1;
    }

    int me = smp_cpu_index();
    uint8_t id = (uint8_t)lapic_id();

    uint64_t i0 = apic_ipi_count(me);
    uint64_t t0 = apic_ticks(me);
    uint64_t s0 = vmm_shootdown_hits();

    lapic_send_fixed(id, 0xF1);
    lapic_send_fixed(id, 0xF0);
    lapic_send_fixed(id, 0xF2);

    for(int k=0;k<200000;k++){
        if(apic_ipi_count(me)!=i0 && apic_ticks(me)!=t0 &&
           vmm_shootdown_hits()!=s0) break;
        klock_relax();
    }

    int ok_i = (apic_ipi_count(me)   != i0);
    int ok_t = (apic_ticks(me)       != t0);
    int ok_s = (vmm_shootdown_hits() != s0);

    s_puts("[SMP] self-test APIC: IPI(F1)=");
    s_puts(ok_i?"OK":"FALHOU");
    s_puts("  TIMER(F0)=");   s_puts(ok_t?"OK":"FALHOU");
    s_puts("  TLB(F2)=");     s_puts(ok_s?"OK":"FALHOU");
    s_puts("\n");

    return (ok_i && ok_t && ok_s) ? 0 : 1;
}
