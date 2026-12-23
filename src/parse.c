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
#include <errno.h>
#include <limits.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool g_blacklist_enabled = false;
struct table g_blacklist;
bool g_whitelist_enabled = false;
struct table g_whitelist;

static bool str_starts_with(const char* string, const char* prefix) {
  if (!string || !prefix) return false;
  return strncmp(prefix, string, strlen(prefix)) == 0;
}

unsigned filter_revision;

static bool parse_list(struct table* list, char* copy) {
  if (!*copy && !list->count) return false;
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
  if (changed || next.count != list->count) {
    ++filter_revision;
    table_free(list);
    *list = next;
  } else {
    table_free(&next);
  }
  return list->count != 0;
}

// Color and target parsing adapted from qeesung/JankyBorders.
static bool parse_u32_argument(const char* argument,
                               const char* prefix,
                               uint32_t* value) {
  if (!argument || !prefix || !value) return false;
  size_t prefix_length = strlen(prefix);
  if (strncmp(argument, prefix, prefix_length) != 0) return false;

  const char* number = argument + prefix_length;
  if (*number < '0' || *number > '9') return false;
  errno = 0;
  char* end = NULL;
  unsigned long parsed = strtoul(number, &end, 10);
  if (errno != 0 || !end || *end != '\0' || parsed > UINT32_MAX) return false;
  *value = (uint32_t)parsed;
  return true;
}

static int hex_digit_value(char digit) {
  if (digit >= '0' && digit <= '9') return digit - '0';
  if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
  if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
  return -1;
}

static void skip_inline_space(const char** cursor) {
  while (**cursor == ' ' || **cursor == '\t') (*cursor)++;
}

static bool parse_hex_color(const char** cursor, uint32_t* color) {
  if ((*cursor)[0] != '0' || (*cursor)[1] != 'x') return false;
  *cursor += 2;

  uint32_t value = 0;
  int digits = 0;
  int digit;
  while ((digit = hex_digit_value(**cursor)) >= 0) {
    if (digits == 8) return false;
    value = (value << 4) | (uint32_t)digit;
    digits++;
    (*cursor)++;
  }
  if (!digits) return false;

  *color = value;
  return true;
}

static bool consume_literal(const char** cursor, const char* literal) {
  size_t length = strlen(literal);
  if (strncmp(*cursor, literal, length) != 0) return false;
  *cursor += length;
  return true;
}

static bool parse_gradient(struct color_style* style,
                           const char* token,
                           int direction,
                           bool glow) {
  const char* cursor = token;
  const char* prefix = direction == TL_TO_BR
                       ? (glow
                          ? "=glow(gradient(top_left="
                          : "=gradient(top_left=")
                       : (glow
                          ? "=glow(gradient(top_right="
                          : "=gradient(top_right=");
  const char* separator = direction == TL_TO_BR
                          ? ",bottom_right="
                          : ",bottom_left=";
  const char* suffix = glow ? "))" : ")";

  uint32_t color1 = 0;
  uint32_t color2 = 0;
  if (!consume_literal(&cursor, prefix)
      || !parse_hex_color(&cursor, &color1)
      || !consume_literal(&cursor, separator)
      || !parse_hex_color(&cursor, &color2)
      || strcmp(cursor, suffix) != 0) {
    return false;
  }

  style->stype = COLOR_STYLE_GRADIENT;
  style->glow = glow;
  style->gradient.direction = direction;
  style->gradient.color1 = color1;
  style->gradient.color2 = color2;
  return true;
}

static bool parse_color_list(uint32_t colors[BORDER_SIDE_COUNT],
                             const char* token,
                             char terminator,
                             bool allow_per_edge) {
  uint32_t parsed[BORDER_SIDE_COUNT] = {0};
  int count = 0;
  const char* cursor = token;

  while (count < BORDER_SIDE_COUNT) {
    skip_inline_space(&cursor);
    if (!parse_hex_color(&cursor, &parsed[count])) return false;
    count++;
    skip_inline_space(&cursor);
    if (*cursor != ',') break;
    if (count == BORDER_SIDE_COUNT) return false;
    cursor++;
  }

  skip_inline_space(&cursor);
  if (terminator) {
    if (*cursor != terminator || cursor[1] != '\0') return false;
  } else if (*cursor != '\0') {
    return false;
  }

  if (!allow_per_edge && count != 1) return false;
  if (count == 1) {
    for (int side = 0; side < BORDER_SIDE_COUNT; side++) {
      colors[side] = parsed[0];
    }
  } else if (count == 2) {
    colors[BORDER_SIDE_TOP] = parsed[0];
    colors[BORDER_SIDE_RIGHT] = 0;
    colors[BORDER_SIDE_BOTTOM] = parsed[1];
    colors[BORDER_SIDE_LEFT] = 0;
  } else if (count == BORDER_SIDE_COUNT) {
    memcpy(colors, parsed, sizeof(parsed));
  } else {
    return false;
  }
  return true;
}

