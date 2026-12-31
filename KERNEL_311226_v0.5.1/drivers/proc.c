/**
 * ============================================================================
 * PROC.C - GERENCIAMENTO DE PROCESSOS  (v4.7 - SMP, PRODUCAO)
 * ============================================================================
 *
 * MODELO
 *   Lista unica 'head' + lock unico 'proc_lock'.
 *   Cada processo tem dono (p->cpu): so' esse CPU o pode escalonar.
 *   Por CPU: g_current[] (contexto vivo) e g_prev[] (pilha que pode ainda
 *   estar em uso entre schedule() e sched_switch_done()).
 *   Sem trabalho READY, o CPU corre o seu idle (fora da lista, pid 0).
 *
 * REGRAS DO LOCK
 *   1. FOLHA: nunca chamar kmalloc/kfree/pmm_* /vmm_* com o lock tomado.
 *      create_process aloca ANTES; cleanup desencaixa sob o lock e liberta
 *      DEPOIS; list/info fazem snapshot sob o lock e imprimem fora.
 *   2. LARGAR ANTES DE CEDER A CPU: terminate/sleep/kill largam o lock
 *      antes de force_reschedule(), senao o schedule tenta o mesmo lock
 *      no mesmo CPU -> deadlock imediato.
 *   3. irqsave sempre: o timer interrompe qualquer caminho de processo.
 *   4. lock FORA do K_TRY, unlock DEPOIS do K_END_TRY: os dois caminhos
 *      (normal e excepcao) passam pelo unlock exactamente uma vez.
 *   5. Local lido depois do K_END_TRY: declarado FORA do K_TRY ou volatile.
 *      Apos um longjmp, um local nao-volatile escrito dentro do bloco tem
 *      valor indeterminado.
 *
 * AFINIDADE
 *   So' processos com p->cpu == me sao elegiveis. Sem esta guarda o BSP
 *   podia apanhar um worker fixado num AP: dois CPUs no mesmo contexto,
 *   mesma pilha de kernel, mesma FPU. Corrupcao garantida.
 *
 * DSG SEM LOCK
 *   stack_try_grow so' corre no contexto do processo que faultou; os
 *   campos stack_* so' sao escritos pelo dono ou antes da publicacao do
 *   PCB. O cleanup nunca liberta um PCB referenciado por algum CPU.
 *
 * MMIO
 *   get_current_process() resolve o indice via LAPIC (VM-exit em VM).
 *   Nos caminhos quentes e' resolvido UMA vez para uma local.
 * ============================================================================
 */

#include "drivers/proc.h"
#include "drivers/smp.h"
#include "drivers/smp_sched.h"
#include "drivers/apic.h"
#include "drivers/video.h"
#include "drivers/timer.h"
#include "drivers/keyboard.h"
#include "drivers/kernel_try.h"
#include "drivers/shell/shell_commands.h"
#include "util/string.h"
#include "include/elf.h"
#include "mem/heap.h"
#include "mem/vmm.h"
#include "mem/pmm.h"
#include "mem/spinlock.h"
#include "fs/fat32_file.h"

/* ============================================================================
   [0] CONFIGURACAO
============================================================================ */

/* Log de criacao/encerramento de processos.
   0 = silencioso (erros e recusas sao sempre impressos). */
#define PROC_TRACE        1

/* Vector usado por force_reschedule():
     0 = BSP int 0x20 (PIT) / APs int 0xF0 (LAPIC).
         Estes vectores CONTAM UM TICK: um yield passa a contar como
         tick, o que inflaciona system_ticks e apic_ticks.
     1 = int 0xF3 (isr_yield): sem tick, sem EOI.
         REQUER em init_idt():
           set_idt_gate(0xF3, (uint64_t)isr_yield, 0x8E);
         Sem esse gate, int 0xF3 vai a fault. So' mudar depois de
         confirmar o gate e medir o efeito. */
#define FORCE_YIELD_VEC   1

/* Seletores da GDT */
#define GDT_KERNEL_CODE 0x08
#define GDT_KERNEL_DATA 0x10
#define GDT_USER_CODE   0x1B
#define GDT_USER_DATA   0x23

/* ============================================================================
   [1] ESTADO
============================================================================ */

process_t* head = NULL;
process_t* foreground_process = NULL;

/* estado por CPU, protegido pelo proc_lock */
static process_t* g_current[SMP_MAX_CPUS];
static process_t* g_prev[SMP_MAX_CPUS];

/* idle: no heap para nao aumentar o .bss; fora da lista, pid 0 */
static process_t* g_idle = NULL;
static uint8_t*   g_bsp_idle_stack = NULL;
static int        g_bsp = 0;

static uint64_t next_pid = 1;
static klock_t  proc_lock = KLOCK_INIT;

/* ponte TASK_D <-> syscall */
volatile int g_exec_pending_flag = 0;
char         g_pending_elf_path[128] = {0};
uint64_t     g_last_exec_pid = 0;

extern void     tss_set_stack(uint64_t stack);
extern void     elf_unload_failed_pml4(uint64_t* pml4_phys);
extern uint64_t read_cr3(void);
extern void     write_cr3(uint64_t cr3);
extern volatile uint64_t system_ticks;
extern uint32_t global_ui_color;

extern int      term_cursor_x;
extern int      term_cursor_y;
extern uint32_t term_color;

/* Contador de trocas REAIS (processo diferente do anterior).
   Um incremento por troca, sem impressao: fica disponivel para o
   Task Manager / DEBUG.ELF via sched_real_switches().
   Nota: sched_switches() (smp_sched.c) conta tambem idle->idle, ou
   seja, cresce com o timer mesmo sem trabalho. */
static volatile uint64_t g_sw_real[SMP_MAX_CPUS];

uint64_t sched_real_switches(int cpu) {
    if (cpu < 0 || cpu >= SMP_MAX_CPUS) return 0;
    return g_sw_real[cpu];
}

/* ============================================================================
   [2] HELPERS
============================================================================ */

static void idle_loop(void) { for (;;) __asm__ volatile("sti; hlt"); }

static int cpu_actual(void) {
    int c = smp_cpu_index();
    return (c >= 0 && c < SMP_MAX_CPUS) ? c : 0;
}

/* esta' a correr em algum CPU? (nao ler a pilha de um processo vivo) */
static int em_execucao(const process_t* p) {
    if (!p) return 0;
    for (int i = 0; i < SMP_MAX_CPUS; i++)
        if (g_current[i] == p) return 1;
    return 0;
}

