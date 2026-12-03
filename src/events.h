// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include <stdint.h>

#pragma pack(push, 1)
struct window_spawn_data {
  uint64_t sid;
  uint32_t wid;
};
#pragma pack(pop)

typedef char window_spawn_data_size_check[sizeof(struct window_spawn_data) == 12 ? 1 : -1];

#define EVENT_WINDOW_UPDATE  723

#define EVENT_WINDOW_CLOSE   804
#define EVENT_WINDOW_MOVE    806
#define EVENT_WINDOW_RESIZE  807
#define EVENT_WINDOW_REORDER 808
#define EVENT_WINDOW_LEVEL   811
#define EVENT_WINDOW_UNHIDE  815
#define EVENT_WINDOW_HIDE    816

#define EVENT_WINDOW_TITLE   1322
#define EVENT_WINDOW_CREATE  1325
#define EVENT_WINDOW_DESTROY 1326

#define EVENT_SPACE_CHANGE   1401

#define EVENT_FRONT_CHANGE   1508

void events_register(int cid);
