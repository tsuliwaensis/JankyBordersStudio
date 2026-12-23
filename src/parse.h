// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include "border.h"

#define BORDER_UPDATE_MASK_ACTIVE   (1 << 0)
#define BORDER_UPDATE_MASK_INACTIVE (1 << 1)
#define BORDER_UPDATE_MASK_ALL      (BORDER_UPDATE_MASK_ACTIVE \
                                     | BORDER_UPDATE_MASK_INACTIVE)

#define BORDER_UPDATE_MASK_RECREATE_ALL (1 << 2)
#define BORDER_UPDATE_MASK_SETTING  (1 << 3)


uint32_t parse_settings(struct settings* settings, int count, char** arguments);

struct pinned_settings {
  int owner_connection;
  unsigned fields;
  struct settings values;
};
extern unsigned filter_revision;
uint32_t settings_delta(const struct settings* old, const struct settings* next, bool filters_changed);
unsigned pinned_fields(const char* argument);
void parse_pinned_field(struct pinned_settings* pin, char* argument);
struct settings resolve_pin(const struct settings* global, const struct pinned_settings* pin);
