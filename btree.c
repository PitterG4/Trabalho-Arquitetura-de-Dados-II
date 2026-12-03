#include <stdlib.h>
#include <stdbool.h>

// Ordem calculada para pagina de 4096 bytes (48*T - 8 <= 4096 -> T = 85)
#define BTREE_PAGE_SIZE 4096
#define BTREE_T 85
#define BTREE_MAX_KEYS (2 * BTREE_T - 1)
#define BTREE_MAX_CHILDREN (2 * BTREE_T)

typedef struct {
    int key;
    long long offset;
} BTreeEntry;

typedef struct BTreeNode {
    BTreeEntry entries[BTREE_MAX_KEYS];
    struct BTreeNode *children[BTREE_MAX_CHILDREN];
    int numKeys;
    bool isLeaf;
} BTreeNode;

BTreeNode *btree_create_node(bool isLeaf)
{
    BTreeNode *node = (BTreeNode *)malloc(sizeof(BTreeNode));
    node->isLeaf = isLeaf;
    node->numKeys = 0;
    for (int i = 0; i < BTREE_MAX_CHILDREN; i++) {
        node->children[i] = NULL;
    }
    return node;
}

long long btree_search(BTreeNode *root, int key, int *comparisons)
{
    if (root == NULL) return -1;

    int i = 0;
    while (i < root->numKeys && key > root->entries[i].key) {
        if (comparisons) (*comparisons)++;
        i++;
    }

    if (i < root->numKeys) {
        if (comparisons) (*comparisons)++;
        if (root->entries[i].key == key) {
            return root->entries[i].offset;
        }
    }

    if (root->isLeaf) return -1;

    return btree_search(root->children[i], key, comparisons);
}

void btree_split_child(BTreeNode *parent, int index, BTreeNode *child)
{
    BTreeNode *newChild = btree_create_node(child->isLeaf);
    newChild->numKeys = BTREE_T - 1;

    for (int j = 0; j < BTREE_T - 1; j++) {
        newChild->entries[j] = child->entries[j + BTREE_T];
    }

    if (!child->isLeaf) {
        for (int j = 0; j < BTREE_T; j++) {
            newChild->children[j] = child->children[j + BTREE_T];
        }
    }

    child->numKeys = BTREE_T - 1;

    for (int j = parent->numKeys; j >= index + 1; j--) {
        parent->children[j + 1] = parent->children[j];
    }
    parent->children[index + 1] = newChild;

    for (int j = parent->numKeys - 1; j >= index; j--) {
        parent->entries[j + 1] = parent->entries[j];
    }

    parent->entries[index] = child->entries[BTREE_T - 1];
    parent->numKeys++;
}

void btree_insert_non_full(BTreeNode *node, BTreeEntry entry)
{
    int i = node->numKeys - 1;

    if (node->isLeaf) {
        while (i >= 0 && node->entries[i].key > entry.key) {
            node->entries[i + 1] = node->entries[i];
            i--;
        }
        node->entries[i + 1] = entry;
        node->numKeys++;
    } else {
        while (i >= 0 && node->entries[i].key > entry.key) {
            i--;
        }
        i++;

        if (node->children[i]->numKeys == BTREE_MAX_KEYS) {
            btree_split_child(node, i, node->children[i]);
            if (entry.key > node->entries[i].key) {
                i++;
            }
        }
        btree_insert_non_full(node->children[i], entry);
    }
}

void btree_insert(BTreeNode **root, int key, long long offset)
{
    BTreeEntry entry = { key, offset };

    if (*root == NULL) {
        *root = btree_create_node(true);
        (*root)->entries[0] = entry;
        (*root)->numKeys = 1;
        return;
    }

    BTreeNode *r = *root;
    if (r->numKeys == BTREE_MAX_KEYS) {
        BTreeNode *newRoot = btree_create_node(false);
        newRoot->children[0] = r;
        btree_split_child(newRoot, 0, r);

        int i = 0;
        if (newRoot->entries[0].key < entry.key) {
            i++;
        }
        btree_insert_non_full(newRoot->children[i], entry);
        *root = newRoot;
    } else {
        btree_insert_non_full(r, entry);
    }
}

int btree_find_key(BTreeNode *node, int k)
{
    int idx = 0;
    while (idx < node->numKeys && node->entries[idx].key < k) {
        idx++;
    }
    return idx;
}

BTreeEntry btree_get_pred(BTreeNode *node, int idx)
{
    BTreeNode *cur = node->children[idx];
    while (!cur->isLeaf) cur = cur->children[cur->numKeys];
    return cur->entries[cur->numKeys - 1];
}

BTreeEntry btree_get_succ(BTreeNode *node, int idx)
{
    BTreeNode *cur = node->children[idx + 1];
    while (!cur->isLeaf) cur = cur->children[0];
    return cur->entries[0];
}