/* um zombie so' pode ser libertado quando nenhum CPU o referencia,
   incluindo g_prev (pilha em uso ate sched_switch_done) */
static int em_uso(const process_t* p) {
    if (!p) return 0;
    for (int i = 0; i < SMP_MAX_CPUS; i++)
        if (g_current[i] == p || g_prev[i] == p) return 1;
    return 0;
}

static void proc_print(const char* str) {
    if (!str) return;
    while (*str) terminal_putc(*str++);
}

/* procura com o lock JA' tomado (kill/find nao podem reentrar no lock) */
static process_t* find_locked(uint64_t pid) {
    process_t* curr = head;
    uint32_t guard = 0;
    while (curr != NULL && guard < MAX_PROCESSES) {
        guard++;
        if (curr->pid == pid) return curr;
        if (curr->next == curr) break;      /* auto-loop: lista corrompida */
        curr = curr->next;
    }
    return NULL;
}

/* Todos os percursos usam guard < MAX_PROCESSES. Um processo alem do
   limite entraria na lista mas ficaria invisivel: nunca corre, nunca
   e' libertado. Por isso a criacao recusa. */
static uint32_t count_locked(void) {
    uint32_t n = 0;
    for (process_t* q = head; q != NULL && n < MAX_PROCESSES; q = q->next) {
        n++;
        if (q->next == q) break;
    }
    return n;
}

/* ============================================================================
   [3] INICIALIZACAO
============================================================================ */

/* ---------------------------------------------------------------------------
   [SMP] SYSCALL URGENTE
   Um processo que muda de CPU entra na fila do destino e o destino
   recebe um IPI, em vez de esperar pelo tick e pela vez no round-robin.
   SMP_IPI_SYSCALL 0 = comportamento anterior (para comparar).
--------------------------------------------------------------------------- */
#define SMP_IPI_SYSCALL   1
#define VEC_URGENTE       0xF4
#define FILA_URG          64    /* potencia de 2 */
#define URG_SEGUIDOS_MAX  3     /* depois disto, a vez e' do round-robin */

/* TUDO no heap: aumentar o .bss deste kernel ja' o impediu de arrancar */
typedef struct {
    process_t* fila[SMP_MAX_CPUS][FILA_URG];    /* sob o proc_lock */
    uint32_t   ini[SMP_MAX_CPUS], fim[SMP_MAX_CPUS];
    uint32_t   atual[SMP_MAX_CPUS];             /* corre um urgente */
    uint32_t   seguidos[SMP_MAX_CPUS];
    uint64_t   rr_pid[SMP_MAX_CPUS];            /* cursor do rodizio */
    /* [CARGA] uso recente de cada CPU. Fica aqui, no heap */
    uint64_t   ocup[SMP_MAX_CPUS];              /* ciclos com processo */
    uint64_t   total[SMP_MAX_CPUS];             /* ciclos medidos      */
    uint64_t   tsc[SMP_MAX_CPUS];               /* ultima amostra      */
    int        vis_prog[SMP_MAX_CPUS];          /* para o log [CARGA]:  */
    int        vis_uso[SMP_MAX_CPUS];           /* o que a escolha viu  */
} urg_t;
static urg_t* g_urg = NULL;

extern void isr_resched(void);
extern void set_idt_gate(int n, uint64_t handler, uint8_t flags);
extern void lapic_eoi(void);

static int noutro_cpu(const process_t* p, int me);

/* chamar com o proc_lock tomado */
static process_t* tirar_urgente(int me) {
    while (g_urg->ini[me] != g_urg->fim[me]) {
        process_t* x = g_urg->fila[me][g_urg->ini[me]++ % FILA_URG];
        for (process_t* q = head; q != NULL; q = q->next) {
            if (q != x) continue;      /* so' aceita quem ainda existe */
            if (q->cpu == me && q->state == PROCESS_READY && !noutro_cpu(q, me))
                return q;
            break;
        }
    }
    return NULL;
}

void scheduler_init(void) {
    set_idt_gate(VEC_URGENTE, (uint64_t)isr_resched, 0x8E);
    if (g_urg == NULL) {
        g_urg = (urg_t*)kmalloc(sizeof(urg_t));
        if (g_urg == NULL) {
            vga_print_string("\n[PROC ERROR] sem memoria para a fila urgente!", 0, 39);
            for (;;) __asm__ volatile("cli; hlt");
        }
        memset(g_urg, 0, sizeof(urg_t));
    }
    /* alocacao ANTES do lock: proc_lock nunca chama o heap */
    if (g_idle == NULL) {
        void* m = kmalloc(sizeof(process_t) * SMP_MAX_CPUS + 15);
        g_bsp_idle_stack = (uint8_t*)kmalloc(STACK_SIZE);
        if (!m || !g_bsp_idle_stack) {
            vga_print_string("\n[PROC ERROR] sem memoria para as tarefas idle!", 0, 39);
            for (;;) __asm__ volatile("cli; hlt");
        }
        g_idle = (process_t*)(((uintptr_t)m + 15) & ~(uintptr_t)15);
    }

    uint64_t f = klock_acquire_irqsave(&proc_lock);

    head = NULL;
    foreground_process = NULL;
    g_bsp = cpu_actual();

    for (int i = 0; i < SMP_MAX_CPUS; i++) {
        process_t* t = &g_idle[i];
        g_current[i] = NULL;
        g_prev[i]    = NULL;
        g_sw_real[i] = 0;

        memset(t, 0, sizeof(process_t));
        strncpy(t->name, "idle", MAX_PROCESS_NAME - 1);
        t->cpu       = i;
        t->privilege = RING0;
        t->state     = PROCESS_READY;
        t->cr3       = read_cr3() & ~0xFFFULL;
        *(uint32_t*)&t->fpu_context[24] = 0x1F80;   /* MXCSR */
        *(uint16_t*)&t->fpu_context[0]  = 0x037F;   /* FCW   */
    }

    /* o idle dos APs adopta o contexto de arranque; o do BSP precisa
       de um frame proprio (o BSP nao tem stack de AP) */
    {
        uint64_t top = (uint64_t)(g_bsp_idle_stack + STACK_SIZE) & ~15ULL;
        interrupt_frame_t* fr =
            (interrupt_frame_t*)(top - sizeof(interrupt_frame_t));
        memset(fr, 0, sizeof(interrupt_frame_t));
        fr->rip    = (uint64_t)idle_loop;
        fr->cs     = GDT_KERNEL_CODE;
        fr->ss     = GDT_KERNEL_DATA;
        fr->rflags = 0x202;
        fr->rsp    = top - 8;
        g_idle[g_bsp].stack_top = (uint64_t)fr;
        g_idle[g_bsp].stack_mem = g_bsp_idle_stack;
    }

    next_pid = 1;
    g_exec_pending_flag = 0;
    g_last_exec_pid = 0;

    klock_release_irqrestore(&proc_lock, f);
}

