#include <stdlib.h>
#include <string.h>

// Tamanho em potencia de 2 para usar mascara bitwise (&) no lugar de modulo (%)
#define HASH_SIZE 65536

typedef struct HashNode {
    int key;
    long long offset;
    struct HashNode *prox;
} HashNode;

typedef struct {
    HashNode *buckets[HASH_SIZE];
    int total_entries;
} HashTable;

unsigned int hash_key(int key)
{
    unsigned int h = (unsigned int)key;
    h = ((h >> 16) ^ h) * 0x45d9f3bu;
    h = ((h >> 16) ^ h) * 0x45d9f3bu;
    h = (h >> 16) ^ h;
    return h & (HASH_SIZE - 1);
}

void hash_init(HashTable *table)
{
    memset(table->buckets, 0, sizeof(table->buckets));
    table->total_entries = 0;
}

void hash_insert(HashTable *table, int key, long long offset)
{
    unsigned int idx = hash_key(key);
    HashNode *novo = (HashNode *)malloc(sizeof(HashNode));
    novo->key = key;
    novo->offset = offset;
    novo->prox = table->buckets[idx];
    table->buckets[idx] = novo;
    table->total_entries++;
}

int hash_remove(HashTable *table, int key, long long offset)
{
    unsigned int idx = hash_key(key);
    HashNode *prev = NULL;
    HashNode *cur = table->buckets[idx];

    while (cur != NULL) {
        if (cur->key == key && (offset < 0 || cur->offset == offset)) {
            if (prev == NULL) table->buckets[idx] = cur->prox;
            else prev->prox = cur->prox;
            free(cur);
            table->total_entries--;
            return 1;
        }
        prev = cur;
        cur = cur->prox;
    }
    return 0;
}

void hash_free(HashTable *table)
{
    for (int i = 0; i < HASH_SIZE; i++) {
        HashNode *cur = table->buckets[i];
        while (cur != NULL) {
            HashNode *next = cur->prox;
            free(cur);
            cur = next;
        }
        table->buckets[i] = NULL;
    }
    table->total_entries = 0;
}
