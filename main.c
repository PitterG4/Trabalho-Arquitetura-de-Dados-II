#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "btree.c"
#include "hashtable.c"
#include "rubrik.c"

#define INTERVAL 50

typedef struct {
    int id;
    char category[40];
    char brand[20];
    float price;
    char end_line;
} Product;

typedef struct {
    int id;
    int product_id;
    int user_id;
    char event_time[25];
    char event_type[15];
    char end_line;
} Access;

typedef struct {
    int idx;
    int id;
} Index;

Index *product_index = NULL;
int product_clusters = 0;

Index *access_index = NULL;
int access_clusters = 0;

BTreeNode *product_btree = NULL;
HashTable access_hash;
bool access_hash_ready = false;

double get_time_ms()
{
#ifdef _WIN32
    LARGE_INTEGER freq, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart * 1000.0 / (double)freq.QuadPart;
#else
    return (double)clock() * 1000.0 / CLOCKS_PER_SEC;
#endif
}

double build_product_btree()
{
    if (!rubrik_require_key(false)) return 0.0;

    double start = get_time_ms();

    btree_free(product_btree);
    product_btree = NULL;

    FILE *binary = fopen("data/produtos.bin", "rb");
    if (binary == NULL) return 0.0;

    Product buffer;
    long long offset = 0;

    while (rubrik_fread(&buffer, sizeof(Product), 1, binary) == 1) {
        btree_insert(&product_btree, buffer.id, offset);
        offset += (long long)sizeof(Product);
    }

    fclose(binary);
    return get_time_ms() - start;
}

double build_access_hash()
{
    if (!rubrik_require_key(false)) return 0.0;

    double start = get_time_ms();

    if (access_hash_ready) hash_free(&access_hash);
    else hash_init(&access_hash);

    FILE *binary = fopen("data/acessos.bin", "rb");
    if (binary == NULL) return 0.0;

    Access buffer;
    long long offset = 0;

    while (rubrik_fread(&buffer, sizeof(Access), 1, binary) == 1) {
        hash_insert(&access_hash, buffer.user_id, offset);
        offset += (long long)sizeof(Access);
    }

    fclose(binary);
    access_hash_ready = true;
    return get_time_ms() - start;
}

// Preenche o texto com espacos em branco no final para manter tamanho fixo
void format_text(char *destination, const char *source, int size)
{
    snprintf(destination, size, "%-*s", size - 1, source);
}

// Constroi o indice parcial pulando de INTERVAL em INTERVAL com fseek
Index *build_index(const char *file_name, int record_size, int *clusters)
{
    if (!rubrik_require_key(false)) {
        *clusters = 0;
        return NULL;
    }

    FILE *binary = fopen(file_name, "rb");
    if (binary == NULL) return NULL;

    fseek(binary, 0, SEEK_END);
    int elements_amount = ftell(binary) / record_size;

    *clusters = (elements_amount + INTERVAL - 1) / INTERVAL;
    Index *index = malloc((*clusters) * sizeof(Index));
    unsigned char *raw = malloc(record_size);

    for (int i = 0; i < *clusters; i++) {
        int id;
        fseek(binary, i * INTERVAL * record_size, SEEK_SET);
        rubrik_fread(raw, record_size, 1, binary);
        memcpy(&id, raw, sizeof(int));

        index[i].idx = i * INTERVAL;
        index[i].id = id;
    }

    free(raw);
    fclose(binary);
    return index;
}

void rebuild_product_index()
{
    free(product_index);
    product_index = build_index("data/produtos.bin", sizeof(Product), &product_clusters);
}

void rebuild_access_index()
{
    free(access_index);
    access_index = build_index("data/acessos.bin", sizeof(Access), &access_clusters);
}

void save_index(const char *file_name, Index *index, int clusters)
{
    FILE *index_file = fopen(file_name, "wb");
    if (index_file != NULL) {
        fwrite(index, sizeof(Index), clusters, index_file);
        fclose(index_file);
    }
}

Index *load_index(const char *index_name, const char *data_name, int record_size, int *clusters)
{
    FILE *index_file = fopen(index_name, "rb");
    if (index_file != NULL) {
        fseek(index_file, 0, SEEK_END);
        *clusters = ftell(index_file) / sizeof(Index);
        rewind(index_file);

        Index *index = malloc((*clusters) * sizeof(Index));
        fread(index, sizeof(Index), *clusters, index_file);
        fclose(index_file);
        return index;
    }

    return build_index(data_name, record_size, clusters);
}

