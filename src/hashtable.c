// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#include "hashtable.h"
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void table_init(struct table* table, int capacity, table_hash_func hash, table_compare_func cmp) {
  table->count = 0;
  table->capacity = capacity;
  table->max_load = 0.75f;
  table->hash = hash;
  table->cmp = cmp;
  table->buckets = calloc(capacity, sizeof(*table->buckets));
  if (!table->buckets) abort();
}

void table_clear(struct table* table) {
  for (int i = 0; i < table->capacity; ++i) {
    struct bucket* bucket = table->buckets[i];
    while (bucket) {
      struct bucket* next = bucket->next;
      free(bucket);
      bucket = next;
    }
    table->buckets[i] = NULL;
  }
  table->count = 0;
}

void table_free(struct table* table) {
  table_clear(table);
  free(table->buckets);
  table->buckets = NULL;
  table->capacity = 0;
}

static struct bucket** table_get_bucket(struct table* table, void* key) {
  struct bucket** bucket = table->buckets
                           + (table->hash(key) % table->capacity);
  while (*bucket) {
    if (table->cmp((*bucket)->key, key)) {
      break;
    }
    bucket = &(*bucket)->next;
  }
  return bucket;
}

static void table_rehash(struct table* table) {
  if (table->capacity > INT_MAX / 2) return;
  int capacity = 2 * table->capacity;
  struct bucket** buckets = calloc(capacity, sizeof(*buckets));
  if (!buckets) return;

  for (int i = 0; i < table->capacity; ++i) {
    struct bucket* bucket = table->buckets[i];
    while (bucket) {
      struct bucket* next = bucket->next;
      size_t index = table->hash(bucket->key) % capacity;
      bucket->next = buckets[index];
      buckets[index] = bucket;
      bucket = next;
    }
  }
  free(table->buckets);
  table->buckets = buckets;
  table->capacity = capacity;
}

void _table_add(struct table* table, void* key, size_t key_size, void* value) {
  struct bucket** bucket = table_get_bucket(table, key);
  if (*bucket) {
    if (!(*bucket)->value) {
      (*bucket)->value = value;
    }
  } else {
    if (key_size > SIZE_MAX - sizeof(struct bucket)) abort();
    *bucket = malloc(sizeof(struct bucket) + key_size);
    if (!*bucket) abort();
    (*bucket)->value = value;
    memcpy((*bucket)->key, key, key_size);
    (*bucket)->next = NULL;
    ++table->count;

    float load = (1.0f * table->count) / table->capacity;
    if (load > table->max_load) {
      table_rehash(table);
    }
  }
}

void table_remove(struct table* table, void* key) {
  struct bucket *next, **bucket = table_get_bucket(table, key);
  if (*bucket) {
    next = (*bucket)->next;
    free(*bucket);
    *bucket = next;
    --table->count;
  }
}

void* table_find(struct table* table, void* key) {
  struct bucket* bucket = *table_get_bucket(table, key);
  return bucket ? bucket->value : NULL;
}
