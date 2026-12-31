/**
 * ============================================================================
 * FAT32 COPY / MOVE - v5.3 (PREFIXO DE UNIDADE + VERIFICACAO CORRECTA)
 * ============================================================================
 *
 * ---------------------------------------------------------------------------
 * CORRECOES v5.3 — tres bugs identificados nos logs
 * ---------------------------------------------------------------------------
 * [FIX A] PREFIXO DE UNIDADE NOS CAMINHOS
 *
 *   Log: [XC-2] SRC spc=64 DST spc=1  ->  [R] saida NOT_FOUND
 *   (nem chegou a XC-3)
 *
 *   O caller passa "D:/arq.bin". O contexto cs ja esta na unidade D:,
 *   mas fat32_find_entry_ctx recebia a string com "D:" e procurava um
 *   directorio com esse nome na raiz.
 *
 *   Solucao: xc_strip_dev() remove "X:" e barras iniciais. Aplicado a
 *   TODOS os caminhos antes de resolver, incluindo na verificacao final.
 *
 * [FIX B] VERIFICACAO FINAL USAVA O CAMINHO ORIGINAL
 *
 *   fat32_find_entry_ctx(&cd, dst, &chk) com dst="C:/arq.bin" falhava
 *   mesmo com a copia bem feita -> XC_ERR_VERIFY -> apagava o destino.
 *   O ficheiro desaparecia. Agora usa dst_path (ja normalizado).
 *
 * [FIX C] ENTRADAS LFN ORFAS NO OVERWRITE
 *
 *   xc_publicar_entrada marcava a entrada curta como 0xE5 mas deixava
 *   as entradas LFN anteriores intactas. Ao procurar depois, o nome
 *   longo antigo era reconstruido e apontava para uma entrada apagada.
 *   Agora apaga tambem as entradas LFN imediatamente anteriores.
 *
 * ---------------------------------------------------------------------------
 * MANTIDO
 * ---------------------------------------------------------------------------
 * Contextos independentes origem/destino, geometrias diferentes.
 * Locks nunca em simultaneo: liberta origem antes de tomar destino.
 * Buffers kmalloc, rollback em falha, sonda de heap opcional.
 * ============================================================================
 */

#include "fs/fat32.h"
#include "fs/fat32_logic.h"
#include "fs/fat32_file.h"
#include "fs/fat32_dir.h"
#include "fs/fat32_xcopy.h"
#include "drivers/pd/storage.h"
#include "drivers/video.h"
#include "util/string.h"
#include "mem/heap.h"

extern int storage_read_sectors(uint8_t dev_id, uint32_t lba, uint32_t count, void* buffer);
extern int storage_write_sectors(uint8_t dev_id, uint32_t lba, uint32_t count, const void* buffer);

/* ============================================================================
   INTERRUPTORES DE DIAGNOSTICO
============================================================================ */

#define XCOPY_DIAG      1
#define XCOPY_HEAPCHK   0   /* ligado so para investigar heap */
#define XCOPY_TRACE     1

/* ============================================================================
   [0] HELPERS DE LOG
============================================================================ */

static void xc_dbg(const char* s) {
#if XCOPY_DIAG
    vga_print_string(s, 0, 39);
#else
    (void)s;
#endif
}
static void xc_dbg_n(const char* label, uint32_t v) {
#if XCOPY_DIAG
    char n[24];
    vga_print_string(label, 0, 39);
    int_to_string((int)v, n);
    vga_print_string(n, 0, 39);
#else
    (void)label; (void)v;
#endif
}
static void xc_nl(void) {
#if XCOPY_DIAG
    vga_print_string("\n", 0, 39);
#endif
}
static void xc_hp(const char* s) {
#if XCOPY_HEAPCHK
    vga_print_string(s, 0, 39);
#else
    (void)s;
#endif
}
static void xc_hp_n(const char* label, uint32_t v) {
#if XCOPY_HEAPCHK
    char n[24];
    vga_print_string(label, 0, 39);
    int_to_string((int)v, n);
    vga_print_string(n, 0, 39);
#else
    (void)label; (void)v;
#endif
}
static void xc_hp_h(const char* label, uintptr_t v) {
#if XCOPY_HEAPCHK
    char n[24];
    vga_print_string(label, 0, 39);
    hex_to_string(v, n);
    vga_print_string(n, 0, 39);
#else
    (void)label; (void)v;
#endif
}
static void xc_hp_nl(void) {
#if XCOPY_HEAPCHK
    vga_print_string("\n", 0, 39);
#endif
}
static void xc_tr(const char* s) {
#if XCOPY_TRACE
    vga_print_string(s, 0, 39);
#else
    (void)s;
#endif
}
static void xcopy_msg(const char* m) {
    terminal_print("[XCOPY] ");
    terminal_print(m);
    terminal_print("\n");
}

