#ifndef RUBRIK_C
#define RUBRIK_C

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#define RUBRIK_KEY "SOFRENCIA"
#define RUBRIK_DIM 3
#define RUBRIK_CUBE_SIZE 27 // 3 x 3 x 3

static bool rubrik_unlocked = false;

// Exige a chave simetrica:
bool rubrik_require_key(bool force_prompt)
{
    if (!force_prompt && rubrik_unlocked) {
        return true;
    }

    char input[64] = {0};

    if (force_prompt) {
        printf("\nDigite a chave para salvar no disco: ");
    } else {
        printf("\nDigite a chave para acessar os arquivos binarios: ");
    }

    if (fgets(input, sizeof(input), stdin) == NULL) {
        return false;
    }
    input[strcspn(input, "\r\n")] = '\0';

    if (strcmp(input, RUBRIK_KEY) == 0) {
        rubrik_unlocked = true;
        return true;
    }

    printf("Chave incorreta! Operacao cancelada.\n");
    return false;
}

// Gira uma fatia 3x3 do cubo em 90 graus:
// dir =  1 -> horario
// dir = -1 -> anti-horario
static void rubrik_rotate_slice(unsigned char cube[RUBRIK_DIM][RUBRIK_DIM][RUBRIK_DIM],
                                int axis, int slice, int dir)
{
    unsigned char temp[RUBRIK_DIM][RUBRIK_DIM];

    for (int i = 0; i < RUBRIK_DIM; i++) {
        for (int j = 0; j < RUBRIK_DIM; j++) {
            unsigned char val;
            if (axis == 0)      val = cube[slice][i][j]; // Eixo X
            else if (axis == 1) val = cube[i][slice][j]; // Eixo Y
            else                val = cube[i][j][slice]; // Eixo Z

            if (dir > 0) temp[j][RUBRIK_DIM - 1 - i] = val;
            else         temp[RUBRIK_DIM - 1 - j][i] = val;
        }
    }

    for (int i = 0; i < RUBRIK_DIM; i++) {
        for (int j = 0; j < RUBRIK_DIM; j++) {
            if (axis == 0)      cube[slice][i][j] = temp[i][j];
            else if (axis == 1) cube[i][slice][j] = temp[i][j];
            else                cube[i][j][slice] = temp[i][j];
        }
    }
}

static void rubrik_process_cube(unsigned char *block, bool reverse)
{
    unsigned char cube[RUBRIK_DIM][RUBRIK_DIM][RUBRIK_DIM];
    const char *key = RUBRIK_KEY;
    int key_len = (int)strlen(key);

    int idx = 0;
    for (int x = 0; x < RUBRIK_DIM; x++) {
        for (int y = 0; y < RUBRIK_DIM; y++) {
            for (int z = 0; z < RUBRIK_DIM; z++) {
                cube[x][y][z] = block[idx++];
            }
        }
    }

    if (!reverse) {
        for (int k = 0; k < key_len; k++) {
            unsigned char c = (unsigned char)key[k];
            int axis  = (c + k) % 3;
            int slice = (c / 3 + k) % RUBRIK_DIM;
            int dir   = (c % 2 == 0) ? 1 : -1;
            rubrik_rotate_slice(cube, axis, slice, dir);
        }
    } else {
        for (int k = key_len - 1; k >= 0; k--) {
            unsigned char c = (unsigned char)key[k];
            int axis  = (c + k) % 3;
            int slice = (c / 3 + k) % RUBRIK_DIM;
            int dir   = (c % 2 == 0) ? -1 : 1;
            rubrik_rotate_slice(cube, axis, slice, dir);
        }
    }

    idx = 0;
    for (int x = 0; x < RUBRIK_DIM; x++) {
        for (int y = 0; y < RUBRIK_DIM; y++) {
            for (int z = 0; z < RUBRIK_DIM; z++) {
                block[idx++] = cube[x][y][z];
            }
        }
    }
}

void rubrik_encrypt(void *data, size_t size)
{
    unsigned char *bytes = (unsigned char *)data;
    const char *key = RUBRIK_KEY;
    size_t key_len = strlen(key);

    for (size_t offset = 0; offset + RUBRIK_CUBE_SIZE <= size; offset += RUBRIK_CUBE_SIZE) {
        rubrik_process_cube(bytes + offset, false);
    }

    if (size >= RUBRIK_CUBE_SIZE && (size % RUBRIK_CUBE_SIZE) != 0) {
        rubrik_process_cube(bytes + (size - RUBRIK_CUBE_SIZE), false);
    }

    for (size_t i = 0; i < size; i++) {
        bytes[i] ^= (unsigned char)key[i % key_len];
    }
}

void rubrik_decrypt(void *data, size_t size)
{
    unsigned char *bytes = (unsigned char *)data;
    const char *key = RUBRIK_KEY;
    size_t key_len = strlen(key);

    for (size_t i = 0; i < size; i++) {
        bytes[i] ^= (unsigned char)key[i % key_len];
    }

    if (size >= RUBRIK_CUBE_SIZE && (size % RUBRIK_CUBE_SIZE) != 0) {
        rubrik_process_cube(bytes + (size - RUBRIK_CUBE_SIZE), true);
    }

    for (size_t offset = 0; offset + RUBRIK_CUBE_SIZE <= size; offset += RUBRIK_CUBE_SIZE) {
        rubrik_process_cube(bytes + offset, true);
    }
}

size_t rubrik_fwrite(const void *ptr, size_t size, size_t count, FILE *stream)
{
    if (size == 0 || count == 0 || stream == NULL) return 0;

    unsigned char *temp = (unsigned char *)malloc(size);
    if (temp == NULL) return 0;

    size_t written = 0;
    const unsigned char *src = (const unsigned char *)ptr;

    for (size_t i = 0; i < count; i++) {
        memcpy(temp, src + i * size, size);
        rubrik_encrypt(temp, size);
        if (fwrite(temp, size, 1, stream) != 1) break;
        written++;
    }

    free(temp);
    return written;
}

size_t rubrik_fread(void *ptr, size_t size, size_t count, FILE *stream)
{
    if (size == 0 || count == 0 || stream == NULL) return 0;

    size_t read_count = fread(ptr, size, count, stream);
    unsigned char *dst = (unsigned char *)ptr;

    for (size_t i = 0; i < read_count; i++) {
        rubrik_decrypt(dst + i * size, size);
    }

    return read_count;
}

#endif
