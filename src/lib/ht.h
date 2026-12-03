#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "def.h"

typedef u32 PHashKey;

enum PNodeState{
    PNodeEmpty   = 0,
    PNodeExist   = 1,
    PNodeTomb    = 2,
};

typedef struct {
    u32 state;
    void *data;
}PHashData;

typedef struct {
    void (*free_node)(void *);              // delete call back
    int (*cmp)(void *, void *, u32);        // return -1 0 -1
}PHashOp;

typedef struct{
    uint32_t count;     // 存活的节点数量
    uint32_t cap;       // 容积
    uint32_t data_size; // 哈希表数据大小，需要固定
    uint32_t tomb;      // 假清理的节点数量
    PHashData* items;
    PHashOp op;
}PHashTable;

PHashTable *ht_new(u64 count,PHashOp op,u32 data_size);

void ht_free(PHashTable *ht);
bool ht_realloc(PHashTable *ht,u64 new_cap);
void ht_check_health(PHashTable *ht);

bool ht_add_data(PHashTable *ht,void *data);
bool ht_del_data(PHashTable *ht, void * data);
bool ht_ask_data_exist(PHashTable *ht, void * data);

PHashKey get_key_from_ht(PHashTable* ht, void *data);

void ht_display(PHashTable* ht);