static inline uint32_t xc_cluster_of(const fat32_directory_entry_t* e) {
    return (((uint32_t)e->cluster_high << 16) | e->cluster_low) & FAT32_CLUSTER_MASK;
}

/* ============================================================================
   [0b] NORMALIZACAO DE CAMINHO — [FIX A]
   
   Remove o prefixo de unidade ("C:", "D:/", "E:\") e as barras iniciais.
   O contexto ja esta na unidade correcta, portanto o prefixo so confunde
   o resolvedor de caminhos.
   
   Exemplos:
     "D:/pasta/arq.bin"  ->  "pasta/arq.bin"
     "C:arq.bin"         ->  "arq.bin"
     "/arq.bin"          ->  "arq.bin"
     "pasta/arq.bin"     ->  "pasta/arq.bin"  (inalterado)
============================================================================ */

static const char* xc_strip_dev(const char* path) {
    if (!path) return path;

    const char* p = path;

    /* salta espacos iniciais */
    while (*p == ' ' || *p == '\t') p++;

    /* prefixo "X:" — letra seguida de dois pontos */
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z'))
        && p[1] == ':') {
        p += 2;
    }

    /* barras iniciais */
    while (*p == '/' || *p == '\\') p++;

    return p;
}

/* Copia o caminho normalizado para um buffer proprio, truncando com seguranca */
static void xc_norm_path(const char* in, char* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!in) return;

    const char* p = xc_strip_dev(in);
    size_t i = 0;
    while (p[i] && i + 1 < cap) {
        out[i] = p[i];
        i++;
    }
    out[i] = '\0';
}

/* ============================================================================
   [0c] SONDA DE HEAP (opcional)
============================================================================ */

#if XCOPY_HEAPCHK
static void xc_heap_probe(const char* tag) {
    xc_hp("[PROBE] "); xc_hp(tag); xc_hp(" inicio\n");

    void* a = kmalloc(64);
    xc_hp_h("[PROBE] a=", (uintptr_t)a); xc_hp_nl();
    if (!a) { xc_hp("[PROBE] a NULL\n"); return; }

    void* b = kmalloc(4096);
    xc_hp_h("[PROBE] b=", (uintptr_t)b); xc_hp_nl();
    if (!b) { xc_hp("[PROBE] b NULL\n"); kfree(a); return; }

    memset(a, 0x5A, 64);
    memset(b, 0xA5, 4096);

    uint8_t* pa = (uint8_t*)a;
    uint8_t* pb = (uint8_t*)b;
    int ok = 1;
    for (int i = 0; i < 64; i++)   if (pa[i] != 0x5A) { ok = 0; break; }
    for (int i = 0; i < 4096; i++) if (pb[i] != 0xA5) { ok = 0; break; }

    xc_hp_n("[PROBE] integridade ok=", ok); xc_hp_nl();
    if (!ok) xc_hp("[PROBE] >>> HEAP CORROMPIDO <<<\n");

    kfree(a);
    kfree(b);
    xc_hp("[PROBE] fim\n");
}
#endif

/* ============================================================================
   [1] BUSCA POR CAMINHO
============================================================================ */

int fat32_find_entry_path(const char* path, fat32_directory_entry_t* out_entry) {
    if (!path || !out_entry) return -1;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return -1;

    char limpo[256];
    xc_norm_path(path, limpo, sizeof(limpo));

    fat32_vol_lock(ctx.dev_id);
    int rc = fat32_find_entry_ctx(&ctx, limpo, out_entry);
    fat32_vol_unlock(ctx.dev_id);
    return rc;
}

/* ============================================================================
   [2] COPIA NA MESMA UNIDADE
============================================================================ */