/* ============================================================================
   [4] INFO DA PILHA PARA O RING 3
============================================================================ */

int proc_get_stack_info(sys_stack_info_t* out) {
    if (!out) return 0;

    uint64_t f = klock_acquire_irqsave(&proc_lock);
    process_t* p = get_current_process();
    if (!p) {
        klock_release_irqrestore(&proc_lock, f);
        return 0;
    }
    out->pages         = p->stack_pages;
    out->growth_faults = p->stack_growth_faults;
    out->mapped_bottom = p->stack_mapped_bottom;
    out->max_bytes     = USER_STACK_MAX_BYTES;
    klock_release_irqrestore(&proc_lock, f);

    return 1;
}

/* ============================================================================
   [5] DYNAMIC STACK GROWTH
   
   SEM proc_lock (invariante do dono). pmm/vmm tomam os seus locks.
   Quatro guardas em O(1) antes de alocar: faixa, crescimento,
   proximidade ao RSP e orcamento.
============================================================================ */

int stack_try_grow(process_t* p, uint64_t fault_addr, uint64_t fault_rsp) {
    if (!p) return 0;
    if (p->privilege != RING3) return 0;

    if (p->stack_mapped_bottom == 0) {
        p->stack_mapped_bottom = USER_STACK_TOP - USER_STACK_INIT_BYTES;
        p->stack_pages = USER_STACK_INIT_PAGES;
    }

    if (!STACK_ADDR_IN_RANGE(fault_addr))   return 0;
    if (!STACK_IS_GROWTH(p, fault_addr))    return 0;
    if (!STACK_NEAR_RSP(fault_addr, fault_rsp)) return 0;
    if (!STACK_HAS_BUDGET(p))               return 0;

    uint64_t va = fault_addr & ~0xFFFULL;

    void* phys = pmm_alloc_block();
    if (!phys) return 0;

    if (!vmm_map_user(p->cr3, va, (uint64_t)phys)) {
        pmm_free_block(phys);
        return 0;
    }

    /* zera com o CR3 do dono, restaurando no fim */
    {
        uint64_t alvo  = p->cr3 & ~0xFFFULL;
        uint64_t antes = read_cr3() & ~0xFFFULL;
        if (antes != alvo) write_cr3(alvo);
        memset((void*)va, 0, 4096);
        if (antes != alvo) write_cr3(antes);
    }

    p->stack_mapped_bottom = va;
    p->stack_pages++;
    p->stack_growth_faults++;

    return 1;
}

/* Consultado pelo DSG.ELF / shell. Nao e' chamado pelo kernel. */
void stack_report(process_t* p) {
    if (!p) return;
    char n[24];
    vga_print_string("[STACK] pid=", 0, 39);
    int_to_string((int)p->pid, n); vga_print_string(n, 0, 39);
    vga_print_string(" ", 0, 39);
    vga_print_string(p->name, 0, 39);
    vga_print_string(" bottom=", 0, 39);
    hex_to_string((uintptr_t)p->stack_mapped_bottom, n); vga_print_string(n, 0, 39);
    vga_print_string(" paginas=", 0, 39);
    int_to_string((int)p->stack_pages, n); vga_print_string(n, 0, 39);
    vga_print_string(" crescimentos=", 0, 39);
    int_to_string((int)p->stack_growth_faults, n); vga_print_string(n, 0, 39);
    vga_print_string("\n", 0, 39);
}

/* ============================================================================
   [6] LISTAGEM (ps)
   
   Snapshot sob o lock, impressao FORA: escrever no VGA com o lock
   tomado e IRQs desligadas bloqueia os outros CPUs.
============================================================================ */

typedef struct {
    uint64_t pid;
    uint64_t cr3;
    uint64_t rip;
    char     name[16];
    uint32_t state;
    uint32_t ring;
    uint32_t flags;   /* bit0 = corrente em algum CPU, bit1 = stack invalida */
} proc_snap_t;

void list_processes(void) {
    proc_snap_t* snap = NULL;
    volatile int n = 0;

    K_TRY {
        snap = (proc_snap_t*)kmalloc(sizeof(proc_snap_t) * MAX_PROCESSES);
        if (!snap) {
            vga_print_string("\n[PROC] sem memoria para o snapshot\n", 0, 39);
        } else {
            uint64_t f = klock_acquire_irqsave(&proc_lock);
            process_t* curr = head;
            uint32_t guard = 0;

            while (curr != NULL && n < MAX_PROCESSES && guard < MAX_PROCESSES) {
                guard++;
                proc_snap_t* s = &snap[n];

                s->pid   = curr->pid;
                s->cr3   = curr->cr3;
                s->state = (uint32_t)curr->state;
                s->flags = 0;
                s->rip   = 0;
                s->ring  = 0;

                for (int i = 0; i < 15; i++) {
                    s->name[i] = curr->name[i];
                    if (curr->name[i] == '\0') break;
                }
                s->name[15] = '\0';

                /* so' le o frame se o processo NAO estiver vivo em
                   nenhum CPU: a pilha de um processo a correr muda */
                if (em_execucao(curr)) {
                    s->flags |= 1u;
                } else {
                    interrupt_frame_t* fr = (interrupt_frame_t*)curr->stack_top;
                    if ((uint64_t)fr > 0xFFFF800000000000ULL ||
                        (uint64_t)fr < 0x100000) {
                        s->flags |= 2u;
                    } else {
                        s->rip  = fr->rip;
                        s->ring = (uint32_t)(fr->cs & 0x03);
                    }
                }

                n++;
                if (curr->next == curr) break;
                curr = curr->next;
            }
            klock_release_irqrestore(&proc_lock, f);
        }
    }
    K_EXCEPT {
        vga_print_string("\n[PROC Error] Falha ao listar processos!", 0, 39);
        n = 0;
    }
    K_END_TRY

    if (snap && n > 0) {
        term_color = 0xFFFF00;
        terminal_print("\nPID  NAME          STATE       RING  RIP                CR3\n");
        terminal_print("---------------------------------------------------------------------------\n");
        term_color = 0xFFFFFFFF;

        for (int i = 0; i < n; i++) {
            proc_snap_t* s = &snap[i];

            draw_dec(term_cursor_x, term_cursor_y, s->pid, term_color);

            term_cursor_x = 45;
            if (s->name[0] >= 32 && s->name[0] <= 126) terminal_print(s->name);
            else terminal_print("Unknown");

            term_cursor_x = 140;
            if (s->state == PROCESS_RUNNING) {
                term_color = 0x00FF00; terminal_print("Running ");
            } else if (s->state == PROCESS_READY) {
                term_color = 0xCCCCCC; terminal_print("Ready   ");
            } else if (s->state == PROCESS_SLEEPING) {
                term_color = 0xFFFF00; terminal_print("Sleeping");
            } else {
                term_color = 0xFF0000; terminal_print("Zombie  ");
            }
            term_color = 0xFFFFFFFF;

            term_cursor_x = 250;
            if (s->flags & 1u) {
                terminal_print("R0    [CURRENT]");
                term_cursor_x += 160;
            } else if (s->flags & 2u) {
                terminal_print("R?    Invalid Stack");
                term_cursor_x += 160;
            } else {
                terminal_print("R");
                draw_dec(term_cursor_x, term_cursor_y, s->ring,
                         (s->ring == 3 ? 0x00FF00 : 0xFFFFFF));
                term_cursor_x += 20;
                draw_hex(term_cursor_x, term_cursor_y, s->rip, 0xAAAAAA);
                term_cursor_x += 150;
            }

            draw_hex(term_cursor_x, term_cursor_y, s->cr3, 0x00AAAA);
            terminal_print("\n");
        }

        extern int refresh_screen;
        refresh_screen = 1;
    }

    if (snap) kfree(snap);
}