// Converte os CSVs já ordenados pra binario na pasta data
void insert_initial_data()
{
    if (!rubrik_require_key(true)) return;

    FILE *product_text = fopen("data/produtos.csv", "r");
    FILE *access_text = fopen("data/acessos.csv", "r");

    // Se dados não existirem, roda download.py
    if (product_text == NULL || access_text == NULL) {
        if (product_text != NULL) fclose(product_text);
        if (access_text != NULL) fclose(access_text);

        system("python download.py");

        product_text = fopen("data/produtos.csv", "r");
        access_text = fopen("data/acessos.csv", "r");
        if (product_text == NULL || access_text == NULL) return;
    }

    FILE *product_binary = fopen("data/produtos.bin", "wb");
    char line[256] = {0};

    while (fgets(line, sizeof(line), product_text) != NULL) {
        Product product;
        char category[40] = {0};
        char brand[20] = {0};

        sscanf(line, "%d,%39[^,],%19[^,],%f", &product.id, category, brand, &product.price);
        format_text(product.category, category, sizeof(product.category));
        format_text(product.brand, brand, sizeof(product.brand));
        product.end_line = '\n';

        rubrik_fwrite(&product, sizeof(Product), 1, product_binary);
    }

    fclose(product_text);
    fclose(product_binary);

    FILE *access_binary = fopen("data/acessos.bin", "wb");

    while (fgets(line, sizeof(line), access_text) != NULL) {
        Access access;
        char event_time[25] = {0};
        char event_type[15] = {0};

        sscanf(line, "%d,%d,%d,%24[^,],%14[^\r\n]",
               &access.id, &access.product_id, &access.user_id, event_time, event_type);
        format_text(access.event_time, event_time, sizeof(access.event_time));
        format_text(access.event_type, event_type, sizeof(access.event_type));
        access.end_line = '\n';

        rubrik_fwrite(&access, sizeof(Access), 1, access_binary);
    }

    fclose(access_text);
    fclose(access_binary);

    rebuild_product_index();
    rebuild_access_index();
    save_index("data/produtos_index.bin", product_index, product_clusters);
    save_index("data/acessos_index.bin", access_index, access_clusters);

    printf("Arquivos binarios gerados na pasta data/!\n");
}

void show_products()
{
    if (!rubrik_require_key(false)) return;

    int start_position, amount;
    printf("Posicao inicial: ");
    scanf("%d", &start_position);
    printf("Quantidade (0 = tudo): ");
    scanf("%d", &amount);
    getchar();

    FILE *binary = fopen("data/produtos.bin", "rb");
    if (binary == NULL) return;

    fseek(binary, start_position * sizeof(Product), SEEK_SET);

    Product buffer;
    int count = 0;

    while (rubrik_fread(&buffer, sizeof(Product), 1, binary) == 1) {
        printf("ID: %d | Categoria: %s | Marca: %s | Preco: %.2f\n",
               buffer.id, buffer.category, buffer.brand, buffer.price);
        count++;
        if (amount > 0 && count >= amount) break;
    }

    fclose(binary);
}

void show_accesses()
{
    if (!rubrik_require_key(false)) return;

    int start_position, amount;
    printf("Posicao inicial: ");
    scanf("%d", &start_position);
    printf("Quantidade (0 = tudo): ");
    scanf("%d", &amount);
    getchar();

    FILE *binary = fopen("data/acessos.bin", "rb");
    if (binary == NULL) return;

    fseek(binary, start_position * sizeof(Access), SEEK_SET);

    Access buffer;
    int count = 0;

    while (rubrik_fread(&buffer, sizeof(Access), 1, binary) == 1) {
        printf("ID: %d | Produto: %d | Usuario: %d | Data: %s | Tipo: %s\n",
               buffer.id, buffer.product_id, buffer.user_id, buffer.event_time, buffer.event_type);
        count++;
        if (amount > 0 && count >= amount) break;
    }

    fclose(binary);
}

void binary_search_product()
{
    if (!rubrik_require_key(false)) return;

    int target_id;
    Product buffer;

    printf("Digite o ID do produto para buscar: ");
    scanf("%d", &target_id);
    getchar();

    FILE *binary = fopen("data/produtos.bin", "rb");
    if (binary == NULL) return;

    fseek(binary, 0, SEEK_END);
    int elements_amount = ftell(binary) / sizeof(Product);

    int first = 0;
    int last = elements_amount - 1;
    int comparison = 0;
    int found = -1;

    clock_t start = clock();

    while (first <= last) {
        int mid = (first + last) / 2;

        fseek(binary, mid * sizeof(Product), SEEK_SET);
        rubrik_fread(&buffer, sizeof(Product), 1, binary);

        comparison++;

        if (target_id == buffer.id) {
            found = mid;
            break;
        }
        else if (target_id < buffer.id) {
            last = mid - 1;
        }
        else {
            first = mid + 1;
        }
    }

    clock_t finish = clock();
    double time_spent = (double)(finish - start) / CLOCKS_PER_SEC;

    fclose(binary);

    if (found != -1) {
        printf("\nProduto encontrado no byte %d.\n", (int)(found * sizeof(Product)));
        printf("ID: %d | Categoria: %s | Marca: %s | Preco: %.2f\n",
               buffer.id, buffer.category, buffer.brand, buffer.price);
    } else {
        printf("\nProduto nao encontrado.\n");
    }

    printf("Comparacoes: %d\n", comparison);
    printf("Tempo gasto: %f segundos\n", time_spent);
}