static bool parse_solid(struct color_style* style,
                        const char* token,
                        bool glow,
                        bool allow_per_edge) {
  const char* prefix = glow ? "=glow(" : "=";
  size_t prefix_length = strlen(prefix);
  if (strncmp(token, prefix, prefix_length) != 0) return false;

  uint32_t colors[BORDER_SIDE_COUNT];
  if (!parse_color_list(colors,
                        token + prefix_length,
                        glow ? ')' : '\0',
                        allow_per_edge)) {
    return false;
  }

  style->stype = COLOR_STYLE_SOLID;
  style->glow = glow;
  memcpy(style->colors, colors, sizeof(colors));
  return true;
}

static bool parse_color(struct color_style* style,
                        const char* token,
                        bool allow_per_edge) {
  if (parse_gradient(style,
                     token,
                     TL_TO_BR,
                     true)
      || parse_gradient(style,
                        token,
                        TR_TO_BL,
                        true)
      || parse_gradient(style,
                        token,
                        TL_TO_BR,
                        false)
      || parse_gradient(style,
                        token,
                        TR_TO_BL,
                        false)
      || parse_solid(style, token, true, allow_per_edge)
      || parse_solid(style, token, false, allow_per_edge)) {
    return true;
  }

  printf("[?] Borders: Invalid color argument color%s\n", token);

  return false;
}

static bool parse_number(const char* value, float* result) {
  if (!*value || isspace((unsigned char)*value)) return false;
  char* end;
  errno = 0;
  float parsed = strtof(value, &end);
  if (errno == ERANGE || *end || !isfinite(parsed)) return false;
  *result = parsed;
  return true;
}

uint32_t parse_settings(struct settings* settings, int count, char** arguments) {
  static char active_color[] = "active_color";
  static char inactive_color[] = "inactive_color";
  static char background_color[] = "background_color";
  static char blacklist[] = "blacklist=";
  static char whitelist[] = "whitelist=";

  if (!settings || !arguments || count <= 0) return 0;
  struct settings next = *settings;
  next.apply_to = next.owner_pid = 0;
  next.reset_override = false;
  bool target_seen = false, global_only = false;
  const char *black = NULL, *white = NULL;
  uint32_t update_mask = 0;
  for (int i = 0; i < count; ++i) {
    const char* arg = arguments[i];
    if (!arg || !*arg) return 0;
    if (str_starts_with(arg, "apply-to=") || str_starts_with(arg, "reset-override=")) {
      next.reset_override = str_starts_with(arg, "reset-override=");
      if (target_seen || !parse_u32_argument(arg, next.reset_override ? "reset-override=" : "apply-to=",
                                             &next.apply_to) || !next.apply_to) return 0;
      target_seen = true;
      continue;
    }
    if (str_starts_with(arg, "owner-pid=")) {
      uint32_t pid;
      if (next.owner_pid || !parse_u32_argument(arg, "owner-pid=", &pid)
          || !pid || pid > INT_MAX) return 0;
      next.owner_pid = (int)pid;
      continue;
    }
    if (str_starts_with(arg, active_color)) {
      if (!parse_color(&next.active_window, arg + strlen(active_color), true)) return 0;
      update_mask |= BORDER_UPDATE_MASK_ACTIVE;
    } else if (str_starts_with(arg, inactive_color)) {
      if (!parse_color(&next.inactive_window, arg + strlen(inactive_color), true)) return 0;
      update_mask |= BORDER_UPDATE_MASK_INACTIVE;
    } else if (str_starts_with(arg, background_color)) {
      if (!parse_color(&next.background, arg + strlen(background_color), false)
          || next.background.stype == COLOR_STYLE_GRADIENT) return 0;
      next.show_background = (next.background.colors[0] >> 24) != 0;
      update_mask |= BORDER_UPDATE_MASK_ALL;
    } else if (str_starts_with(arg, blacklist) || str_starts_with(arg, whitelist)) {
      if (str_starts_with(arg, blacklist)) black = arg + strlen(blacklist);
      else white = arg + strlen(whitelist);
      global_only = true;
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
    } else if (str_starts_with(arg, "width=")) {
      if (!parse_number(arg + 6, &next.border_width) || next.border_width <= 0) return 0;
      update_mask |= BORDER_UPDATE_MASK_ALL;
    } else if (str_starts_with(arg, "gap=")) {
      if (!parse_number(arg + 4, &next.border_gap)) return 0;
      next.border_gap = fmaxf(0, next.border_gap);
      update_mask |= BORDER_UPDATE_MASK_ALL;
    } else if (str_starts_with(arg, "order=")) {
      if (!strcmp(arg + 6, "above") || !strcmp(arg + 6, "a")) next.border_order = BORDER_ORDER_ABOVE;
      else if (!strcmp(arg + 6, "below") || !strcmp(arg + 6, "b")) next.border_order = BORDER_ORDER_BELOW;
      else return 0;
      update_mask |= BORDER_UPDATE_MASK_ALL;
    } else if (str_starts_with(arg, "style=")) {
      const char* style = arg + 6;
      next.paused = !strcmp(style, "none") || !strcmp(style, "n");
      if (!next.paused) {
        if (!strcmp(style, "round") || !strcmp(style, "r")) next.border_style = BORDER_STYLE_ROUND;
        else if (!strcmp(style, "uniform") || !strcmp(style, "u")) next.border_style = BORDER_STYLE_ROUND_UNIFORM;
        else if (!strcmp(style, "square") || !strcmp(style, "s")) next.border_style = BORDER_STYLE_SQUARE;
        else return 0;
      }
      update_mask |= BORDER_UPDATE_MASK_ALL;
    } else if (str_starts_with(arg, "position=")) {
      const char* position = arg + strlen("position=");
      if (!strcmp(position, "outside") || !strcmp(position, "default")) next.position = POSITION_OUTSIDE;
      else if (!strcmp(position, "inside")) next.position = POSITION_INSIDE;
      else if (!strcmp(position, "auto")) next.position = POSITION_AUTO;
      else return 0;
      update_mask |= BORDER_UPDATE_MASK_ALL;
    } else if (strcmp(arg, "hidpi=on") == 0) {
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      next.hidpi = true;
    } else if (strcmp(arg, "hidpi=off") == 0) {
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      next.hidpi = false;
    } else if (strcmp(arg, "renderer=layer") == 0) {
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      next.force_cg = false;
    } else if (strcmp(arg, "renderer=cg") == 0) {
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      next.force_cg = true;
    } else if (strcmp(arg, "ax_focus=on") == 0) {
      global_only = true;
      next.ax_focus = true;
      update_mask |= BORDER_UPDATE_MASK_SETTING;
    } else if (strcmp(arg, "ax_focus=off") == 0) {
      global_only = true;
      next.ax_focus = false;
      update_mask |= BORDER_UPDATE_MASK_SETTING;
    } else if (strcmp(arg, "active_only=on") == 0) {
      global_only = true;
      next.active_only = true;
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
    } else if (strcmp(arg, "active_only=off") == 0) {
      global_only = true;
      next.active_only = false;
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
    } else if (str_starts_with(arg, "fade_duration=")) {
      if (!parse_number(arg + 14, &next.fade_duration) || next.fade_duration < 0) return 0;
      update_mask |= BORDER_UPDATE_MASK_SETTING;
    } else return 0;
  }
  if ((next.owner_pid && !target_seen) || (target_seen && global_only)
      || (next.reset_override && update_mask)) return 0;

  // No externally visible changes until the entire command passes validation.
  char* blacklist_copy = black ? strdup(black) : NULL;
  char* whitelist_copy = white ? strdup(white) : NULL;
  bool ready = (!black || blacklist_copy) && (!white || whitelist_copy);
  if (ready && blacklist_copy) g_blacklist_enabled = parse_list(&g_blacklist, blacklist_copy);
  if (ready && whitelist_copy) g_whitelist_enabled = parse_list(&g_whitelist, whitelist_copy);
  free(blacklist_copy);
  free(whitelist_copy);
  if (!ready) return 0;
  *settings = next;
  return update_mask | (target_seen ? BORDER_UPDATE_MASK_SETTING : 0);
}