/* ============================================================================
   [7] CRIACAO DE PROCESSOS
   
   ESTRATEGIA SMP (v4.8 - BALANCEAMENTO AUTOMATICO):
   1. Ring 0 (Kernel): Sempre no BSP (CPU 0).
      Motivo: Drivers e FS nao sao reentrantes em todos os nucleos ainda.
   
   2. Ring 3 (Apps): Round-Robin entre TODOS os CPUs online (0..N-1).
      Motivo: Distribuir a carga de interface, jogos e calculo igualmente.
      Exemplo com 4 CPUs:
        App A -> CPU 0
        App B -> CPU 1
        App C -> CPU 2
        App D -> CPU 3
        App E -> CPU 0 ...
============================================================================ */

/* ---------------------------------------------------------------------------
   [SMP] CPU MENOS CARREGADO
   p->cpu muda durante uma syscall (o processo vai ao BSP), por isso o CPU
   de origem fica guardado logo a seguir ao PCB.
--------------------------------------------------------------------------- */
#define CPU_AUTO  (-1)
#define CASA(p)   (*(int*)((process_t*)(p) + 1))

/* chamar com o proc_lock tomado.
   nota = uso medido do CPU (0..1000) + 150 por programa aberto nele.
   Ganha a menor. Os 150 contam os programas ainda nao medidos.
   O BSP nao e' medido (as tarefas do kernel fazem-no parecer sempre
   cheio): vale 500 fixos + 1 programa a mais pelos drivers. */
#define NOTA_PROGRAMA  100 // original 150 decer para 100 ficar balanciado.
#define NOTA_BSP       500

static int cpu_menos_carregado(void) {
    int n = smp_online_count();
    if (n > SMP_MAX_CPUS) n = SMP_MAX_CPUS;
    int prog[SMP_MAX_CPUS];
    int total = 0;
    for (int i = 0; i < SMP_MAX_CPUS; i++) prog[i] = 0;

    for (process_t* p = head; p != NULL; p = p->next) {
        if (p->privilege != RING3 || p->state == PROCESS_ZOMBIE) continue;
        int c = CASA(p);
        if (c >= 0 && c < n) { prog[c]++; total++; }
    }
    for (int c = 0; c < n; c++) {
        g_urg->vis_prog[c] = prog[c];
        g_urg->vis_uso[c]  = g_urg->total[c]
            ? (int)(g_urg->ocup[c] * 100 / g_urg->total[c]) : 0;
    }
    if (total == 0) return g_bsp;          /* o primeiro e' o Explorer */

    int melhor = g_bsp;
    int menor  = 0x7FFFFFFF;
    for (int c = 0; c < n; c++) {
        int nota = prog[c] * NOTA_PROGRAMA;
        if (c == g_bsp)             nota += NOTA_BSP + NOTA_PROGRAMA;
        else if (g_urg->total[c])   nota += (int)(g_urg->ocup[c] * 1000 / g_urg->total[c]);
        if (nota < menor) { menor = nota; melhor = c; }
    }
    return melhor;
}

/* [CARGA] o que cada CPU tinha ANTES de entrar o novo programa:
   uso medido e, entre parenteses, programas abertos. Chamar sem lock. */
#if PROC_TRACE
static void mostrar_carga(int escolhido) {
    int n = smp_online_count();
    if (n > SMP_MAX_CPUS) n = SMP_MAX_CPUS;
    char t[24];
    vga_print_string("\n[CARGA]", 0, 39);
    for (int c = 0; c < n; c++) {
        vga_print_string(" cpu", 0, 39);
        int_to_string(c, t); vga_print_string(t, 0, 39);
        vga_print_string("=", 0, 39);
        if (c == g_bsp) {
            vga_print_string("fixo", 0, 39);      /* o BSP nao e' medido */
        } else {
            int_to_string(g_urg->vis_uso[c], t); vga_print_string(t, 0, 39);
            vga_print_string("%", 0, 39);
        }
        vga_print_string("(", 0, 39);
        int_to_string(g_urg->vis_prog[c], t); vga_print_string(t, 0, 39);
        vga_print_string(")", 0, 39);
    }
    vga_print_string(" -> cpu", 0, 39);
    int_to_string(escolhido, t); vga_print_string(t, 0, 39);
}
#endif

uint64_t create_process(void (*entry_point)(), int privilege_level,
                        const char* name, uint64_t cr3) {
    /* Ring 0 fica no BSP; ring 3 vai para o CPU com menos programas */
    int cpu = g_bsp;
    if (privilege_level == RING3 && smp_online_count() > 1) cpu = CPU_AUTO;
    return create_process_on(cpu, entry_point, privilege_level, name, cr3);
}