void binary_search_access()
{
    if (!rubrik_require_key(false)) return;

    int target_id;
    Access buffer;

    printf("Digite o ID do acesso para buscar: ");
    scanf("%d", &target_id);
    getchar();

    FILE *binary = fopen("data/acessos.bin", "rb");
    if (binary == NULL) return;

    fseek(binary, 0, SEEK_END);
    int elements_amount = ftell(binary) / sizeof(Access);

    int first = 0;
    int last = elements_amount - 1;
    int comparison = 0;
    int found = -1;

    clock_t start = clock();

    while (first <= last) {
        int mid = (first + last) / 2;

        fseek(binary, mid * sizeof(Access), SEEK_SET);
        rubrik_fread(&buffer, sizeof(Access), 1, binary);

        comparison++;

        if (target_id == buffer.id) {
            found = mid;
            break;
        }
        else if (target_id < buffer.id) {
            last = mid - 1;
        }
        else {
            first = mid + 1;
        }
    }

    clock_t finish = clock();
    double time_spent = (double)(finish - start) / CLOCKS_PER_SEC;

    fclose(binary);

    if (found != -1) {
        printf("\nAcesso encontrado no byte %d.\n", (int)(found * sizeof(Access)));
        printf("ID: %d | Produto: %d | Usuario: %d | Data: %s | Tipo: %s\n",
               buffer.id, buffer.product_id, buffer.user_id, buffer.event_time, buffer.event_type);
    } else {
        printf("\nAcesso nao encontrado.\n");
    }

    printf("Comparacoes: %d\n", comparison);
    printf("Tempo gasto: %f segundos\n", time_spent);
}

bool search_product_partial_index(int target_id, Product *out, int *out_pos, int *comparisons)
{
    if (product_index == NULL || product_clusters == 0) return false;
    if (!rubrik_require_key(false)) return false;

    int first = 0;
    int last = product_clusters - 1;
    int cluster_index = 0;
    int comps = 0;

    while (first <= last) {
        int mid = (first + last) / 2;
        comps++;

        if (target_id == product_index[mid].id) {
            cluster_index = mid;
            break;
        } else if (target_id < product_index[mid].id) {
            last = mid - 1;
        } else {
            cluster_index = mid;
            first = mid + 1;
        }
    }

    FILE *binary = fopen("data/produtos.bin", "rb");
    if (binary == NULL) return false;

    fseek(binary, product_index[cluster_index].idx * sizeof(Product), SEEK_SET);

    Product buffer;
    int found = -1;

    for (int i = 0; i < INTERVAL; i++) {
        if (rubrik_fread(&buffer, sizeof(Product), 1, binary) != 1) break;
        comps++;

        if (target_id == buffer.id) {
            found = product_index[cluster_index].idx + i;
            break;
        }
        if (buffer.id > target_id) break;
    }
    fclose(binary);

    if (comparisons) *comparisons = comps;
    if (found != -1) {
        if (out) *out = buffer;
        if (out_pos) *out_pos = found;
        return true;
    }
    return false;
}

void index_search_product()
{
    if (!rubrik_require_key(false)) return;

    int target_id;
    printf("Digite o ID do produto para buscar: ");
    scanf("%d", &target_id);
    getchar();

    Product buffer;
    int found = -1;
    int comparisons = 0;

    if (search_product_partial_index(target_id, &buffer, &found, &comparisons)) {
        printf("Produto %d encontrado no byte %d! Comparacoes: %d\n",
               target_id, (int)(found * sizeof(Product)), comparisons);
        printf("ID: %d | Categoria: %s | Marca: %s | Preco: %.2f\n",
               buffer.id, buffer.category, buffer.brand, buffer.price);
    } else {
        printf("Produto %d nao encontrado! Comparacoes: %d\n", target_id, comparisons);
    }
}

void index_search_access()
{
    if (!rubrik_require_key(false)) return;

    int target_id;
    printf("Digite o ID do acesso para buscar: ");
    scanf("%d", &target_id);
    getchar();

    int first = 0;
    int last = access_clusters - 1;
    int cluster_index = 0;
    int comparisons = 0;

    while (first <= last) {
        int mid = (first + last) / 2;

        comparisons++;

        if (target_id == access_index[mid].id) {
            cluster_index = mid;
            break;
        } else if (target_id < access_index[mid].id) {
            last = mid - 1;
        } else {
            cluster_index = mid;
            first = mid + 1;
        }
    }

    FILE *binary = fopen("data/acessos.bin", "rb");
    if (binary == NULL) return;

    fseek(binary, access_index[cluster_index].idx * sizeof(Access), SEEK_SET);

    Access buffer;
    int found = -1;

    for (int i = 0; i < INTERVAL; i++) {
        if (rubrik_fread(&buffer, sizeof(Access), 1, binary) != 1) break;
        comparisons++;

        if (target_id == buffer.id) {
            found = access_index[cluster_index].idx + i;
            break;
        }
        if (buffer.id > target_id) break;
    }
    fclose(binary);

    if (found != -1) {
        printf("Acesso %d encontrado no byte %d! Comparacoes: %d\n",
               target_id, (int)(found * sizeof(Access)), comparisons);
        printf("ID: %d | Produto: %d | Usuario: %d | Data: %s | Tipo: %s\n",
               buffer.id, buffer.product_id, buffer.user_id, buffer.event_time, buffer.event_type);
    } else {
        printf("Acesso %d nao encontrado! Comparacoes: %d\n", target_id, comparisons);
    }
}