void btree_merge(BTreeNode *node, int idx)
{
    BTreeNode *child = node->children[idx];
    BTreeNode *sibling = node->children[idx + 1];

    child->entries[BTREE_T - 1] = node->entries[idx];

    for (int i = 0; i < sibling->numKeys; i++) {
        child->entries[i + BTREE_T] = sibling->entries[i];
    }

    if (!child->isLeaf) {
        for (int i = 0; i <= sibling->numKeys; i++) {
            child->children[i + BTREE_T] = sibling->children[i];
        }
    }

    for (int i = idx + 1; i < node->numKeys; i++) {
        node->entries[i - 1] = node->entries[i];
    }

    for (int i = idx + 2; i <= node->numKeys; i++) {
        node->children[i - 1] = node->children[i];
    }

    child->numKeys += sibling->numKeys + 1;
    node->numKeys--;

    free(sibling);
}

void btree_borrow_from_prev(BTreeNode *node, int idx)
{
    BTreeNode *child = node->children[idx];
    BTreeNode *sibling = node->children[idx - 1];

    for (int i = child->numKeys - 1; i >= 0; i--) {
        child->entries[i + 1] = child->entries[i];
    }

    if (!child->isLeaf) {
        for (int i = child->numKeys; i >= 0; i--) {
            child->children[i + 1] = child->children[i];
        }
    }

    child->entries[0] = node->entries[idx - 1];

    if (!child->isLeaf) {
        child->children[0] = sibling->children[sibling->numKeys];
    }

    node->entries[idx - 1] = sibling->entries[sibling->numKeys - 1];

    child->numKeys++;
    sibling->numKeys--;
}

void btree_borrow_from_next(BTreeNode *node, int idx)
{
    BTreeNode *child = node->children[idx];
    BTreeNode *sibling = node->children[idx + 1];

    child->entries[child->numKeys] = node->entries[idx];

    if (!child->isLeaf) {
        child->children[child->numKeys + 1] = sibling->children[0];
    }

    node->entries[idx] = sibling->entries[0];

    for (int i = 1; i < sibling->numKeys; i++) {
        sibling->entries[i - 1] = sibling->entries[i];
    }

    if (!sibling->isLeaf) {
        for (int i = 1; i <= sibling->numKeys; i++) {
            sibling->children[i - 1] = sibling->children[i];
        }
    }

    child->numKeys++;
    sibling->numKeys--;
}

void btree_fill(BTreeNode *node, int idx)
{
    if (idx != 0 && node->children[idx - 1]->numKeys >= BTREE_T) {
        btree_borrow_from_prev(node, idx);
    } else if (idx != node->numKeys && node->children[idx + 1]->numKeys >= BTREE_T) {
        btree_borrow_from_next(node, idx);
    } else {
        if (idx != node->numKeys) btree_merge(node, idx);
        else btree_merge(node, idx - 1);
    }
}

void btree_remove_node(BTreeNode *node, int k);

void btree_remove_from_leaf(BTreeNode *node, int idx)
{
    for (int i = idx + 1; i < node->numKeys; i++) {
        node->entries[i - 1] = node->entries[i];
    }
    node->numKeys--;
}

void btree_remove_from_non_leaf(BTreeNode *node, int idx)
{
    int k = node->entries[idx].key;

    if (node->children[idx]->numKeys >= BTREE_T) {
        BTreeEntry pred = btree_get_pred(node, idx);
        node->entries[idx] = pred;
        btree_remove_node(node->children[idx], pred.key);
    } else if (node->children[idx + 1]->numKeys >= BTREE_T) {
        BTreeEntry succ = btree_get_succ(node, idx);
        node->entries[idx] = succ;
        btree_remove_node(node->children[idx + 1], succ.key);
    } else {
        btree_merge(node, idx);
        btree_remove_node(node->children[idx], k);
    }
}

void btree_remove_node(BTreeNode *node, int k)
{
    int idx = btree_find_key(node, k);

    if (idx < node->numKeys && node->entries[idx].key == k) {
        if (node->isLeaf) btree_remove_from_leaf(node, idx);
        else btree_remove_from_non_leaf(node, idx);
    } else {
        if (node->isLeaf) return;

        bool flag = (idx == node->numKeys);

        if (node->children[idx]->numKeys < BTREE_T) {
            btree_fill(node, idx);
        }

        if (flag && idx > node->numKeys) {
            btree_remove_node(node->children[idx - 1], k);
        } else {
            btree_remove_node(node->children[idx], k);
        }
    }
}

void btree_remove(BTreeNode **root, int k)
{
    if (*root == NULL) return;

    btree_remove_node(*root, k);

    if ((*root)->numKeys == 0) {
        BTreeNode *tmp = *root;
        *root = (*root)->isLeaf ? NULL : (*root)->children[0];
        free(tmp);
    }
}

void btree_free(BTreeNode *root)
{
    if (root == NULL) return;
    if (!root->isLeaf) {
        for (int i = 0; i <= root->numKeys; i++) {
            btree_free(root->children[i]);
        }
    }
    free(root);
}