uint64_t create_process_on(int cpu, void (*entry_point)(), int privilege_level,
                           const char* name, uint64_t cr3) {
    /* Validacao basica do nucleo pedido */
    if (cpu != CPU_AUTO && (cpu < 0 || cpu >= SMP_MAX_CPUS)) return (uint64_t)-1;
    if (cpu >= smp_online_count()) cpu = g_bsp; /* Fallback se pedir CPU offline */

    uint64_t created_pid = (uint64_t)-1;

    /* Ponteiros volatile para segurança dentro do K_TRY */
    void* volatile raw          = NULL;
    void* volatile kernel_stack = NULL;
    process_t* volatile np      = NULL;
    volatile int publicado      = 0;

    K_TRY {
        /* 1. Alocacao do PCB (Process Control Block) */
        raw = kmalloc(sizeof(process_t) + 15 + sizeof(int));
        if (!raw) {
            vga_print_string("\n[PROC ERROR] Falha ao alocar PCB!", 0, 39);
        } else {
            /* Alinhamento a 16 bytes para FPU/SSE */
            np = (process_t*)(((uintptr_t)raw + 15) & ~0xFULL);
            memset(np, 0, sizeof(process_t));
            
            np->raw_mem_ptr = (uint64_t)raw;
            np->cpu         = cpu;  /* AFINIDADE: Este processo pertence a este CPU */

            /* 2. Contexto Inicial */
            np->fs.dev_id      = 0;
            np->fs.dir_cluster = 2; /* Root dir */
            np->fs.valido      = 0;
            
            /* Dynamic Stack Growth (DSG) inicial */
            if (privilege_level == RING3) {
                np->stack_mapped_bottom = USER_STACK_TOP - USER_STACK_INIT_BYTES;
                np->stack_pages         = USER_STACK_INIT_PAGES;
            }
            
            /* FPU/SSE State (MXCSR e FCW padrao) */
            memset(np->fpu_context, 0, 512);
            *(uint32_t*)&np->fpu_context[24] = 0x1F80; 
            *(uint16_t*)&np->fpu_context[0]  = 0x037F; 

            strncpy(np->name, name, MAX_PROCESS_NAME - 1);
            np->name[MAX_PROCESS_NAME - 1] = '\0';
            np->privilege     = privilege_level;
            np->state         = PROCESS_READY;
            np->is_foreground = 0;
            
            /* CR3: Usa o fornecido (novo PML4 do ELF) ou herda o do Kernel */
            np->cr3 = (cr3 == 0) ? (read_cr3() & ~0xFFFULL) : (cr3 & ~0xFFFULL);

            /* 3. Pilha de Kernel */
            kernel_stack = kmalloc(STACK_SIZE);
            if (!kernel_stack) {
                vga_print_string("\n[PROC ERROR] Falha ao alocar Kernel Stack!", 0, 39);
                kfree(raw);
                raw = NULL; np = NULL;
            } else {
                np->stack_mem = kernel_stack;

                /* Prepara o frame de interrupcao falso no topo da pilha */
                uint64_t kstack_top = (uint64_t)((uint8_t*)kernel_stack + STACK_SIZE) & ~15ULL;
                interrupt_frame_t* frame = (interrupt_frame_t*)(kstack_top - sizeof(interrupt_frame_t));
                
                memset(frame, 0, sizeof(interrupt_frame_t));
                frame->rflags = 0x202; /* IF=1 (Interrupcoes ativadas) */
                frame->rip    = (uint64_t)entry_point;

                int priv_ok = 1;

                /* Configura segmentos (CS/SS) e ponteiro de pilha (RSP) conforme o Ring */
                if (privilege_level == RING3) {
                    frame->cs  = GDT_USER_CODE   | 3;
                    frame->ss  = GDT_USER_DATA   | 3;
                    frame->rsp = USER_STACK_TOP; /* Pilha de usuario la em cima (0x7FFF...) */
                } else if (privilege_level == RING0) {
                    frame->cs  = GDT_KERNEL_CODE;
                    frame->ss  = GDT_KERNEL_DATA;
                    /* A ABI C espera rsp%16 == 8 a' entrada de uma funcao (como
                       depois de um call). Alinhado a 16, o codigo SSE (movaps)
                       da tarefa da' #GP. */
                    frame->rsp = kstack_top - 8;
                } else {
                    vga_print_string("\n[PROC ERROR] Privilegio invalido!", 0, 39);
                    kfree(kernel_stack); kfree(raw);
                    kernel_stack = NULL; raw = NULL; np = NULL;
                    priv_ok = 0;
                }

                if (priv_ok) {
                    np->stack_top = (uint64_t)frame;

                    /* Resolve o PID do pai ANTES de trancar (evita MMIO lento com lock) */
                    process_t* me = get_current_process();

                    /* ==== SECCAO CRITICA (LOCK) ==== */
                    uint64_t f = klock_acquire_irqsave(&proc_lock);
                    
                    /* Verifica limite global de processos */
                    int cheio = (count_locked() >= MAX_PROCESSES);
                    
                    if (!cheio) {
                        /* escolhe e insere sob o mesmo lock */
                        if (cpu == CPU_AUTO) cpu = cpu_menos_carregado();
                        np->cpu        = cpu;
                        CASA(np)       = cpu;

                        np->pid        = next_pid++;
                        np->parent_pid = me ? me->pid : 0;
                        
                        /* Insere na lista ligada global */
                        np->next       = head;
                        head           = np;
                        
                        /* Se for o primeiro processo deste CPU, ja fica como current */
                        if (cpu == g_bsp && g_current[g_bsp] == NULL) {
                            g_current[g_bsp] = np;
                        }
                        
                        created_pid = np->pid;
                    }
                    
                    klock_release_irqrestore(&proc_lock, f);
                    /* ==== FIM SECCAO CRITICA ==== */

                    if (cheio) {
                        vga_print_string("\n[PROC] Limite MAX_PROCESSES atingido!\n", 0, 39);
                        kfree(kernel_stack); kfree(raw);
                        created_pid = (uint64_t)-1;
                    } else {
                        publicado = 1;
                        
#if PROC_TRACE
                        /* Log de diagnostico */
                        char n[24];
                        vga_print_string("\n[PROC] criado pid=", 0, 39);
                        int_to_string((int)created_pid, n); vga_print_string(n, 0, 39);
                        
                        vga_print_string(" ring=", 0, 39);
                        int_to_string(privilege_level, n); vga_print_string(n, 0, 39);
                        
                        vga_print_string(" cpu=", 0, 39);
                        int_to_string(cpu, n); vga_print_string(n, 0, 39);
                        
                        vga_print_string(" ", 0, 39);
                        vga_print_string(np->name, 0, 39);
                        if (privilege_level == RING3 && smp_online_count() > 1)
                            mostrar_carga(cpu);
#endif
                    }
                }
            }
        }
    }
    K_EXCEPT {
        vga_print_string("\n[PROC CRITICAL] Excecao em create_process!", 0, 39);
        /* Limpeza de emergencia se falhou antes de publicar */
        if (!publicado) {
            if (kernel_stack) kfree(kernel_stack);
            if (raw)          kfree(raw);
        }
        created_pid = (uint64_t)-1;
    }
    K_END_TRY

    return created_pid;
}