void add_product()
{
    Product new_product;
    char category[100] = {0};
    char brand[100] = {0};

    printf("ID do produto: ");
    scanf("%d", &new_product.id);
    getchar();

    printf("Categoria: ");
    fgets(category, sizeof(category), stdin);
    category[strcspn(category, "\r\n")] = '\0';

    printf("Marca: ");
    fgets(brand, sizeof(brand), stdin);
    brand[strcspn(brand, "\r\n")] = '\0';

    printf("Preco: ");
    scanf("%f", &new_product.price);
    getchar();

    if (!rubrik_require_key(true)) return;

    format_text(new_product.category, category, sizeof(new_product.category));
    format_text(new_product.brand, brand, sizeof(new_product.brand));
    new_product.end_line = '\n';

    FILE *binary = fopen("data/produtos.bin", "rb");
    FILE *aux = fopen("data/temp.bin", "wb");
    if (binary == NULL || aux == NULL) return;

    Product buffer;
    bool inserted = false;

    while (rubrik_fread(&buffer, sizeof(Product), 1, binary) == 1) {
        if (!inserted && buffer.id > new_product.id) {
            rubrik_fwrite(&new_product, sizeof(Product), 1, aux);
            inserted = true;
        }
        rubrik_fwrite(&buffer, sizeof(Product), 1, aux);
    }

    if (!inserted) {
        rubrik_fwrite(&new_product, sizeof(Product), 1, aux);
    }

    fclose(binary);
    fclose(aux);

    remove("data/produtos.bin");
    rename("data/temp.bin", "data/produtos.bin");

    rebuild_product_index();
    if (product_btree != NULL) {
        double t = build_product_btree();
        printf("Arvore B recriada em %.4f ms.\n", t);
    }
    printf("Produto adicionado!\n");
}

void add_access()
{
    Access new_access;
    char event_time[100] = {0};
    char event_type[100] = {0};

    printf("ID do acesso: ");
    scanf("%d", &new_access.id);
    printf("ID do produto: ");
    scanf("%d", &new_access.product_id);
    printf("ID do usuario: ");
    scanf("%d", &new_access.user_id);
    getchar();

    printf("Data/hora: ");
    fgets(event_time, sizeof(event_time), stdin);
    event_time[strcspn(event_time, "\r\n")] = '\0';

    printf("Tipo (view, cart, purchase): ");
    fgets(event_type, sizeof(event_type), stdin);
    event_type[strcspn(event_type, "\r\n")] = '\0';

    if (!rubrik_require_key(true)) return;

    format_text(new_access.event_time, event_time, sizeof(new_access.event_time));
    format_text(new_access.event_type, event_type, sizeof(new_access.event_type));
    new_access.end_line = '\n';

    FILE *binary = fopen("data/acessos.bin", "rb");
    FILE *aux = fopen("data/temp.bin", "wb");
    if (binary == NULL || aux == NULL) return;

    Access buffer;
    bool inserted = false;

    while (rubrik_fread(&buffer, sizeof(Access), 1, binary) == 1) {
        if (!inserted && buffer.id > new_access.id) {
            rubrik_fwrite(&new_access, sizeof(Access), 1, aux);
            inserted = true;
        }
        rubrik_fwrite(&buffer, sizeof(Access), 1, aux);
    }

    if (!inserted) {
        rubrik_fwrite(&new_access, sizeof(Access), 1, aux);
    }

    fclose(binary);
    fclose(aux);

    remove("data/acessos.bin");
    rename("data/temp.bin", "data/acessos.bin");

    rebuild_access_index();
    if (access_hash_ready) {
        double t = build_access_hash();
        printf("Tabela Hash recriada em %.4f ms.\n", t);
    }
    printf("Acesso adicionado!\n");
}

void remove_product()
{
    int target_id;
    printf("Digite o ID do produto para remover: ");
    scanf("%d", &target_id);
    getchar();

    if (!rubrik_require_key(true)) return;

    FILE *binary = fopen("data/produtos.bin", "rb");
    FILE *aux = fopen("data/temp.bin", "wb");
    if (binary == NULL || aux == NULL) return;

    Product buffer;
    int offset = 0;

    while (true) {
        fseek(binary, offset, SEEK_SET);
        if (rubrik_fread(&buffer, sizeof(Product), 1, binary) != 1) break;

        if (buffer.id != target_id) {
            rubrik_fwrite(&buffer, sizeof(Product), 1, aux);
        }

        offset += sizeof(Product);
    }

    fclose(binary);
    fclose(aux);

    remove("data/produtos.bin");
    rename("data/temp.bin", "data/produtos.bin");

    rebuild_product_index();
    if (product_btree != NULL) {
        double t = build_product_btree();
        printf("Arvore B recriada em %.4f ms.\n", t);
    }
    printf("Produto removido!\n");
}

