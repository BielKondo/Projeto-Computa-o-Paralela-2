cat > analyzer_par_lock.c << 'EOF'
/*
 * analyzer_par_lock.c
 *
 * Versao PARALELA com BUCKET LOCKS.
 *
 * Estrategia: granularidade MEDIA.
 * Criamos um array de locks com a mesma quantidade de buckets da
 * tabela hash. Cada bucket tem seu proprio lock. Threads so disputam
 * o mesmo lock quando acessam URLs que caem no MESMO bucket.
 *
 * Comparacao:
 *   - critical: 1 lock global -> todas as URLs disputam entre si
 *   - atomic:   sem lock, instrucao hw -> serializa so o incremento
 *   - lock:     131071 locks -> contencao so dentro de cada bucket
 *
 * Compilacao:
 *   gcc -O2 -fopenmp analyzer_par_lock.c hash_table.c -o analyzer_par_lock
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <omp.h>
#include "hash_table.h"

#define HASH_SIZE      131071
#define MAX_LINE_LEN   512
#define MAX_LINHAS     12000000

/* Funcao hash djb2 — IDENTICA a usada em hash_table.c.
 * Precisamos replicar aqui porque a versao em hash_table.c esta
 * declarada como 'static' (privada ao arquivo). Para calcular o
 * indice do bucket ANTES de chamar ht_get, precisamos da mesma
 * funcao. Se as duas hash divergissem, o lock pegaria um bucket
 * e o ht_get acessaria outro -> seria incorreto. */
static size_t hash_djb2(const char* str, size_t size) {
    unsigned long hash = 5381;
    int c;
    while ((c = *str++)) {
        hash = ((hash << 5) + hash) + c;  /* hash * 33 + c */
    }
    return hash % size;
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Uso: %s <arquivo_de_log>\n", argv[0]);
        return EXIT_FAILURE;
    }

    /* Construcao da tabela: sequencial */
    HashTable* ht = ht_create(HASH_SIZE);
    FILE* fp_manifest = fopen("manifest.txt", "r");
    char linha_manifest[MAX_LINE_LEN];
    while (fgets(linha_manifest, sizeof(linha_manifest), fp_manifest)) {
        linha_manifest[strcspn(linha_manifest, "\r\n")] = '\0';
        if (linha_manifest[0] != '\0') {
            ht_put(ht, linha_manifest);
        }
    }
    fclose(fp_manifest);

    /* ============================================================== */
    /* INICIALIZACAO DOS LOCKS                                          */
    /* Um lock para cada bucket da tabela hash.                         */
    /* Esta fase deve acontecer ANTES de qualquer regiao paralela.     */
    /* ============================================================== */
    omp_lock_t* locks = malloc(HASH_SIZE * sizeof(omp_lock_t));
    for (size_t i = 0; i < HASH_SIZE; i++) {
        omp_init_lock(&locks[i]);
    }

    /* Carregar log em memoria */
    char** linhas = malloc(MAX_LINHAS * sizeof(char*));
    FILE* fp_log = fopen(argv[1], "r");
    size_t total = 0;
    char buffer[MAX_LINE_LEN];
    while (fgets(buffer, sizeof(buffer), fp_log)) {
        linhas[total] = strdup(buffer);
        total++;
    }
    fclose(fp_log);

    printf("Threads: %d | Locks: %d | Linhas: %zu\n",
           omp_get_max_threads(), HASH_SIZE, total);

    /* ============================================================== */
    /* PROCESSAMENTO PARALELO com BUCKET LOCK                           */
    /* ============================================================== */
    double t0 = omp_get_wtime();

    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < total; i++) {
        char url[MAX_LINE_LEN];

        if (sscanf(linhas[i], "%*s %*s %*s %*s %*s %*s %511s", url) == 1) {
            /* Passo 1: calcular o bucket ANTES de qualquer lock.
             * Como hash_djb2 e identica a usada por ht_put e ht_get,
             * o no que procuramos esta GARANTIDAMENTE neste bucket. */
            size_t bucket = hash_djb2(url, HASH_SIZE);

            /* Passo 2: adquirir o lock do bucket.
             * Se outra thread ja esta com este lock, esperamos. */
            omp_set_lock(&locks[bucket]);

            /* Passo 3: regiao protegida pelo lock.
             * Aqui podemos buscar o no e atualizar o contador com
             * seguranca, sabendo que somos a unica thread mexendo
             * neste bucket no momento. */
            CacheNode* node = ht_get(ht, url);
            if (node) {
                node->hit_count++;
            }

            /* Passo 4: liberar o lock para outras threads. */
            omp_unset_lock(&locks[bucket]);
        }
    }

    double t1 = omp_get_wtime();
    printf("Tempo de processamento: %.3f segundos\n", t1 - t0);

    ht_save_results(ht, "results.csv");

    /* ============================================================== */
    /* DESTRUICAO DOS LOCKS                                             */
    /* ============================================================== */
    for (size_t i = 0; i < HASH_SIZE; i++) {
        omp_destroy_lock(&locks[i]);
    }
    free(locks);

    for (size_t i = 0; i < total; i++) {
        free(linhas[i]);
    }
    free(linhas);
    ht_destroy(ht);

    return EXIT_SUCCESS;
}
EOF