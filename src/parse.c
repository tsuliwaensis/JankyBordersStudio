// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#include "parse.h"
#include "border.h"
#include "hashtable.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool g_blacklist_enabled = false;
struct table g_blacklist;
bool g_whitelist_enabled = false;
struct table g_whitelist;

static bool str_starts_with(const char* string, const char* prefix) {
  if (!string || !prefix) return false;
  if (strlen(string) < strlen(prefix)) return false;
  if (strncmp(prefix, string, strlen(prefix)) == 0) return true;
  return false;
}

unsigned filter_revision;

static bool parse_list(struct table* list, const char* token) {
  if (!*token && !list->count) return false;
  char* copy = strdup(token);
  if (!copy) return list->count != 0;
  struct table next;
  table_init(&next, 64, list->hash, list->cmp);
  bool changed = false;
  char* cursor = copy;
  char* name;
  while ((name = strsep(&cursor, ","))) {
    if (!*name) continue;
    if (!table_find(list, name)) changed = true;
    _table_add(&next, name, strlen(name) + 1, (void*)true);
  }
  free(copy);
  if (changed || next.count != list->count) {
    ++filter_revision;
    table_free(list);
    *list = next;
  } else {
    table_free(&next);
  }
  return list->count != 0;
}

static bool parse_gradient(struct color_style* style,
                           const char* token,
                           const char* format,
                           int direction,
                           bool glow) {
  uint32_t color1;
  uint32_t color2;
  int consumed = 0;
  if (sscanf(token, format, &color1, &color2, &consumed) != 2
      || consumed != (int)strlen(token)) {
    return false;
  }

  struct color_style result = { 0 };
  result.stype = COLOR_STYLE_GRADIENT;
  result.glow = glow;
  result.gradient.direction = direction;
  result.gradient.color1 = color1;
  result.gradient.color2 = color2;
  *style = result;
  return true;
}

// Parses a comma separated list of colors, terminated by `terminator`, into one
// color per side: a single color applies to the whole border, two colors set the
// top and the bottom, four colors set every side individually. Sides that the
// list leaves out stay transparent and are not drawn.
static bool parse_color_list(struct color_style* style,
                             const char* token,
                             char terminator,
                             bool glow) {
  uint32_t parsed[BORDER_SIDE_COUNT] = { 0 };
  uint32_t count = 0;
  int end = 0;

  while (count < BORDER_SIDE_COUNT) {
    if (sscanf(token, " 0x%x%n", &parsed[count], &end) != 1) return false;
    count++;
    token += end + strspn(token + end, " \t");
    if (*token != ',') break;
    token++;
  }

  // Anything left over is either garbage, trailing text, or a fifth color
  token += strspn(token, " \t");
  if (*token != terminator) return false;
  if (terminator != '\0' && token[1] != '\0') return false;

  struct color_style result = { 0 };
  result.stype = COLOR_STYLE_SOLID;
  result.glow = glow;

  if (count == 1) {
    for (uint32_t i = 0; i < BORDER_SIDE_COUNT; i++) result.colors[i] = parsed[0];
  } else if (count == 2) {
    result.colors[BORDER_SIDE_TOP] = parsed[0];
    result.colors[BORDER_SIDE_BOTTOM] = parsed[1];
    result.colors[BORDER_SIDE_RIGHT] = 0;
    result.colors[BORDER_SIDE_LEFT] = 0;
  } else if (count == BORDER_SIDE_COUNT) {
    for (uint32_t i = 0; i < BORDER_SIDE_COUNT; i++) result.colors[i] = parsed[i];
  } else {
    return false;
  }

  *style = result;
  return true;
}

static bool parse_color(struct color_style* style, const char* token) {
  static const char glow_prefix[] = "=glow(";

  if (parse_gradient(style,
                     token,
                     "=glow(gradient(top_left=0x%x,bottom_right=0x%x))%n",
                     TL_TO_BR,
                     true)
      || parse_gradient(style,
                        token,
                        "=glow(gradient(top_right=0x%x,bottom_left=0x%x))%n",
                        TR_TO_BL,
                        true)
      || parse_gradient(style,
                        token,
                        "=gradient(top_left=0x%x,bottom_right=0x%x)%n",
                        TL_TO_BR,
                        false)
      || parse_gradient(style,
                        token,
                        "=gradient(top_right=0x%x,bottom_left=0x%x)%n",
                        TR_TO_BL,
                        false)
      || (str_starts_with(token, glow_prefix)
          && parse_color_list(style, token + strlen(glow_prefix), ')', true))
      || (token && token[0] == '='
          && parse_color_list(style, token + 1, '\0', false))) {
    return true;
  }

  printf("[?] Borders: Invalid color argument color%s\n", token);

  return false;
}