int fat32_copy_file(const char* source, const char* destination) {
    if (!source || !destination) return XC_ERR_ARGS;

    fat32_op_ctx_t ctx;
    if (!fat32_get_op_ctx(&ctx)) return XC_ERR_NOCTX;

    /* [FIX A] normaliza os dois caminhos */
    char src_p[256], dst_p[256];
    xc_norm_path(source,      src_p, sizeof(src_p));
    xc_norm_path(destination, dst_p, sizeof(dst_p));

    fat32_directory_entry_t entry;
    if (fat32_find_entry_path(src_p, &entry) != 0) {
        xcopy_msg("origem nao encontrada.");
        return FS_NOT_FOUND;
    }
    if (entry.attributes & 0x10) {
        xcopy_msg("origem eh directorio.");
        return XC_ERR_ORIG_DIR;
    }
    uint32_t file_size = entry.file_size;
    uint32_t src_first = xc_cluster_of(&entry);

    /* origem == destino pelo CLUSTER */
    {
        fat32_directory_entry_t dst_check;
        if (fat32_find_entry_path(dst_p, &dst_check) == 0) {
            uint32_t dst_first = xc_cluster_of(&dst_check);
            int mesmo_cluster = (src_first >= 2 && dst_first == src_first);
            int ambos_vazios  = (file_size == 0 && dst_check.file_size == 0 &&
                                 src_first < 2 && dst_first < 2);
            if (mesmo_cluster || ambos_vazios) {
                xcopy_msg("origem == destino: abortado.");
                return XC_ERR_MESMO;
            }
        }
    }

    uint32_t chunk = (uint32_t)ctx.bpb.sectors_per_cluster * 512u;
    if (chunk == 0) chunk = 4096;
    if (chunk > XCOPY_MAX_CHUNK) chunk = XCOPY_MAX_CHUNK;

    uint8_t* buf = (uint8_t*)kmalloc(chunk);
    if (!buf) {
        xcopy_msg("sem memoria para o buffer de fatia.");
        return XC_ERR_MEM;
    }

    int rc = FS_SUCCESS;
    uint32_t off = 0;
    int first = 1;

    if (file_size == 0) {
        if (fat32_write_file(dst_p, buf, 0) != FS_SUCCESS)
            rc = XC_ERR_WRITE;
    } else {
        while (off < file_size) {
            uint32_t n = file_size - off;
            if (n > chunk) n = chunk;

            if (fat32_read_file_at_offset(src_p, buf, n, off) != FS_SUCCESS) {
                rc = XC_ERR_READ; break;
            }
            if (first) {
                if (fat32_write_file(dst_p, buf, n) != FS_SUCCESS) {
                    rc = XC_ERR_WRITE; break;
                }
                first = 0;
            } else {
                if (fat32_append_file(dst_p, buf, n) != FS_SUCCESS) {
                    rc = XC_ERR_APPEND; break;
                }
            }
            off += n;
        }
    }

    kfree(buf);

    if (rc != FS_SUCCESS) {
        fat32_delete_file(dst_p);
        xcopy_msg("falha a meio: destino parcial removido.");
        return rc;
    }

    fat32_directory_entry_t dst_entry;
    if (fat32_find_entry_path(dst_p, &dst_entry) != 0 ||
        dst_entry.file_size != file_size) {
        xcopy_msg("verificacao de tamanho falhou.");
        return XC_ERR_VERIFY;
    }

    return FS_SUCCESS;
}

int fat32_move_file(const char* source, const char* destination) {
    int rc = fat32_copy_file(source, destination);
    if (rc != FS_SUCCESS) return rc;

    char src_p[256];
    xc_norm_path(source, src_p, sizeof(src_p));

    if (fat32_delete_file(src_p) != FS_SUCCESS) {
        xcopy_msg("move: copia ok, delete da origem falhou.");
        return XC_ERR_DELETE;
    }
    return FS_SUCCESS;
}

/* ============================================================================
   [3] HELPERS CROSS-VOLUME
============================================================================ */

static int xc_ctx_de_unidade(uint8_t dev, fat32_op_ctx_t* out) {
    if (!out || dev >= FAT32_MAX_DEV) return 0;
    if (!fat32_unidade_pronta(dev)) return 0;
    return fat32_ctx_de_unidade(dev, 0, out);
}

static void xc_free_chain(const fat32_op_ctx_t* d, uint32_t first) {
    uint32_t limite = fat32_max_cluster_ctx(d);
    uint32_t c = first & FAT32_CLUSTER_MASK;
    uint32_t guard = 0;

    while (c >= 2 && c < FAT32_EOC && c < limite && guard < 200000u) {
        guard++;
        uint32_t nx = fat32_get_next_cluster_ctx(d, c) & FAT32_CLUSTER_MASK;
        fat32_set_cluster_entry_ctx(d, c, 0);
        if (nx == c) break;
        c = nx;
    }
}

/* ---------------------------------------------------------------------------
   [FIX C] Apaga as entradas LFN imediatamente anteriores a uma entrada curta.
   
   Sem isto, o nome longo antigo continua a apontar para uma entrada
   marcada como apagada, e a procura seguinte reconstroi o nome errado.
--------------------------------------------------------------------------- */
static void xc_matar_lfn_antes(fat32_directory_entry_t* e, int idx) {
    int k = idx - 1;
    while (k >= 0 && e[k].attributes == 0x0F) {
        e[k].filename[0] = (char)0xE5;
        k--;
    }
}