void remove_access()
{
    int target_id;
    printf("Digite o ID do acesso para remover: ");
    scanf("%d", &target_id);
    getchar();

    if (!rubrik_require_key(true)) return;

    FILE *binary = fopen("data/acessos.bin", "rb");
    FILE *aux = fopen("data/temp.bin", "wb");
    if (binary == NULL || aux == NULL) return;

    Access buffer;
    int offset = 0;

    while (true) {
        fseek(binary, offset, SEEK_SET);
        if (rubrik_fread(&buffer, sizeof(Access), 1, binary) != 1) break;

        if (buffer.id != target_id) {
            rubrik_fwrite(&buffer, sizeof(Access), 1, aux);
        }

        offset += sizeof(Access);
    }

    fclose(binary);
    fclose(aux);

    remove("data/acessos.bin");
    rename("data/temp.bin", "data/acessos.bin");

    rebuild_access_index();
    if (access_hash_ready) {
        double t = build_access_hash();
        printf("Tabela Hash recriada em %.4f ms.\n", t);
    }
    printf("Acesso removido!\n");
}

void show_queries()
{
    if (!rubrik_require_key(false)) return;

    printf("\nCONSULTAS DO E-COMMERCE:\n");

    FILE *access_file = fopen("data/acessos.bin", "rb");
    if (access_file != NULL) {
        Access access;
        int views = 0, carts = 0, purchases = 0, total = 0;

        while (rubrik_fread(&access, sizeof(Access), 1, access_file) == 1) {
            total++;
            if (strncmp(access.event_type, "view", 4) == 0) views++;
            else if (strncmp(access.event_type, "cart", 4) == 0) carts++;
            else if (strncmp(access.event_type, "purchase", 8) == 0) purchases++;
        }
        fclose(access_file);

        printf("\n1) Eventos (Total: %d):\n", total);
        printf("   - Visualizacoes (view): %d\n", views);
        printf("   - Carrinho (cart):      %d\n", carts);
        printf("   - Compras (purchase):   %d\n", purchases);
        if (views > 0) {
            printf("   - Conversao (compras / visualizacoes): %.2f%%\n", (purchases * 100.0) / views);
        }
    }

    FILE *product_file = fopen("data/produtos.bin", "rb");
    if (product_file != NULL) {
        Product product, max_product, min_product;
        int count = 0;
        double sum = 0.0;

        while (rubrik_fread(&product, sizeof(Product), 1, product_file) == 1) {
            if (count == 0 || product.price > max_product.price) max_product = product;
            if (count == 0 || (product.price > 0 && product.price < min_product.price)) min_product = product;
            sum += product.price;
            count++;
        }
        fclose(product_file);

        if (count > 0) {
            printf("\n2) Precos (%d produtos):\n", count);
            printf("   - Preco medio: $%.2f\n", sum / count);
            printf("   - Mais caro: ID %d | Marca: %s -> $%.2f\n", max_product.id, max_product.brand, max_product.price);
            printf("   - Mais barato: ID %d |  Marca: %s -> $%.2f\n", min_product.id, min_product.brand, min_product.price);
        }
    }
}

bool search_product_btree(int target_id, Product *out, int *comparisons)
{
    int comps = 0;
    long long offset = btree_search(product_btree, target_id, &comps);
    if (comparisons) *comparisons = comps;
    if (offset < 0) return false;

    if (!rubrik_require_key(false)) return false;

    FILE *binary = fopen("data/produtos.bin", "rb");
    if (binary == NULL) return false;

    fseek(binary, (long)offset, SEEK_SET);
    bool ok = (rubrik_fread(out, sizeof(Product), 1, binary) == 1);
    fclose(binary);
    return ok;
}

int search_access_exhaustive(int target_user_id, Access *sample_out)
{
    if (!rubrik_require_key(false)) return 0;

    FILE *binary = fopen("data/acessos.bin", "rb");
    if (binary == NULL) return 0;

    Access buffer;
    int count = 0;

    while (rubrik_fread(&buffer, sizeof(Access), 1, binary) == 1) {
        if (buffer.user_id == target_user_id) {
            if (count == 0 && sample_out) *sample_out = buffer;
            count++;
        }
    }

    fclose(binary);
    return count;
}

int search_access_hash(int target_user_id, Access *sample_out)
{
    if (!access_hash_ready) return 0;
    if (!rubrik_require_key(false)) return 0;

    FILE *binary = fopen("data/acessos.bin", "rb");
    if (binary == NULL) return 0;

    unsigned int idx = hash_key(target_user_id);
    HashNode *cur = access_hash.buckets[idx];
    Access buffer;
    int count = 0;

    while (cur != NULL) {
        if (cur->key == target_user_id) {
            fseek(binary, (long)cur->offset, SEEK_SET);
            if (rubrik_fread(&buffer, sizeof(Access), 1, binary) == 1) {
                if (count == 0 && sample_out) *sample_out = buffer;
                count++;
            }
        }
        cur = cur->prox;
    }

    fclose(binary);
    return count;
}