/* ============================================================================
   [8] ESCALONADOR
   
   Corre no IRQ do timer (IF=0 pelo interrupt gate) ou por software.
   Um so' caminho para todos os CPUs.
   
   O lock e' largado ANTES de devolver o novo RSP: o retorno faz pop dos
   registos de OUTRA pilha, e o unlock tem de correr na pilha do chamador.
   
   Nao chama heap/pmm/vmm: write_cr3, fxsave/fxrstor e tss_set_stack nao
   tomam locks.
============================================================================ */

/* p ainda corre, ou a sua pilha ainda esta em uso, noutro CPU? */
static int noutro_cpu(const process_t* p, int me) {
    for (int i = 0; i < SMP_MAX_CPUS; i++) {
        if (i == me) continue;
        if (g_current[i] == p ||
            __atomic_load_n(&g_prev[i], __ATOMIC_ACQUIRE) == p) return 1;
    }
    return 0;
}

/* [SMP] muda o processo ACTUAL para outro CPU. Regressa ja' la'. */
void proc_mover(process_t* p, int cpu) {
    uint64_t f = klock_irq_save();
    uint64_t g = klock_acquire_irqsave(&proc_lock);
    p->cpu = cpu;
    klock_release_irqrestore(&proc_lock, g);
    force_reschedule();
    klock_irq_restore(f);
}

uint64_t schedule(uint64_t current_rsp) {
    if (head == NULL) return current_rsp;

    uint64_t next_rsp = current_rsp;
    int me = cpu_actual();          /* FORA do K_TRY: fiavel apos longjmp */

    uint64_t f = klock_acquire_irqsave(&proc_lock);

    K_TRY {
        /* ---- 1. acorda os que dormem ---- */
        process_t* scan = head;
        uint32_t scan_guard = 0;
        while (scan != NULL && scan_guard < MAX_PROCESSES) {
            scan_guard++;
            if (scan->state == PROCESS_SLEEPING &&
                system_ticks >= scan->wake_up_time) {
                scan->state = PROCESS_READY;
            }
            if (scan->next == scan) break;
            scan = scan->next;
        }

        /* ---- 2. salva o contexto deste CPU ---- */
        process_t* cur = g_current[me];
        if (cur == NULL && me != g_bsp) cur = &g_idle[me];

        /* [CARGA] o intervalo desde a ultima amostra foi de 'cur'.
           pid 0 = idle. Fica 63/64 por amostra (~0,6 s a 100 Hz). */
        {
            uint64_t agora = klock_tsc();
            uint64_t dt = g_urg->tsc[me] ? agora - g_urg->tsc[me] : 0;
            g_urg->tsc[me]    = agora;
            g_urg->ocup[me]  -= g_urg->ocup[me] >> 6;
            g_urg->total[me] -= g_urg->total[me] >> 6;
            g_urg->total[me] += dt;
            if (cur != NULL && cur->pid != 0) g_urg->ocup[me] += dt;
        }

        if (cur != NULL) {
            cur->stack_top = current_rsp;
            if (cur->state > PROCESS_ZOMBIE) {
                if (((uintptr_t)cur->fpu_context & 0xF) == 0)
                    __asm__ volatile("fxsave %0" : "=m" (cur->fpu_context));
            }
            if (cur->state == PROCESS_RUNNING) cur->state = PROCESS_READY;
        }

        /* ---- 3. round-robin entre os READY DESTE CPU ----
           A afinidade e' a guarda anti double-run: o estado RUNNING e'
           a reclamacao, feita sob o lock. */
        process_t* next_proc = NULL;
        if (g_urg->seguidos[me] < URG_SEGUIDOS_MAX) next_proc = tirar_urgente(me);

        if (next_proc != NULL) {
            g_urg->atual[me] = 1;
            g_urg->seguidos[me]++;
        } else {
            /* o rodizio continua de onde ELE parou, nao do urgente */
            process_t* p = head;
            for (process_t* q = head; q != NULL; q = q->next) {
                if (q->pid == g_urg->rr_pid[me]) { p = q->next ? q->next : head; break; }
            }
            for (uint32_t v = 0; p != NULL && v <= MAX_PROCESSES; v++) {
                if (p->cpu == me && p->state == PROCESS_READY && !noutro_cpu(p, me)) {
                    next_proc = p; break;
                }
                p = p->next ? p->next : head;
            }
            g_urg->atual[me] = 0;
            g_urg->seguidos[me] = 0;
            if (next_proc != NULL) g_urg->rr_pid[me] = next_proc->pid;
        }
        if (next_proc == NULL) next_proc = &g_idle[me];

        /* ---- 4. prepara o contexto seleccionado ----
           next_proc, nao current_process: cada leitura de
           current_process resolve o indice pelo LAPIC (VM-exit). */
        g_prev[me]    = cur;
        g_current[me] = next_proc;
        next_proc->state = PROCESS_RUNNING;
        if (next_proc != cur) g_sw_real[me]++;

        uint64_t next_cr3 = next_proc->cr3 & ~0xFFFULL;
        if (next_cr3 != 0 && (read_cr3() & ~0xFFFULL) != next_cr3)
            write_cr3(next_cr3);

        if (((uintptr_t)next_proc->fpu_context & 0xF) == 0)
            __asm__ volatile("fxrstor %0" : : "m" (next_proc->fpu_context));

        if (next_proc->stack_mem != NULL) {
            uint64_t kstack =
                (uint64_t)((uint8_t*)next_proc->stack_mem + STACK_SIZE);
            tss_set_stack(kstack);
        }

        next_rsp = next_proc->stack_top;
    }
    K_EXCEPT {
        vga_print_string("\n[PROC CRITICAL] Excecao no Schedule! Mantendo stack atual.", 0, 39);
        next_rsp = current_rsp;
    }
    K_END_TRY

    klock_release_irqrestore(&proc_lock, f);

    sched_switch_begin();
    return next_rsp;
}

/* ============================================================================
   [9] ENCERRAMENTO
   
   Marca ZOMBIE sob o lock, larga o lock e so' entao cede a CPU.
============================================================================ */