static int xc_apagar_entrada(const fat32_op_ctx_t* d, uint32_t dir_c,
                             const char fat_name[11]) {
    __attribute__((aligned(16))) uint8_t sect[512];
    uint32_t spc = d->bpb.sectors_per_cluster;
    uint32_t limite = fat32_max_cluster_ctx(d);
    uint32_t scan = dir_c;
    uint32_t guard = 0;

    if (dir_c < 2 || spc == 0 || spc > 128) return 0;

    while (scan >= 2 && scan < FAT32_EOC && scan < limite && guard < 4096u) {
        guard++;
        uint32_t lba = fat32_cluster_to_lba_ctx(d, scan);

        for (uint32_t s = 0; s < spc; s++) {
            if (storage_read_sectors(d->dev_id, lba + s, 1, sect) == 0) continue;
            fat32_directory_entry_t* e = (fat32_directory_entry_t*)sect;

            for (int i = 0; i < 16; i++) {
                uint8_t f = (uint8_t)e[i].filename[0];
                if (f == 0x00) return 1;
                if (f == 0xE5) continue;
                if (e[i].attributes == 0x0F) continue;

                if (memcmp(e[i].filename, fat_name, 11) == 0) {
                    uint32_t old = xc_cluster_of(&e[i]);
                    xc_matar_lfn_antes(e, i);          /* [FIX C] */
                    e[i].filename[0] = (char)0xE5;
                    if (storage_write_sectors(d->dev_id, lba + s, 1, sect) == 0)
                        return 0;
                    xc_free_chain(d, old);
                    return 1;
                }
            }
        }
        uint32_t nx = fat32_get_next_cluster_ctx(d, scan) & FAT32_CLUSTER_MASK;
        if (nx == scan) break;
        scan = nx;
    }
    return 1;
}

