/*
 * analyzer_seq.c
 *
 * Versao SEQUENCIAL (baseline).
 * Processa um log de CDN em thread unica, contando os acessos por URL.
 *
 * Compilacao:
 *   gcc -O2 -fopenmp analyzer_seq.c hash_table.c -o analyzer_seq
 *
 * Uso:
 *   ./analyzer_seq <arquivo_de_log>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hash_table.h"

/* Tamanho da tabela hash: primo proximo de 2^17, sugerido pelo PDF.
 * Com 100 mil URLs e 131071 buckets, o fator de carga e ~0.76,
 * minimizando colisoes. */
#define HASH_SIZE 131071

/* Tamanho maximo de uma linha do log (em bytes). */
#define MAX_LINE_LEN 512

/* Numero maximo de linhas que cabem no buffer. 12 milhoes da folga
 * para os 10 milhoes do log, sem precisar realocar. */
#define MAX_LINHAS 10000000 // estava 12 milhoões

int main(int argc, char* argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Uso: %s <arquivo_de_log>\n", argv[0]);
        return EXIT_FAILURE;
    }

    // FASE 1: Construir a tabela hash a partir do manifest.txt
    // Esta fase e sempre sequencial, mesmo nas versoes paralelas.         Como funciona a hashtable
    HashTable* ht = ht_create(HASH_SIZE);
    if (!ht) {
        fprintf(stderr, "Erro ao criar tabela hash\n");
        return EXIT_FAILURE;
    }

    // Lê o manifest.txt, fp é abreviacao do q
    FILE* fp_manifest = fopen("manifest.txt", "r");
    if (!fp_manifest) {
        perror("manifest.txt"); // o que é perror
        return EXIT_FAILURE;
    }

    char linha_manifest[MAX_LINE_LEN];
    while (fgets(linha_manifest, sizeof(linha_manifest), fp_manifest)) { // quais os parametros de fgets
        /* fgets deixa o '\n' no final. Removemos para a URL ficar limpa. */
        linha_manifest[strcspn(linha_manifest, "\r\n")] = '\0'; // o que é strcspn
        if (linha_manifest[0] != '\0') {
            ht_put(ht, linha_manifest); // o que esta acontecendo aqui
        }
    }
    fclose(fp_manifest);

    /* FASE 2: Carregar todas as linhas do log para a memoria          */
    /* Faremos isso porque o PDF sugere essa estrategia: ter as linhas */
    /* num vetor permite usar #pragma omp parallel for nas versoes     */
    /* paralelas, distribuindo os indices entre as threads.            */
    char** linhas = malloc(MAX_LINHAS * sizeof(char*)); // isso é o vetor com ponteiros para ponteiros das linhas?
    if (!linhas) { // se deu erro na alocação
        perror("malloc");
        return EXIT_FAILURE;
    }

    FILE* fp_log = fopen(argv[1], "r");
    if (!fp_log) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }

    // aqui ele ta lendo as linhas do arquivo log?
    size_t total = 0;
    char buffer[MAX_LINE_LEN];
    while (fgets(buffer, sizeof(buffer), fp_log)) {
        /* strdup aloca uma copia da string e retorna o ponteiro.
         * Cada linha vira uma string independente no heap. */
        linhas[total] = strdup(buffer); // o que é strdup
        total++;
    }
    fclose(fp_log);

    printf("Linhas carregadas: %zu\n", total);

    /* FASE 3: Processar cada linha do log SEQUENCIALMENTE              */
    /* Para cada linha:                                                 */
    /*   1) extrai a URL                                                */
    /*   2) busca o no na tabela hash                                   */
    /*   3) incrementa o contador                                       */
    clock_t inicio = clock();


    // preciso entender isso
    char url[MAX_LINE_LEN];
    for (size_t i = 0; i < total; i++) {
        /* sscanf com %*s pula os 6 primeiros campos separados por
         * espaco (IP, dois '-', timestamp em 2 partes, "GET) e captura
         * o 7o campo (a URL) na variavel url. */
        if (sscanf(linhas[i], "%*s %*s %*s %*s %*s %*s %511s", url) == 1) {
            CacheNode* node = ht_get(ht, url);
            if (node) {
                node->hit_count++;
            }
        }
    }

    clock_t fim = clock();
    double tempo = (double)(fim - inicio) / CLOCKS_PER_SEC; // cálculo do tempo total
    printf("Tempo de processamento: %.3f segundos\n", tempo);

    // Salva os resultados
    ht_save_results(ht, "results.csv");

    // Libera memória 
    for (size_t i = 0; i < total; i++) {
        free(linhas[i]);
    }
    
    // Aqui ele libera memoria do vetor de ponteiros?
    free(linhas); 

    // Aqui ele libera a tabela hash?
    ht_destroy(ht);

    return EXIT_SUCCESS;
}