uint32_t parse_settings(struct settings* settings, int count, char** arguments) {
  static char active_color[] = "active_color";
  static char inactive_color[] = "inactive_color";
  static char background_color[] = "background_color";
  static char blacklist[] = "blacklist=";
  static char whitelist[] = "whitelist=";

  char order = 'a';
  float fade_duration = 0.f;
  uint32_t update_mask = 0;
  for (int i = 0; i < count; i++) {
    if (str_starts_with(arguments[i], active_color)) {
      if (parse_color(&settings->active_window,
                                 arguments[i] + strlen(active_color))) {
        update_mask |= BORDER_UPDATE_MASK_ACTIVE;
      }
    }
    else if (str_starts_with(arguments[i], inactive_color)) {
      if (parse_color(&settings->inactive_window,
                                 arguments[i] + strlen(inactive_color))) {
        update_mask |= BORDER_UPDATE_MASK_INACTIVE;
      }
    }
    else if (str_starts_with(arguments[i], background_color)) {
      struct color_style bg;
      if (parse_color(&bg, arguments[i] + strlen(background_color))) {
        if (bg.stype == COLOR_STYLE_GRADIENT) {
          printf("[?] Borders: background_color does not support gradients\n");
        } else {
          settings->background = bg;
          update_mask |= BORDER_UPDATE_MASK_ALL;
          settings->show_background = settings->background.colors[0] & 0xff000000;
        }
      }
    }
    else if (str_starts_with(arguments[i], blacklist)) {
      g_blacklist_enabled = parse_list(&g_blacklist,
                                       arguments[i] + strlen(blacklist));
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
    }
    else if (str_starts_with(arguments[i], whitelist)) {
      g_whitelist_enabled = parse_list(&g_whitelist,
                                       arguments[i] + strlen(whitelist));
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
    }
    else if (sscanf(arguments[i], "width=%f", &settings->border_width) == 1) {
      update_mask |= BORDER_UPDATE_MASK_ALL;
    }
    else if (sscanf(arguments[i], "order=%c", &order) == 1) {
      if (order == 'a') settings->border_order = BORDER_ORDER_ABOVE;
      else settings->border_order = BORDER_ORDER_BELOW;
      update_mask |= BORDER_UPDATE_MASK_ALL;
    }
    else if (sscanf(arguments[i], "style=%c", &settings->border_style) == 1) {
      update_mask |= BORDER_UPDATE_MASK_ALL;
    }
    else if (strcmp(arguments[i], "hidpi=on") == 0) {
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      settings->hidpi = true;
    }
    else if (strcmp(arguments[i], "hidpi=off") == 0) {
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      settings->hidpi = false;
    }
    else if (strcmp(arguments[i], "renderer=layer") == 0) {
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      settings->force_cg = false;
    }
    else if (strcmp(arguments[i], "renderer=cg") == 0) {
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      settings->force_cg = true;
    }
    else if (strcmp(arguments[i], "ax_focus=on") == 0) {
      settings->ax_focus = true;
      update_mask |= BORDER_UPDATE_MASK_SETTING;
    }
    else if (strcmp(arguments[i], "ax_focus=off") == 0) {
      settings->ax_focus = false;
      update_mask |= BORDER_UPDATE_MASK_SETTING;
    }
    else if (strcmp(arguments[i], "active_only=on") == 0) {
      settings->active_only = true;
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
    }
    else if (strcmp(arguments[i], "active_only=off") == 0) {
      settings->active_only = false;
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
    }
    else if (sscanf(arguments[i], "fade_duration=%f", &fade_duration) == 1
             && isfinite(fade_duration)
             && fade_duration >= 0.f                                    ) {
      settings->fade_duration = fade_duration;
      update_mask |= BORDER_UPDATE_MASK_SETTING;
    }
    else if (sscanf(arguments[i], "apply-to=%u", &settings->apply_to) == 1) {
      update_mask |= BORDER_UPDATE_MASK_SETTING;
    }
    else if (sscanf(arguments[i], "reset-override=%u", &settings->apply_to) == 1) {
      settings->reset_override = true;
      update_mask |= BORDER_UPDATE_MASK_SETTING;
    }
    else {
      printf("[?] Borders: Invalid argument '%s'\n", arguments[i]);
    }
  }
  return update_mask;
}

uint32_t settings_delta(const struct settings* old, const struct settings* next,
                        bool filters_changed) {
  if (filters_changed || old->hidpi != next->hidpi || old->force_cg != next->force_cg
      || old->active_only != next->active_only
      || settings_layer_allowed(old) != settings_layer_allowed(next)) {
    return BORDER_UPDATE_MASK_RECREATE_ALL;
  }
  if (old->border_width != next->border_width || old->border_style != next->border_style
      || old->border_order != next->border_order || old->show_background != next->show_background
      || !color_style_equal(&old->background, &next->background)) {
    return BORDER_UPDATE_MASK_ALL;
  }
  uint32_t changes = 0;
  if (!color_style_equal(&old->active_window, &next->active_window))
    changes |= BORDER_UPDATE_MASK_ACTIVE;
  if (!color_style_equal(&old->inactive_window, &next->inactive_window))
    changes |= BORDER_UPDATE_MASK_INACTIVE;
  return changes;
}

// Record field presence even when the pinned value equals today's global value.
#define PIN(option, member) {option "=", offsetof(struct settings, member), sizeof(((struct settings*)0)->member)}
static const struct {
  const char* prefix;
  size_t offset, size;
} pin_fields[] = {
  PIN("active_color", active_window), PIN("inactive_color", inactive_window),
  PIN("background_color", background), PIN("background_color", show_background),
  PIN("width", border_width), PIN("style", border_style), PIN("order", border_order),
  PIN("hidpi", hidpi), PIN("renderer", force_cg), PIN("fade_duration", fade_duration),
  PIN("ax_focus", ax_focus), PIN("active_only", active_only)
};
#undef PIN

void parse_pinned_field(struct pinned_settings* pin, char* argument) {
  unsigned fields = 0;
  for (size_t i = 0; i < sizeof(pin_fields)/sizeof(pin_fields[0]); ++i) {
    if (str_starts_with(argument, pin_fields[i].prefix)) fields |= 1u << i;
  }
  if (fields && parse_settings(&pin->values, 1, &argument)) pin->fields |= fields;
}

struct settings resolve_pin(const struct settings* global, const struct pinned_settings* pin) {
  struct settings result = *global;
  for (size_t i = 0; i < sizeof(pin_fields)/sizeof(pin_fields[0]); ++i) {
    if (!(pin->fields & (1u << i))) continue;
    memcpy((char*)&result + pin_fields[i].offset, (const char*)&pin->values + pin_fields[i].offset,
           pin_fields[i].size);
  }
  return result;
}