static int xc_publicar_entrada(const fat32_op_ctx_t* d, uint32_t dir_c,
                               const char fat_name[11], uint32_t first_cluster,
                               uint32_t file_size) {
    __attribute__((aligned(16))) uint8_t sect[512];
    uint32_t spc = d->bpb.sectors_per_cluster;
    uint32_t limite = fat32_max_cluster_ctx(d);

    xc_dbg_n("[PUB] dir_c=", dir_c);
    xc_dbg_n(" spc=", spc);
    xc_dbg_n(" first_cl=", first_cluster);
    xc_dbg_n(" size=", file_size);
    xc_nl();

    if (dir_c < 2 || spc == 0 || spc > 128) {
        xc_dbg("[PUB] parametros absurdos\n");
        return 0;
    }

    /* FASE A: overwrite — apaga entrada antiga E as suas LFN */
    {
        uint32_t scan = dir_c;
        int stop = 0;
        uint32_t guard = 0;

        while (scan >= 2 && scan < FAT32_EOC && scan < limite && !stop) {
            if (++guard > 4096u) break;
            uint32_t lba = fat32_cluster_to_lba_ctx(d, scan);

            for (uint32_t s = 0; s < spc && !stop; s++) {
                if (storage_read_sectors(d->dev_id, lba + s, 1, sect) == 0) continue;
                fat32_directory_entry_t* e = (fat32_directory_entry_t*)sect;

                for (int i = 0; i < 16; i++) {
                    uint8_t f = (uint8_t)e[i].filename[0];
                    if (f == 0x00) { stop = 1; break; }
                    if (f == 0xE5) continue;
                    if (e[i].attributes == 0x0F) continue;

                    if (memcmp(e[i].filename, fat_name, 11) == 0) {
                        uint32_t old = xc_cluster_of(&e[i]);
                        xc_dbg_n("[PUB-A] existe old_cl=", old);
                        xc_nl();
                        xc_matar_lfn_antes(e, i);      /* [FIX C] */
                        e[i].filename[0] = (char)0xE5;
                        if (storage_write_sectors(d->dev_id, lba + s, 1, sect) == 0) {
                            xc_dbg("[PUB-A] write delete falhou\n");
                            return 0;
                        }
                        xc_free_chain(d, old);
                        stop = 1;
                        break;
                    }
                }
            }
            if (stop) break;
            uint32_t nx = fat32_get_next_cluster_ctx(d, scan) & FAT32_CLUSTER_MASK;
            if (nx == scan) break;
            scan = nx;
        }
    }

    /* FASE B: slot livre */
    {
        uint32_t scan = dir_c, last = 0;
        uint32_t guard = 0;

        while (scan >= 2 && scan < FAT32_EOC && scan < limite) {
            if (++guard > 4096u) break;
            last = scan;
            uint32_t lba = fat32_cluster_to_lba_ctx(d, scan);

            for (uint32_t s = 0; s < spc; s++) {
                if (storage_read_sectors(d->dev_id, lba + s, 1, sect) == 0) continue;
                fat32_directory_entry_t* e = (fat32_directory_entry_t*)sect;

                for (int i = 0; i < 16; i++) {
                    uint8_t f = (uint8_t)e[i].filename[0];
                    if (f == 0x00 || f == 0xE5) {
                        xc_dbg_n("[PUB-B] slot s=", s);
                        xc_dbg_n(" i=", i);
                        xc_nl();

                        memset(&e[i], 0, 32);
                        memcpy(e[i].filename, fat_name, 11);
                        e[i].attributes   = 0x20;
                        e[i].cluster_high = (uint16_t)((first_cluster >> 16) & 0xFFFF);
                        e[i].cluster_low  = (uint16_t)(first_cluster & 0xFFFF);
                        e[i].file_size    = file_size;

                        int wok = storage_write_sectors(d->dev_id, lba + s, 1, sect);
                        xc_dbg_n("[PUB-B] write wok=", wok);
                        xc_nl();
                        if (wok == 0) return 0;
                        return 1;
                    }
                }
            }
            uint32_t nx = fat32_get_next_cluster_ctx(d, scan) & FAT32_CLUSTER_MASK;
            if (nx == scan) break;
            scan = nx;
        }

        /* FASE C: estende o directorio */
        if (last >= 2 && last < FAT32_EOC) {
            uint32_t ext = fat32_find_free_cluster_ctx(d) & FAT32_CLUSTER_MASK;
            xc_dbg_n("[PUB-C] extensao cl=", ext);
            xc_nl();

            if (ext >= 2) {
                fat32_set_cluster_entry_ctx(d, ext, FAT32_EOC);

                memset(sect, 0, 512);
                fat32_directory_entry_t* e = (fat32_directory_entry_t*)sect;
                memcpy(e[0].filename, fat_name, 11);
                e[0].attributes   = 0x20;
                e[0].cluster_high = (uint16_t)((first_cluster >> 16) & 0xFFFF);
                e[0].cluster_low  = (uint16_t)(first_cluster & 0xFFFF);
                e[0].file_size    = file_size;

                uint32_t base = fat32_cluster_to_lba_ctx(d, ext);
                int ok = 1;
                for (uint32_t s = 0; s < spc; s++) {
                    if (s > 0) memset(sect, 0, 512);
                    if (storage_write_sectors(d->dev_id, base + s, 1, sect) == 0) {
                        ok = 0; break;
                    }
                }
                if (ok) {
                    fat32_set_cluster_entry_ctx(d, last, ext);
                    return 1;
                }
                fat32_set_cluster_entry_ctx(d, ext, 0);
            }
        }
    }

    xc_dbg("[PUB] falha: sem slot e sem extensao\n");
    return 0;
}

/* ============================================================================
   [4] COPIA ENTRE UNIDADES
============================================================================ */