uint32_t settings_delta(const struct settings* old, const struct settings* next,
                        bool filters_changed) {
  if (filters_changed || old->paused != next->paused || old->hidpi != next->hidpi || old->force_cg != next->force_cg
      || old->active_only != next->active_only
      || settings_layer_allowed(old) != settings_layer_allowed(next)) {
    return BORDER_UPDATE_MASK_RECREATE_ALL;
  }
  if (old->position != next->position || old->border_width != next->border_width || old->border_gap != next->border_gap
      || old->border_style != next->border_style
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
  PIN("width", border_width), PIN("gap", border_gap),
  PIN("style", border_style), PIN("style", paused), PIN("position", position), PIN("order", border_order),
  PIN("hidpi", hidpi), PIN("renderer", force_cg), PIN("fade_duration", fade_duration),
};
#undef PIN

unsigned pinned_fields(const char* argument) {
  unsigned fields = 0;
  for (size_t i = 0; i < sizeof(pin_fields)/sizeof(pin_fields[0]); ++i) {
    if (str_starts_with(argument, pin_fields[i].prefix)) fields |= 1u << i;
  }
  return fields;
}

void parse_pinned_field(struct pinned_settings* pin, char* argument) {
  unsigned fields = pinned_fields(argument);
  if (fields && parse_settings(&pin->values, 1, &argument)) pin->fields |= fields;
}

struct settings resolve_pin(const struct settings* global, const struct pinned_settings* pin) {
  struct settings result = *global;
  for (size_t i = 0; i < sizeof(pin_fields)/sizeof(pin_fields[0]); ++i) {
    if (!(pin->fields & (1u << i))) continue;
    memcpy((char*)&result + pin_fields[i].offset, (const char*)&pin->values + pin_fields[i].offset,
           pin_fields[i].size);
  }
  result.paused |= global->paused;
  return result;
}
