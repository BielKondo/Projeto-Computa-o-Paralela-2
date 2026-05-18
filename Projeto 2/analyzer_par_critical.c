cat > analyzer_par_critical.c << 'EOF'
/*
 * analyzer_par_critical.c
 *
 * Versao PARALELA com #pragma omp critical.
 *
 * Estrategia: granularidade GROSSA.
 * Toda thread, ao atualizar QUALQUER contador, precisa entrar na
 * mesma regiao critica. Apenas uma thread por vez pode incrementar,
 * mesmo que estejam contando URLs completamente diferentes.
 *
 * E a pior estrategia em termos de escalabilidade — pedagogicamente
 * importante para demonstrar o impacto da serializacao global.
 *
 * Compilacao:
 *   gcc -O2 -fopenmp analyzer_par_critical.c hash_table.c -o analyzer_par_critical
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

    /* Construcao da tabela: sempre sequencial */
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

    printf("Threads: %d | Linhas: %zu\n", omp_get_max_threads(), total);

    /* ============================================================== */
    /* PROCESSAMENTO PARALELO com regiao critica GLOBAL                 */
    /* ============================================================== */
    double t0 = omp_get_wtime();

    /* #pragma omp parallel for divide as iteracoes entre as threads.
     * schedule(static) distribui blocos contiguos iguais para cada
     * thread (a divisao e feita uma vez, no inicio). */
    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < total; i++) {
        /* url e declarada DENTRO do laco -> cada iteracao tem seu
         * proprio buffer, evitando race condition no parsing. */
        char url[MAX_LINE_LEN];

        if (sscanf(linhas[i], "%*s %*s %*s %*s %*s %*s %511s", url) == 1) {
            CacheNode* node = ht_get(ht, url);
            if (node) {
                /* GARGALO: regiao critica GLOBAL.
                 * Apenas UMA thread por vez pode executar o codigo
                 * dentro destas chaves, INDEPENDENTEMENTE de qual no
                 * esta sendo atualizado. Mesmo que duas threads queiram
                 * incrementar contadores de URLs DIFERENTES, uma espera
                 * a outra. Isso serializa o trabalho efetivo. */
                #pragma omp critical
                {
                    node->hit_count++;
                }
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