void terminate_current_process(void) {
    char nome[MAX_PROCESS_NAME];
    volatile int pode = 0;
    process_t* volatile alvo = NULL;   /* volatile: lido apos K_END_TRY */

    nome[0] = '\0';

    uint64_t f = klock_acquire_irqsave(&proc_lock);
    K_TRY {
        process_t* me = get_current_process();
        if (me == NULL || me->pid <= 1) {
            pode = 0;
        } else {
            alvo = me;
            alvo->state = PROCESS_ZOMBIE;
            for (int i = 0; i < MAX_PROCESS_NAME - 1; i++) {
                nome[i] = alvo->name[i];
                if (alvo->name[i] == '\0') break;
            }
            nome[MAX_PROCESS_NAME - 1] = '\0';
            pode = 1;
        }
    }
    K_EXCEPT {
        vga_print_string("\n[PROC Fault] Excecao em terminate_current_process!", 0, 39);
        pode = 0;
    }
    K_END_TRY
    klock_release_irqrestore(&proc_lock, f);

    if (!pode) {
        proc_print("\n[Erro] Tentativa de fechar processo vital do Kernel!\n");
        return;
    }

#if PROC_TRACE
    proc_print("\n[Kernel] Processo isolado para descarte: ");
    proc_print(nome);
    proc_print("\n");
#else
    (void)nome;
#endif

    /* lock JA' largado: o schedule pode toma-lo */
    force_reschedule();

    /* sem cli: o tick acorda este CPU e o escalonador entrega outro
       processo. Com cli o nucleo ficava perdido para sempre. */
    while (1) { __asm__ volatile("sti; hlt"); }
}

/* ============================================================================
   [10] LIMPEZA DE ZUMBIS
   
   fase 1 (com lock): desencaixa para uma cadeia privada, so' ponteiros
   fase 2 (sem lock): liberta tabelas de paginas, stack e PCB
============================================================================ */

void process_cleanup_zombies(void) {
    if (sched_switch_in_flight()) return;   /* tenta na proxima ronda */

    process_t* volatile vitimas = NULL;
    uint64_t kernel_cr3 = read_cr3() & ~0xFFFULL;

    uint64_t f = klock_acquire_irqsave(&proc_lock);
    K_TRY {
        process_t* curr = head;
        process_t* prev = NULL;
        uint32_t guard = 0;

        while (curr != NULL && guard < MAX_PROCESSES) {
            guard++;

            int deve_apagar = (curr->state == PROCESS_ZOMBIE) &&
                              !em_uso(curr) &&
                              (curr->pid > 1);

            if (!deve_apagar) {
                prev = curr;
                curr = curr->next;
            } else {
                process_t* proximo = curr->next;

                if (proximo == curr) {        /* auto-loop: corta tudo */
                    head = NULL;
                    proximo = NULL;
                } else if (prev == NULL) {
                    head = proximo;
                } else {
                    prev->next = proximo;
                }

                curr->next = vitimas;
                vitimas = curr;
                curr = proximo;
                /* prev mantem-se */
            }
        }
    }
    K_EXCEPT {
        vga_print_string("\n[PROC Fault] Excecao ao desencaixar zumbis!", 0, 39);
    }
    K_END_TRY
    klock_release_irqrestore(&proc_lock, f);

    while (vitimas != NULL) {
        process_t* v = vitimas;
        vitimas = v->next;
        v->next = NULL;

        if (v->cr3 != 0 && (v->cr3 & ~0xFFFULL) != kernel_cr3)
            elf_unload_failed_pml4((uint64_t*)(v->cr3 & ~0xFFFULL));

        if (v->stack_mem != NULL) {
            kfree(v->stack_mem);
            v->stack_mem = NULL;
        }
        if (v->raw_mem_ptr != 0) kfree((void*)(uintptr_t)v->raw_mem_ptr);
        else                     kfree(v);
    }
}

/* ============================================================================
   [11] KILL
============================================================================ */

int kill_process(uint64_t pid) {
    if (pid <= 3) {
        proc_print("\n[Kernel Erro] Tentativa de matar processo vital ou protegido!\n");
        return -1;
    }

    volatile int result = -1;
    volatile int sou_eu = 0;
    char nome[MAX_PROCESS_NAME];
    nome[0] = '\0';

    uint64_t f = klock_acquire_irqsave(&proc_lock);
    K_TRY {
        process_t* target = find_locked(pid);

        if (target == NULL) {
            result = -1;
        } else if (target->state == PROCESS_ZOMBIE) {
            result = 0;
        } else {
            target->state = PROCESS_ZOMBIE;

            for (int i = 0; i < MAX_PROCESS_NAME - 1; i++) {
                nome[i] = target->name[i];
                if (target->name[i] == '\0') break;
            }
            nome[MAX_PROCESS_NAME - 1] = '\0';

            if (target->is_foreground) {
                process_t* pai = find_locked(target->parent_pid);
                if (pai) {
                    pai->is_foreground = 1;
                    foreground_process = pai;
                }
            }

            sou_eu = (target == get_current_process());
            result = 0;
        }
    }
    K_EXCEPT {
        vga_print_string("\n[PROC Fault] Excecao capturada em kill_process!", 0, 39);
        result = -1;
        sou_eu = 0;
    }
    K_END_TRY
    klock_release_irqrestore(&proc_lock, f);

#if PROC_TRACE
    if (result == 0 && nome[0]) {
        proc_print("\n[Kernel] Processo finalizado via SYS_KILL: ");
        proc_print(nome);
        proc_print("\n");
    }
#else
    (void)nome;
#endif

    /* lock JA' largado */
    if (sou_eu) {
        force_reschedule();
        while (1) { __asm__ volatile("sti; hlt"); }
    }
    if (result == 0) force_reschedule();

    return (int)result;
}

/* ============================================================================
   [12] CEDER A CPU E DORMIR
============================================================================ */

void force_reschedule(void) {
#if FORCE_YIELD_VEC
    /* yield puro: sem tick, sem EOI. Requer gate 0xF3 na IDT. */
    __asm__ volatile("int $0xF3");
#else
    if (cpu_actual() == g_bsp) __asm__ volatile("int $0x20");
    else                       __asm__ volatile("int $0xF0");
#endif
}

