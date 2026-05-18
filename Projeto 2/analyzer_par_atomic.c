cat > analyzer_par_atomic.c << 'EOF'
/*
 * analyzer_par_atomic.c
 *
 * Versao PARALELA com #pragma omp atomic update.
 *
 * Estrategia: granularidade FINA.
 * Cada incremento e protegido por uma instrucao atomica do hardware
 * (no x86, normalmente LOCK XADD ou similar). Nao ha lock global:
 * cada contador e protegido individualmente durante a operacao
 * read-modify-write.
 *
 * Threads que incrementam contadores DIFERENTES executam em paralelo
 * real. Apenas quando duas threads tentam incrementar o MESMO
 * contador simultaneamente e que ha disputa, resolvida em hardware.
 *
 * Compilacao:
 *   gcc -O2 -fopenmp analyzer_par_atomic.c hash_table.c -o analyzer_par_atomic
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <omp.h>
#include "hash_table.h"

#define HASH_SIZE      131071
#define MAX_LINE_LEN   512
#define MAX_LINHAS     12000000

int main(int argc, char* argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Uso: %s <arquivo_de_log>\n", argv[0]);
        return EXIT_FAILURE;
    }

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

    char** linhas = malloc(MAX_LINHAS * sizeof(char*));
    FILE* fp_log = fopen(argv[1], "r");
    size_t total = 0;
    char buffer[MAX_LINE_LEN];
    while (fgets(buffer, sizeof(buffer), fp_log)) {
        linhas[total] = strdup(buffer);
        total++;
    }
    fclose(fp_log);

    printf("Threads: %d | Linhas: %zu\n", omp_get_max_threads(), total);

    /* ============================================================== */
    /* PROCESSAMENTO PARALELO com operacao ATOMICA                      */
    /* ============================================================== */
    double t0 = omp_get_wtime();

    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < total; i++) {
        char url[MAX_LINE_LEN];

        if (sscanf(linhas[i], "%*s %*s %*s %*s %*s %*s %511s", url) == 1) {
            CacheNode* node = ht_get(ht, url);
            if (node) {
                /* #pragma omp atomic update: o compilador gera uma
                 * instrucao atomica de hardware (ex: LOCK XADD no x86)
                 * para garantir que o read-modify-write do hit_count
                 * acontece sem interferencia de outras threads.
                 *
                 * Diferente do critical, NAO HA fila global: threads
                 * incrementando contadores diferentes nao se bloqueiam.
                 * E muito mais rapido que critical. */
                #pragma omp atomic update
                node->hit_count++;
            }
        }
    }

    double t1 = omp_get_wtime();
    printf("Tempo de processamento: %.3f segundos\n", t1 - t0);

    ht_save_results(ht, "results.csv");

    for (size_t i = 0; i < total; i++) {
        free(linhas[i]);
    }
    free(linhas);
    ht_destroy(ht);

    return EXIT_SUCCESS;
}
EOF