void compare_product_query()
{
    if (product_btree == NULL) {
        printf("Arvore B ainda nao criada. Construindo agora...\n");
        printf("Arvore B criada em %.4f ms.\n", build_product_btree());
    }

    int target_id;
    printf("Digite o ID do produto: ");
    scanf("%d", &target_id);
    getchar();

    Product p1, p2;
    int c1 = 0, c2 = 0;

    double t1_start = get_time_ms();
    bool ok1 = search_product_partial_index(target_id, &p1, NULL, &c1);
    double t1 = get_time_ms() - t1_start;

    double t2_start = get_time_ms();
    bool ok2 = search_product_btree(target_id, &p2, &c2);
    double t2 = get_time_ms() - t2_start;

    if (ok2) {
        printf("\nID: %d | Categoria: %s | Marca: %s | Preco: %.2f\n",
               p2.id, p2.category, p2.brand, p2.price);
    } else {
        printf("\nProduto %d nao encontrado.\n", target_id);
    }

    printf("Indice parcial (arquivo): %.4f ms | Comparacoes: %d | Achou: %s\n", t1, c1, ok1 ? "Sim" : "Nao");
    printf("Arvore B (memoria):       %.4f ms | Comparacoes: %d | Achou: %s\n", t2, c2, ok2 ? "Sim" : "Nao");
}

void compare_access_query()
{
    if (!access_hash_ready) {
        printf("Tabela Hash ainda nao criada. Construindo agora...\n");
        printf("Tabela Hash criada em %.4f ms.\n", build_access_hash());
    }

    int target_user;
    printf("Digite o user_id para buscar em acessos: ");
    scanf("%d", &target_user);
    getchar();

    Access sample;
    double t1_start = get_time_ms();
    int count1 = search_access_exhaustive(target_user, &sample);
    double t1 = get_time_ms() - t1_start;

    double t2_start = get_time_ms();
    int count2 = search_access_hash(target_user, &sample);
    double t2 = get_time_ms() - t2_start;

    if (count2 > 0) {
        printf("\nExemplo encontrado -> ID: %d | Produto: %d | Usuario: %d | Tipo: %s\n",
               sample.id, sample.product_id, sample.user_id, sample.event_type);
    } else {
        printf("\nNenhum acesso encontrado para user_id %d.\n", target_user);
    }

    printf("Busca exaustiva (arquivo): %.4f ms | Ocorrencias: %d\n", t1, count1);
    printf("Tabela Hash (memoria):     %.4f ms | Ocorrencias: %d\n", t2, count2);
}

