/**
 * ============================================================================
 * HEAP DO KERNEL — LISTA DUPLAMENTE LIGADA + SPINLOCK
 * LBF-OS64
   
 * [SMP] A trava antiga estava quebrada para múltiplos CPUs:
 * rflags_salvos era UMA variável global. CPU A guardava os flags,
 * CPU B sobrescrevia-os, A restaurava os flags de B. Resultado:
 * interrupções desligadas para sempre, ou ligadas dentro de uma
 * secção crítica. Agora os flags são locais a cada chamada.
   
 * MEMÓRIA: o heap vive no identity map (páginas de 2 MB), logo
 * virtual == físico em [HEAP_START_SAFE, ENDERECO_MAX). Não há nada
 * a mapear: heap_init reserva a faixa inteira no PMM, para que esses
 * frames não sejam entregues a mais ninguém.
 * ============================================================================
 */

#include "mem/heap.h"
#include "vmm.h"
#include "pmm.h"
#include "spinlock.h"
#include "util/string.h"

typedef struct cabecalho_bloco {
    size_t tamanho;
    int    esta_livre;
    uint32_t padding;
    struct cabecalho_bloco* proximo;
    struct cabecalho_bloco* anterior;
} cabecalho_bloco_t;

static uint64_t heap_atual        = HEAP_START_SAFE;
static uint64_t heap_mapeado_fim  = HEAP_START_SAFE;
static cabecalho_bloco_t* lista_livre_inicio = NULL;
static cabecalho_bloco_t* lista_livre_fim    = NULL;

static klock_t heap_lock = KLOCK_INIT;

#ifndef PAGE_SIZE
#define PAGE_SIZE 4096
#endif

/* ---------------------------------------------------------------------------
   TRAVA — os flags são LOCAIS, devolvidos ao chamador.
   Mantêm-se os nomes antigos para o diff ser legível.
--------------------------------------------------------------------------- */
static inline uint64_t trava_adquirir(void){
    return klock_acquire_irqsave(&heap_lock);
}
static inline void trava_liberar(uint64_t flags){
    klock_release_irqrestore(&heap_lock, flags);
}

/* ---------------------------------------------------------------------------
   EXPANSÃO — chamado SEMPRE com o heap_lock tomado
--------------------------------------------------------------------------- */
static int expandir_heap(size_t necessario){
    if (heap_atual + necessario >= ENDERECO_MAX) return 0;

    /* já mapeado e reservado: só avança a marca */
    while (heap_atual + necessario >= heap_mapeado_fim)
        heap_mapeado_fim += PAGE_SIZE;
    return 1;
}

/* ---------------------------------------------------------------------------
   INIT
--------------------------------------------------------------------------- */
void heap_init(void){
    /* antes do heap_lock; chamar uma só vez, logo após o pmm_init */
    for (uint64_t a = HEAP_START_SAFE; a < ENDERECO_MAX; a += PAGE_SIZE)
        pmm_mark_block((void*)(uintptr_t)a);

    uint64_t f = trava_adquirir();
    if (expandir_heap(PAGE_SIZE)) {
        lista_livre_inicio = (cabecalho_bloco_t*)HEAP_START_SAFE;
        lista_livre_inicio->tamanho    = PAGE_SIZE - sizeof(cabecalho_bloco_t);
        lista_livre_inicio->esta_livre = 1;
        lista_livre_inicio->proximo    = NULL;
        lista_livre_inicio->anterior   = NULL;
        lista_livre_fim = lista_livre_inicio;
        heap_atual = HEAP_START_SAFE + PAGE_SIZE;
    }
    trava_liberar(f);
}