int fat32_copy_file_x(uint8_t dev_src, const char* src,
                      uint8_t dev_dst, const char* dst) {

    xc_tr("\n[R] copy_x ENTRADA\n");
    xc_dbg_n("[XC-1] dev_src=", dev_src);
    xc_dbg_n(" dev_dst=", dev_dst);
    xc_nl();

    if (!src || !dst) { xc_tr("[R] saida ARGS\n"); return XC_ERR_ARGS; }
    if (dev_src >= FAT32_MAX_DEV || dev_dst >= FAT32_MAX_DEV) {
        xc_tr("[R] saida DEV\n"); return XC_ERR_DEV;
    }

    /* [FIX A] normaliza ANTES de tudo */
    char src_p[256], dst_p[256];
    xc_norm_path(src, src_p, sizeof(src_p));
    xc_norm_path(dst, dst_p, sizeof(dst_p));

    xc_dbg("[XC-0] src='"); xc_dbg(src_p); xc_dbg("' dst='"); xc_dbg(dst_p);
    xc_dbg("'"); xc_nl();

    /* ---- mesma unidade ---- */
    if (dev_src == dev_dst) {
        xc_tr("[R] mesma unidade -> copy_file\n");
        fat32_op_ctx_t atual;
        if (!fat32_get_op_ctx(&atual)) { xc_tr("[R] saida NOCTX\n"); return XC_ERR_NOCTX; }

        if (atual.dev_id != dev_src) {
            uint8_t  old_dev = atual.dev_id;
            uint32_t old_dir = atual.dir_cluster;
            if (!fat32_bind_unidade(dev_src)) { xc_tr("[R] saida DEV bind\n"); return XC_ERR_DEV; }
            int rc = fat32_copy_file(src_p, dst_p);
            fat32_bind_unidade(old_dev);
            fat32_set_cwd(old_dir);
            fat32_release_unidade();
            xc_tr("[R] saida copy_file mesma unidade\n");
            return rc;
        }
        int rc = fat32_copy_file(src_p, dst_p);
        xc_tr("[R] saida copy_file directa\n");
        return rc;
    }

    /* ---- XC-2: contextos ---- */
    fat32_op_ctx_t cs, cd;
    if (!xc_ctx_de_unidade(dev_src, &cs)) {
        xcopy_msg("unidade de origem nao montada.");
        xc_tr("[R] saida DEV origem\n");
        return XC_ERR_DEV;
    }
    if (!xc_ctx_de_unidade(dev_dst, &cd)) {
        xcopy_msg("unidade de destino nao montada.");
        xc_tr("[R] saida DEV destino\n");
        return XC_ERR_DEV;
    }

    xc_dbg_n("[XC-2] SRC spc=", cs.bpb.sectors_per_cluster);
    xc_dbg_n(" DST spc=", cd.bpb.sectors_per_cluster);
    xc_nl();

    /* ---- XC-3: metadados da origem (caminho JA normalizado) ---- */
    fat32_directory_entry_t entry;
    fat32_vol_lock(dev_src);
    int achou = (fat32_find_entry_ctx(&cs, src_p, &entry) == 0);
    fat32_vol_unlock(dev_src);

    if (!achou) {
        xcopy_msg("origem nao encontrada.");
        xc_dbg("[XC-3] procurou '"); xc_dbg(src_p); xc_dbg("' na unidade ");
        xc_dbg_n("", dev_src); xc_nl();
        xc_tr("[R] saida NOT_FOUND\n");
        return FS_NOT_FOUND;
    }
    if (entry.attributes & 0x10) {
        xcopy_msg("origem eh directorio.");
        xc_tr("[R] saida ORIG_DIR\n");
        return XC_ERR_ORIG_DIR;
    }

    uint32_t file_size = entry.file_size;
    uint32_t src_c     = xc_cluster_of(&entry);

    xc_dbg_n("[XC-3] size=", file_size);
    xc_dbg_n(" first_cl=", src_c);
    xc_nl();

    if (file_size > 0 && src_c < 2) {
        xcopy_msg("origem inconsistente: tamanho>0 sem cluster.");
        xc_tr("[R] saida READ inconsistente\n");
        return XC_ERR_READ;
    }

    /* ---- XC-4: nome e directorio de destino ---- */
    const char* leaf = dst_p;
    for (const char* p = dst_p; *p; p++)
        if (*p == '/' || *p == '\\') leaf = p + 1;

    char fat_name[11];
    fat32_to_83_filename(leaf, fat_name);

    uint32_t dst_dir = cd.bpb.root_cluster;
    {
        char parent[256];
        size_t plen = (size_t)(leaf - dst_p);
        if (plen > 0 && plen < sizeof(parent)) {
            memcpy(parent, dst_p, plen);
            parent[plen] = '\0';
            while (plen > 0 && (parent[plen-1] == '/' || parent[plen-1] == '\\'))
                parent[--plen] = '\0';

            if (plen > 0) {
                fat32_directory_entry_t pd;
                fat32_vol_lock(dev_dst);
                int ok = (fat32_find_entry_ctx(&cd, parent, &pd) == 0);
                fat32_vol_unlock(dev_dst);
                if (!ok || !(pd.attributes & 0x10)) {
                    xcopy_msg("directorio de destino nao existe.");
                    xc_tr("[R] saida NOT_FOUND pai\n");
                    return FS_NOT_FOUND;
                }
                dst_dir = xc_cluster_of(&pd);
                if (dst_dir < 2) dst_dir = cd.bpb.root_cluster;
            }
        }
    }

    /* ---- XC-5: buffers ---- */
    uint32_t spc_s = cs.bpb.sectors_per_cluster;
    uint32_t spc_d = cd.bpb.sectors_per_cluster;
    uint32_t bpc_s = spc_s * 512u;
    uint32_t bpc_d = spc_d * 512u;

    if (bpc_s == 0 || bpc_d == 0 || bpc_s > 65536u || bpc_d > 65536u) {
        xcopy_msg("geometria invalida.");
        xc_tr("[R] saida DEV geometria\n");
        return XC_ERR_DEV;
    }

    xc_hp("[K] bpc_s="); xc_hp_n("", bpc_s);
    xc_hp(" bpc_d=");    xc_hp_n("", bpc_d); xc_hp_nl();

#if XCOPY_HEAPCHK
    xc_heap_probe("ANTES de alocar os buffers da copia");
#endif

    uint8_t* buf_s = (uint8_t*)kmalloc(bpc_s);
    xc_hp_h("[K] buf_s=", (uintptr_t)buf_s); xc_hp_nl();

    uint8_t* buf_d = (uint8_t*)kmalloc(bpc_d);
    xc_hp_h("[K] buf_d=", (uintptr_t)buf_d); xc_hp_nl();

    if (!buf_s || !buf_d) {
        if (buf_s) kfree(buf_s);
        if (buf_d) kfree(buf_d);
        xcopy_msg("sem memoria para os buffers.");
        xc_tr("[R] saida MEM\n");
        return XC_ERR_MEM;
    }

    /* ---- XC-6: entrada vazia ---- */
    fat32_vol_lock(dev_dst);
    int pub = xc_publicar_entrada(&cd, dst_dir, fat_name, 0, 0);
    fat32_vol_unlock(dev_dst);

    xc_dbg_n("[XC-6] pub=", pub); xc_nl();

    if (!pub) {
        kfree(buf_s);
        kfree(buf_d);
        xcopy_msg("nao criou a entrada de destino.");
        xc_tr("[R] saida WRITE pub\n");
        return XC_ERR_WRITE;
    }

    /* ---- XC-7..11: loop de copia ---- */
    int rc = FS_SUCCESS;
    uint32_t copied = 0, pending = 0;
    uint32_t dst_first = 0, dst_prev = 0;
    uint32_t cur_s = src_c;
    uint32_t iter = 0;

    memset(buf_d, 0, bpc_d);

    while (copied < file_size) {
        if (++iter > 200000u) { rc = XC_ERR_READ; break; }
        if (cur_s < 2 || cur_s >= FAT32_EOC) { rc = XC_ERR_READ; break; }

        uint32_t lba_s = fat32_cluster_to_lba_ctx(&cs, cur_s);

        xc_dbg_n("[XC-7] read lba=", lba_s);
        xc_dbg_n(" count=", spc_s); xc_nl();

        fat32_vol_lock(dev_src);
        int rok = storage_read_sectors(dev_src, lba_s, spc_s, buf_s);
        uint32_t next_s = 0;
        if (rok != 0) next_s = fat32_get_next_cluster_ctx(&cs, cur_s) & FAT32_CLUSTER_MASK;
        fat32_vol_unlock(dev_src);

        if (rok == 0) { rc = XC_ERR_READ; break; }

        uint32_t avail = file_size - copied;
        if (avail > bpc_s) avail = bpc_s;

        uint32_t off_in = 0;
        while (off_in < avail) {
            uint32_t space = bpc_d - pending;
            uint32_t n = avail - off_in;
            if (n > space) n = space;
            if (n == 0) { rc = XC_ERR_WRITE; break; }

            if (pending + n > bpc_d || off_in + n > bpc_s) {
                xc_dbg("[K] OVERFLOW detectado!\n");
                rc = XC_ERR_WRITE; break;
            }

            memcpy(buf_d + pending, buf_s + off_in, n);
            pending += n;
            off_in  += n;
            copied  += n;

            if (pending == bpc_d || copied >= file_size) {
                fat32_vol_lock(dev_dst);

                uint32_t cl = fat32_find_free_cluster_ctx(&cd) & FAT32_CLUSTER_MASK;
                if (cl < 2) {
                    fat32_vol_unlock(dev_dst);
                    xc_dbg("[XC-9] sem cluster livre\n");
                    rc = XC_ERR_WRITE;
                    break;
                }

                fat32_set_cluster_entry_ctx(&cd, cl, FAT32_EOC);
                if (dst_prev >= 2) fat32_set_cluster_entry_ctx(&cd, dst_prev, cl);
                if (dst_first == 0) dst_first = cl;

                uint32_t lba_d = fat32_cluster_to_lba_ctx(&cd, cl);
                xc_dbg_n("[XC-10] write lba=", lba_d);
                xc_dbg_n(" count=", spc_d); xc_nl();

                int wok = storage_write_sectors(dev_dst, lba_d, spc_d, buf_d);
                fat32_vol_unlock(dev_dst);

                xc_dbg_n("[XC-10] wok=", wok); xc_nl();

                if (wok == 0) { rc = XC_ERR_WRITE; break; }

                dst_prev = cl;
                pending = 0;
                memset(buf_d, 0, bpc_d);
            }
        }

        if (rc != FS_SUCCESS) break;
        if (copied >= file_size) break;
        if (next_s == cur_s || next_s < 2) { rc = XC_ERR_READ; break; }
        cur_s = next_s;
    }

    xc_dbg_n("[XC-11] rc=", (uint32_t)(int64_t)rc);
    xc_dbg_n(" copied=", copied); xc_nl();

    kfree(buf_s);
    kfree(buf_d);

#if XCOPY_HEAPCHK
    xc_heap_probe("APOS kfree dos buffers da copia");
#endif

    /* ---- XC-12: rollback ---- */
    if (rc != FS_SUCCESS) {
        fat32_vol_lock(dev_dst);
        xc_free_chain(&cd, dst_first);
        xc_apagar_entrada(&cd, dst_dir, fat_name);
        fat32_vol_unlock(dev_dst);

        xcopy_msg("falha a meio: destino limpo.");
        xc_tr("[R] saida erro loop\n");
        return rc;
    }

    /* ---- XC-13: tamanho final ---- */
    fat32_vol_lock(dev_dst);
    int ok = xc_publicar_entrada(&cd, dst_dir, fat_name, dst_first, file_size);
    fat32_vol_unlock(dev_dst);

    if (!ok) {
        fat32_vol_lock(dev_dst);
        xc_free_chain(&cd, dst_first);
        xc_apagar_entrada(&cd, dst_dir, fat_name);
        fat32_vol_unlock(dev_dst);
        xcopy_msg("falha ao publicar tamanho final.");
        xc_tr("[R] saida VERIFY publicar\n");
        return XC_ERR_VERIFY;
    }

    /* ---- XC-14: verificacao com caminho NORMALIZADO [FIX B] ---- */
    fat32_directory_entry_t chk;
    fat32_vol_lock(dev_dst);
    int found = (fat32_find_entry_ctx(&cd, dst_p, &chk) == 0);
    fat32_vol_unlock(dev_dst);

    if (!found || chk.file_size != file_size) {
        xc_dbg("[XC-14] verify falhou found=");
        xc_dbg_n("", found);
        xc_dbg_n(" size_esperado=", file_size);
        xc_dbg_n(" obtido=", found ? chk.file_size : 0);
        xc_nl();
        xcopy_msg("verificacao de tamanho falhou.");
        xc_tr("[R] saida VERIFY tamanho\n");
        return XC_ERR_VERIFY;
    }

    xc_dbg("[XC-14] SUCESSO\n");
    xc_tr("[R] copy_x SAIDA sucesso\n");
    return FS_SUCCESS;
}