// Executa todos os experimentos exigidos no Trabalho II e imprime tabelas comparativas
void run_trabalho2_benchmarks()
{
    if (!rubrik_require_key(false)) return;

    printf("\n========== EXPERIMENTOS DO TRABALHO II ==========\n");

    double t_build_btree = build_product_btree();
    double t_build_hash = build_access_hash();

    printf("\n1) Criacao dos indices em memoria:\n");
    printf("   - Arvore B (produtos.bin | pagina %d B | T=%d | max %d chaves | nodo=%u B): %.4f ms\n",
           BTREE_PAGE_SIZE, BTREE_T, BTREE_MAX_KEYS, (unsigned)sizeof(BTreeNode), t_build_btree);
    printf("   - Tabela Hash (acessos.bin -> user_id | %d buckets | encadeamento separado | %d entradas): %.4f ms\n",
           HASH_SIZE, access_hash.total_entries, t_build_hash);

    // Seleciona 5 chaves espalhadas pelo arquivo de produtos
    FILE *pf = fopen("data/produtos.bin", "rb");
    if (pf != NULL) {
        fseek(pf, 0, SEEK_END);
        int total_p = ftell(pf) / sizeof(Product);
        int test_ids[5] = {0};
        Product tmp;

        for (int i = 0; i < 5 && total_p > 0; i++) {
            int pos = (i * (total_p - 1)) / 4;
            fseek(pf, pos * sizeof(Product), SEEK_SET);
            if (rubrik_fread(&tmp, sizeof(Product), 1, pf) == 1) test_ids[i] = tmp.id;
        }
        fclose(pf);

        printf("\n2) Consultas sobre chave de ordenacao (produtos.bin -> id):\n");
        printf("   %-12s | %-10s | %-22s | %-20s\n", "Product ID", "Encontrado", "Indice Parcial (ms)", "Arvore B (ms)");
        printf("   ------------------------------------------------------------------------\n");

        for (int i = 0; i < 5; i++) {
            Product out;
            double s1 = get_time_ms();
            bool ok1 = search_product_partial_index(test_ids[i], &out, NULL, NULL);
            double d1 = get_time_ms() - s1;

            double s2 = get_time_ms();
            bool ok2 = search_product_btree(test_ids[i], &out, NULL);
            double d2 = get_time_ms() - s2;

            printf("   %-12d | %-10s | %-22.4f | %-20.4f\n",
                   test_ids[i], (ok1 && ok2) ? "Sim" : "Nao", d1, d2);
        }
    }

    // Seleciona 5 user_ids espalhados pelo arquivo de acessos
    FILE *af = fopen("data/acessos.bin", "rb");
    if (af != NULL) {
        fseek(af, 0, SEEK_END);
        int total_a = ftell(af) / sizeof(Access);
        int test_users[5] = {0};
        Access tmp;

        for (int i = 0; i < 5 && total_a > 0; i++) {
            int pos = (i * (total_a - 1)) / 4;
            fseek(af, pos * sizeof(Access), SEEK_SET);
            if (rubrik_fread(&tmp, sizeof(Access), 1, af) == 1) test_users[i] = tmp.user_id;
        }
        fclose(af);

        printf("\n3) Consultas sobre coluna nao-chave (acessos.bin -> user_id):\n");
        printf("   %-12s | %-11s | %-22s | %-20s\n", "User ID", "Ocorrencias", "Busca Exaustiva (ms)", "Tabela Hash (ms)");
        printf("   -------------------------------------------------------------------------\n");

        for (int i = 0; i < 5; i++) {
            double s1 = get_time_ms();
            int c1 = search_access_exhaustive(test_users[i], NULL);
            double d1 = get_time_ms() - s1;

            double s2 = get_time_ms();
            int c2 = search_access_hash(test_users[i], NULL);
            double d2 = get_time_ms() - s2;

            printf("   %-12d | %-11d | %-22.4f | %-20.4f\n",
                   test_users[i], (c1 == c2) ? c2 : -1, d1, d2);
        }
    }

    if (!rubrik_require_key(true)) return;

    // Teste 3.3: inclusao e remocao temporaria medindo modificacao incremental e recriacao
    printf("\n4) Inclusao e remocao (modificacao direta vs recriacao do indice):\n");
    printf("   %-28s | %-22s | %-20s\n", "Operacao", "Modificacao (ms)", "Recriacao (ms)");
    printf("   ----------------------------------------------------------------------------\n");

    // Produto temporario no fim do arquivo (mantem ordenacao)
    pf = fopen("data/produtos.bin", "r+b");
    if (pf != NULL) {
        fseek(pf, 0, SEEK_END);
        long long orig_offset = ftell(pf);
        Product last_p = {0};
        if (orig_offset >= (long long)sizeof(Product)) {
            fseek(pf, (long)(orig_offset - (long long)sizeof(Product)), SEEK_SET);
            rubrik_fread(&last_p, sizeof(Product), 1, pf);
        }

        Product test_p;
        test_p.id = last_p.id + 1;
        format_text(test_p.category, "teste.categoria", sizeof(test_p.category));
        format_text(test_p.brand, "teste", sizeof(test_p.brand));
        test_p.price = 99.90f;
        test_p.end_line = '\n';

        fseek(pf, 0, SEEK_END);
        rubrik_fwrite(&test_p, sizeof(Product), 1, pf);
        fclose(pf);

        double s = get_time_ms();
        btree_insert(&product_btree, test_p.id, orig_offset);
        double t_mod_ins = get_time_ms() - s;
        double t_reb_ins = build_product_btree();

        printf("   %-28s | %-22.4f | %-20.4f\n", "Arvore B - Inclusao", t_mod_ins, t_reb_ins);

        // Remove o produto temporario restaurando produtos.bin
        FILE *in = fopen("data/produtos.bin", "rb");
        FILE *out = fopen("data/temp.bin", "wb");
        Product buf;
        while (rubrik_fread(&buf, sizeof(Product), 1, in) == 1) {
            if (buf.id != test_p.id) rubrik_fwrite(&buf, sizeof(Product), 1, out);
        }
        fclose(in);
        fclose(out);
        remove("data/produtos.bin");
        rename("data/temp.bin", "data/produtos.bin");

        s = get_time_ms();
        btree_remove(&product_btree, test_p.id);
        double t_mod_rem = get_time_ms() - s;
        double t_reb_rem = build_product_btree();

        printf("   %-28s | %-22.4f | %-20.4f\n", "Arvore B - Remocao", t_mod_rem, t_reb_rem);
    }

    // Acesso temporario no fim do arquivo
    af = fopen("data/acessos.bin", "r+b");
    if (af != NULL) {
        fseek(af, 0, SEEK_END);
        long long orig_offset = ftell(af);
        Access last_a = {0};
        if (orig_offset >= (long long)sizeof(Access)) {
            fseek(af, (long)(orig_offset - (long long)sizeof(Access)), SEEK_SET);
            rubrik_fread(&last_a, sizeof(Access), 1, af);
        }

        Access test_a;
        test_a.id = last_a.id + 1;
        test_a.product_id = 1000001;
        test_a.user_id = 999999999;
        format_text(test_a.event_time, "2019-10-01 00:00:00 UTC", sizeof(test_a.event_time));
        format_text(test_a.event_type, "view", sizeof(test_a.event_type));
        test_a.end_line = '\n';

        fseek(af, 0, SEEK_END);
        rubrik_fwrite(&test_a, sizeof(Access), 1, af);
        fclose(af);

        double s = get_time_ms();
        hash_insert(&access_hash, test_a.user_id, orig_offset);
        double t_mod_ins = get_time_ms() - s;
        double t_reb_ins = build_access_hash();

        printf("   %-28s | %-22.4f | %-20.4f\n", "Tabela Hash - Inclusao", t_mod_ins, t_reb_ins);

        // Remove o acesso temporario restaurando acessos.bin
        FILE *in = fopen("data/acessos.bin", "rb");
        FILE *out = fopen("data/temp.bin", "wb");
        Access buf;
        while (rubrik_fread(&buf, sizeof(Access), 1, in) == 1) {
            if (buf.id != test_a.id) rubrik_fwrite(&buf, sizeof(Access), 1, out);
        }
        fclose(in);
        fclose(out);
        remove("data/acessos.bin");
        rename("data/temp.bin", "data/acessos.bin");

        s = get_time_ms();
        hash_remove(&access_hash, test_a.user_id, orig_offset);
        double t_mod_rem = get_time_ms() - s;
        double t_reb_rem = build_access_hash();

        printf("   %-28s | %-22.4f | %-20.4f\n", "Tabela Hash - Remocao", t_mod_rem, t_reb_rem);
    }

    printf("\n=================================================\n");
}