void sys_sleep(uint64_t ms) {
    if (ms == 0) return;

    uint64_t hz = timer_get_frequency();
    if (hz == 0) hz = 100;
    uint64_t ticks_to_wait = (ms * hz + 999) / 1000;
    if (ticks_to_wait == 0) ticks_to_wait = 1;

    volatile int dormiu = 0;

    uint64_t f = klock_acquire_irqsave(&proc_lock);
    K_TRY {
        process_t* me = get_current_process();
        if (me != NULL && me->state != PROCESS_ZOMBIE) {
            me->wake_up_time = timer_get_ticks() + ticks_to_wait;
            me->state = PROCESS_SLEEPING;
            dormiu = 1;
        }
    }
    K_EXCEPT {
        vga_print_string("\n[PROC Fault] Excecao em sys_sleep!", 0, 39);
        dormiu = 0;
    }
    K_END_TRY
    klock_release_irqrestore(&proc_lock, f);

    /* lock JA' largado: o schedule precisa dele */
    if (dormiu) force_reschedule();
}

/* ============================================================================
   [13] ACESSORES E SYSCALLS
============================================================================ */

process_t* find_process_by_pid(uint64_t pid) {
    process_t* found = NULL;

    uint64_t f = klock_acquire_irqsave(&proc_lock);
    K_TRY { found = find_locked(pid); }
    K_EXCEPT { found = NULL; }
    K_END_TRY
    klock_release_irqrestore(&proc_lock, f);

    return found;
}

/* Chamado por sched_switch_done(): este CPU ja' abandonou a pilha
   anterior, o processo antigo pode ser libertado.
   Store de ponteiro alinhado e' atomico em x86_64; a corrida com
   em_uso() e' benigna (ve o valor antigo = adia, ou NULL = correcto). */
void sched_prev_retire(int cpu) {
    if (cpu < 0 || cpu >= SMP_MAX_CPUS) return;
    process_t* old = g_prev[cpu];
    if (old == NULL || g_urg == NULL) return;
    /* ler o destino ANTES de largar a referencia */
    int dest = (old != g_current[cpu] && old->state == PROCESS_READY)
             ? old->cpu : cpu;
    __atomic_store_n(&g_prev[cpu], NULL, __ATOMIC_RELEASE);
    if (dest == cpu) return;
    smp_percpu_t* pc = smp_percpu(dest);
    if (pc == NULL) return;
#if SMP_IPI_SYSCALL
    uint64_t f = klock_acquire_irqsave(&proc_lock);
    if (g_urg->fim[dest] - g_urg->ini[dest] < FILA_URG)
        g_urg->fila[dest][g_urg->fim[dest]++ % FILA_URG] = old;
    klock_release_irqrestore(&proc_lock, f);
    lapic_send_fixed((uint8_t)pc->apic_id, VEC_URGENTE);
#else
    if (dest != g_bsp) lapic_send_fixed((uint8_t)pc->apic_id, 0xF0);
#endif
}

/* IPI VEC_URGENTE (stub isr_resched). No BSP nao interrompe um urgente
   que ja' esteja a ser atendido: o proximo espera na fila. */
uint64_t sched_ipi_handler(uint64_t rsp) {
    int me = cpu_actual();
    lapic_eoi();
    if (g_urg == NULL) return rsp;
    if (me == g_bsp && g_urg->atual[me]) return rsp;
    return schedule(rsp);
}

process_t* get_cpu_current_process(int cpu) {
    return (cpu >= 0 && cpu < SMP_MAX_CPUS) ? g_current[cpu] : NULL;
}

process_t* get_current_process(void) {
    return g_current[cpu_actual()];
}

uint64_t get_current_pid(void) {
    process_t* p = get_current_process();
    return p ? p->pid : 0;
}

uint64_t sys_get_param(uint64_t id) {
    uint64_t r = 0;

    uint64_t f = klock_acquire_irqsave(&proc_lock);
    process_t* p = get_current_process();
    switch (id) {
        case 0: r = p ? p->pid : 0; break;
        case 1: r = system_ticks;   break;
        case 2: r = p ? (uint64_t)p->privilege : 0; break;
        case 3: r = p ? p->stack_pages : 0; break;
        case 4: r = p ? p->stack_growth_faults : 0; break;
        case 5: r = p ? p->stack_mapped_bottom : 0; break;
        default: r = 0; break;
    }
    klock_release_irqrestore(&proc_lock, f);

    return r;
}

int sys_set_param(uint64_t id, uint64_t value) {
    switch (id) {
        case 100:
            global_ui_color = (uint32_t)value;
            return 0;
        default:
            return -1;
    }
}

/* ============================================================================
   [14] LISTA PARA O TASK MANAGER
   
   kmalloc ANTES do lock, snapshot SOB o lock, copia e kfree DEPOIS.
   A copia usa o CR3 do processo DESTE CPU.
============================================================================ */

int get_process_info_list(TProcessInfo* user_buffer, int max_items) {
    if (!user_buffer || max_items <= 0) return 0;
    if (max_items > 64) max_items = 64;

    volatile int count = 0;
    TProcessInfo* kbuf = NULL;

    K_TRY {
        kbuf = (TProcessInfo*)kmalloc(sizeof(TProcessInfo) * (size_t)max_items);
        if (!kbuf) {
            count = -1;
        } else {
            uint64_t f = klock_acquire_irqsave(&proc_lock);
            process_t* curr = head;
            uint32_t guard = 0;

            while (curr != NULL && count < max_items && guard < MAX_PROCESSES) {
                guard++;

                if (curr->state == PROCESS_ZOMBIE) {
                    if (curr->next == curr) break;
                    curr = curr->next;
                    continue;
                }

                kbuf[count].pid   = curr->pid;
                kbuf[count].state = curr->state;
                kbuf[count].cr3   = curr->cr3;

                for (int i = 0; i < 15; i++) {
                    kbuf[count].name[i] = curr->name[i];
                    if (curr->name[i] == '\0') break;
                }
                kbuf[count].name[15] = '\0';

                count++;
                if (curr->next == curr) break;
                curr = curr->next;
            }
            klock_release_irqrestore(&proc_lock, f);
        }
    }
    K_EXCEPT {
        vga_print_string("\n[PROC Fault] Falha ao montar a lista de processos!", 0, 39);
        count = -1;
    }
    K_END_TRY

    if (kbuf && count > 0) {
        uint64_t antes = read_cr3() & ~0xFFFULL;
        process_t* me  = get_current_process();
        uint64_t alvo  = me ? (me->cr3 & ~0xFFFULL) : antes;

        if (alvo != 0 && antes != alvo) write_cr3(alvo);
        memcpy(user_buffer, kbuf, sizeof(TProcessInfo) * (size_t)count);
        if (alvo != 0 && antes != alvo) write_cr3(antes);
    }

    if (kbuf) kfree(kbuf);
    return (int)count;
}