/* ============================================================================
   [5] MOVE ENTRE UNIDADES
============================================================================ */

int fat32_move_file_x(uint8_t dev_src, const char* src,
                      uint8_t dev_dst, const char* dst) {
    xc_tr("\n[R] move_x ENTRADA\n");

    char src_p[256], dst_p[256];
    xc_norm_path(src, src_p, sizeof(src_p));
    xc_norm_path(dst, dst_p, sizeof(dst_p));

    int rc = fat32_copy_file_x(dev_src, src_p, dev_dst, dst_p);
    if (rc != FS_SUCCESS) { xc_tr("[R] move_x saida erro copy\n"); return rc; }

    fat32_op_ctx_t atual;
    uint8_t  old_dev = 0;
    uint32_t old_dir = 2;
    int tinha_ctx = fat32_get_op_ctx(&atual);
    if (tinha_ctx) { old_dev = atual.dev_id; old_dir = atual.dir_cluster; }

    if (!fat32_bind_unidade(dev_src)) {
        xcopy_msg("move: copia ok, mas nao consegui activar a origem.");
        xc_tr("[R] move_x saida DELETE bind\n");
        return XC_ERR_DELETE;
    }

    int del = fat32_delete_file(src_p);

    if (tinha_ctx) {
        fat32_bind_unidade(old_dev);
        fat32_set_cwd(old_dir);
    }
    fat32_release_unidade();

    if (del != FS_SUCCESS) {
        xcopy_msg("move: copia ok, delete da origem falhou.");
        xc_tr("[R] move_x saida DELETE\n");
        return XC_ERR_DELETE;
    }

    xc_tr("[R] move_x SAIDA sucesso\n");
    return FS_SUCCESS;
}