void menu_trabalho2()
{
    while (true) {
        int opt;
        printf("\n[1] - Criar ou recriar indices\n");
        printf("[2] - Consultar produto\n");
        printf("[3] - Consultar acessos por usuario\n");
        printf("[4] - Executar experimentos\n");
        printf("[0] - Voltar\n");
        printf("\nEscolha: ");

        scanf("%1d", &opt);
        getchar();

        if (opt == 1) {
            double tb = build_product_btree();
            double th = build_access_hash();
            printf("Arvore B criada em %.4f ms (pagina=%d B, T=%d, max %d chaves/nodo, sizeof=%u B).\n",
                   tb, BTREE_PAGE_SIZE, BTREE_T, BTREE_MAX_KEYS, (unsigned)sizeof(BTreeNode));
            printf("Tabela Hash criada em %.4f ms (%d buckets, encadeamento separado, %d entradas).\n",
                   th, HASH_SIZE, access_hash.total_entries);
        } else if (opt == 2) {
            compare_product_query();
        } else if (opt == 3) {
            compare_access_query();
        } else if (opt == 4) {
            run_trabalho2_benchmarks();
        } else if (opt == 0) {
            return;
        } else {
            printf("Selecione uma opcao correta.\n");
        }
    }
}

int main()
{
    system("python download.py");
    insert_initial_data();

    while (true) {
        int user;
        printf("\n[1] - Inserir dados iniciais\n");
        printf("[2] - Mostrar dados\n");
        printf("[3] - Busca binaria\n");
        printf("[4] - Busca por indice parcial\n");
        printf("[5] - Inserir registro\n");
        printf("[6] - Remover registro\n");
        printf("[7] - Consultas do e-commerce\n");
        printf("[8] - Baixar tabela (download.py)\n");
        printf("[9] - Indices em memoria\n");
        printf("[0] - Encerrar programa\n");
        printf("\nEscolha o que deseja fazer: ");

        scanf("%1d", &user);
        getchar();

        if (user == 1) {
            insert_initial_data();
        } else if (user == 7) {
            show_queries();
        } else if (user == 8) {
            system("python download.py");
            insert_initial_data();
        } else if (user == 9) {
            menu_trabalho2();
        } else if (user == 0) {
            goto cleanup;
        } else if (user >= 2 && user <= 6) {
            int file_option;
            printf("Arquivo ([1] - Produtos | [2] - Acessos): ");
            scanf("%1d", &file_option);
            getchar();

            if (file_option == 1) {
                switch (user) {
                    case 2: show_products(); break;
                    case 3: binary_search_product(); break;
                    case 4: index_search_product(); break;
                    case 5: add_product(); break;
                    case 6: remove_product(); break;
                }
            } else if (file_option == 2) {
                switch (user) {
                    case 2: show_accesses(); break;
                    case 3: binary_search_access(); break;
                    case 4: index_search_access(); break;
                    case 5: add_access(); break;
                    case 6: remove_access(); break;
                }
            }
        } else {
            printf("Selecione uma opcao correta.\n");
        }
    }

cleanup:
    save_index("data/produtos_index.bin", product_index, product_clusters);
    save_index("data/acessos_index.bin", access_index, access_clusters);
    btree_free(product_btree);
    if (access_hash_ready) hash_free(&access_hash);
    free(product_index);
    free(access_index);
    printf("\nPrograma concluido.\n");
    return 0;
}