/* ---------------------------------------------------------------------------
   KMALLOC
--------------------------------------------------------------------------- */
void* kmalloc(size_t tamanho){
    if (tamanho == 0) return NULL;
    tamanho = (tamanho + 15) & ~(size_t)15;      /* alinhamento 16 */

    uint64_t f = trava_adquirir();
    cabecalho_bloco_t* atual = lista_livre_inicio;

    while (atual != NULL) {
        if (atual->esta_livre && atual->tamanho >= tamanho) {

            /* parte o bloco se sobrar espaço para outro cabeçalho */
            if (atual->tamanho >= tamanho + sizeof(cabecalho_bloco_t) + 16) {
                cabecalho_bloco_t* novo =
                    (cabecalho_bloco_t*)((uint8_t*)atual
                                         + sizeof(cabecalho_bloco_t) + tamanho);
                novo->tamanho    = atual->tamanho - tamanho
                                   - sizeof(cabecalho_bloco_t);
                novo->esta_livre = 1;
                novo->proximo    = atual->proximo;
                novo->anterior   = atual;

                if (novo->proximo) novo->proximo->anterior = novo;
                else               lista_livre_fim = novo;

                atual->tamanho = tamanho;
                atual->proximo = novo;
            }

            atual->esta_livre = 0;
            trava_liberar(f);
            return (void*)((uint8_t*)atual + sizeof(cabecalho_bloco_t));
        }
        atual = atual->proximo;
    }

    /* nada serve: expande */
    size_t total = sizeof(cabecalho_bloco_t) + tamanho;
    if (!expandir_heap(total)) {
        trava_liberar(f);
        return NULL;
    }

    cabecalho_bloco_t* novo = (cabecalho_bloco_t*)heap_atual;
    novo->tamanho    = tamanho;
    novo->esta_livre = 0;
    novo->proximo    = NULL;
    novo->anterior   = lista_livre_fim;

    if (lista_livre_fim) lista_livre_fim->proximo = novo;
    else                 lista_livre_inicio = novo;

    lista_livre_fim = novo;
    heap_atual += total;

    trava_liberar(f);
    return (void*)((uint8_t*)novo + sizeof(cabecalho_bloco_t));
}

/* ---------------------------------------------------------------------------
   KFREE — com aglutinação dos vizinhos livres
--------------------------------------------------------------------------- */
void kfree(void* ponteiro){
    if (!ponteiro) return;

    uint64_t f = trava_adquirir();

    cabecalho_bloco_t* bloco =
        (cabecalho_bloco_t*)((uint8_t*)ponteiro - sizeof(cabecalho_bloco_t));
    bloco->esta_livre = 1;

    /* funde com o seguinte, se livre e fisicamente contíguo */
    if (bloco->proximo && bloco->proximo->esta_livre) {
        uint8_t* fim_deste = (uint8_t*)bloco
                             + sizeof(cabecalho_bloco_t) + bloco->tamanho;
        if (fim_deste == (uint8_t*)bloco->proximo) {
            bloco->tamanho += sizeof(cabecalho_bloco_t) + bloco->proximo->tamanho;
            bloco->proximo  = bloco->proximo->proximo;
            if (bloco->proximo) bloco->proximo->anterior = bloco;
            else                lista_livre_fim = bloco;
        }
    }

    /* funde com o anterior */
    if (bloco->anterior && bloco->anterior->esta_livre) {
        cabecalho_bloco_t* ant = bloco->anterior;
        uint8_t* fim_ant = (uint8_t*)ant
                           + sizeof(cabecalho_bloco_t) + ant->tamanho;
        if (fim_ant == (uint8_t*)bloco) {
            ant->tamanho += sizeof(cabecalho_bloco_t) + bloco->tamanho;
            ant->proximo  = bloco->proximo;
            if (ant->proximo) ant->proximo->anterior = ant;
            else              lista_livre_fim = ant;
        }
    }

    trava_liberar(f);
}

/* ---------------------------------------------------------------------------
   ESTATÍSTICAS
--------------------------------------------------------------------------- */
void kmalloc_stats(size_t* usado, size_t* livre){
    size_t acc_usado = 0, acc_livre = 0;

    uint64_t f = trava_adquirir();
    cabecalho_bloco_t* atual = lista_livre_inicio;
    while (atual != NULL) {
        if (atual->esta_livre) acc_livre += atual->tamanho;
        else acc_usado += sizeof(cabecalho_bloco_t) + atual->tamanho;
        atual = atual->proximo;
    }
    if (heap_mapeado_fim > heap_atual)
        acc_livre += (size_t)(heap_mapeado_fim - heap_atual);
    trava_liberar(f);

    if (usado) *usado = acc_usado;
    if (livre) *livre = acc_livre;
}

void get_system_memory_info(size_t* used, size_t* free){
    if (used && free) kmalloc_stats(used, free);
}

/* ---------------------------------------------------------------------------
   MEMÓRIA FÍSICA — delegam no PMM (que já tem o seu próprio lock).
   Nenhum destes toma o heap_lock: não há aninhamento.
--------------------------------------------------------------------------- */
uint64_t get_total_memory(void){
    return (uint64_t)pmm_get_total_blocks() * PAGE_SIZE;
}
uint64_t get_free_memory(void){
    return (uint64_t)pmm_get_free_blocks() * PAGE_SIZE;
}
uint64_t get_used_memory(void){
    uint64_t total = get_total_memory();
    uint64_t livre = get_free_memory();
    return (total > livre) ? (total - livre) : 0;
}
