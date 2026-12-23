// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include <dispatch/dispatch.h>
#include <pthread.h>
#include "misc/helpers.h"
#include "misc/window.h"
#include "misc/placement.h"
#include "misc/drawing.h"
#include "animation.h"
#include "hashtable.h"

#define BORDER_ORDER_ABOVE 1
#define BORDER_ORDER_BELOW -1
#define BORDER_STYLE_ROUND  'r'
#define BORDER_STYLE_ROUND_UNIFORM 'u'
#define BORDER_STYLE_SQUARE 's'
#define BORDER_MAX_PIECES 4
#define BORDER_PADDING 8.0
#define BORDER_TSMN 3.27f

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
#define BORDER_TSMW 52.f
#else
#define BORDER_TSMW 8.f
#endif

struct color_style {
  enum { COLOR_STYLE_GRADIENT, COLOR_STYLE_SOLID } stype;
  bool glow;
  union {
    uint32_t color;
    // One color per side, a single color is simply repeated into all four
    uint32_t colors[BORDER_SIDE_COUNT];
    struct gradient gradient;
  };
};

struct settings {
  bool paused;
  enum border_position position;
  int owner_pid;
  bool reset_override;
  uint32_t apply_to;

  struct color_style active_window;
  struct color_style inactive_window;
  struct color_style background;

  float border_width;
  float border_gap;
  char border_style;
  bool hidpi;
  bool show_background;
  bool force_cg;
  int border_order;
  bool ax_focus;
  bool active_only;
  float fade_duration;
};

static inline bool color_style_equal(const struct color_style* a, const struct color_style* b) {
  if (a->stype != b->stype || a->glow != b->glow) return false;
  if (a->stype == COLOR_STYLE_GRADIENT) {
    return a->gradient.direction == b->gradient.direction
        && a->gradient.color1 == b->gradient.color1
        && a->gradient.color2 == b->gradient.color2;
  }
  return memcmp(a->colors, b->colors, sizeof(a->colors)) == 0;
}

static inline bool color_style_is_invisible(const struct color_style* style) {
  if (style->stype == COLOR_STYLE_GRADIENT) {
    return !((style->gradient.color1 | style->gradient.color2) & 0xff000000);
  }
  for (int i = 0; i < BORDER_SIDE_COUNT; i++) {
    if (style->colors[i] & 0xff000000) return false;
  }
  return true;
}

static inline bool border_inactive_is_invisible(const struct settings* settings) {
  if (settings->position != POSITION_INSIDE && settings->show_background
      && settings->border_order != BORDER_ORDER_ABOVE) {
    return false;
  }
  return color_style_is_invisible(&settings->inactive_window);
}

// WindowServer does not order the backing-store-free type 5 layer windows
// relative to their target window: they all end up above every regular window
// of the same level. That is only acceptable while inactive borders cannot be
// seen (or do not exist), otherwise the borders of windows behind the focused
// window would be drawn on top of it. Fall back to CoreGraphics in that case.
static inline bool settings_layer_allowed(const struct settings* settings) {
  if (settings->force_cg || settings->position == POSITION_INSIDE) return false;
  if (settings->active_only) return true;
  if (settings->show_background
      && settings->border_order != BORDER_ORDER_ABOVE) {
    return false;
  }
  return color_style_is_invisible(&settings->inactive_window);
}

// App filter lists own heap memory, so they must NOT live inside struct settings:
// that struct is shallow-copied freely (per-window overrides, IPC message
// handling), and aliasing an owning table across copies caused a use-after-free
// when parse_list() cleared one copy's buckets. Keep them as global state.
extern bool g_blacklist_enabled;
extern struct table g_blacklist;
extern bool g_whitelist_enabled;
extern struct table g_whitelist;

struct layer_border;

struct border {
  pthread_mutex_t mutex;
  volatile int ref_count;
  int cid;

  bool focused;
  bool needs_redraw;
  bool too_small;
  bool is_hidden;
  bool sticky;

  bool fresh_surface;
  bool interior_painted;

  // Stacking properties of the target, refetched when stale_props is set
  bool stale_props;
  bool has_visible_sheet;
  int level;
  int sub_level;

  bool tags_applied;
  bool applied_sticky;
  uint64_t applied_sid;
  uint64_t migration_generation;

  uint64_t sid;
  int num_pieces;
  uint32_t wids[BORDER_MAX_PIECES];
  CGRect pieces[BORDER_MAX_PIECES];
  uint32_t target_wid;

  float radius;
  float inner_radius;

  CGPoint origin;
  CGRect frame;
  CGRect target_bounds;
  CGRect drawing_bounds;
  unsigned inset_edges;
  CGFloat auto_clearance;

  struct nine_slice_cache nine_slice;

  bool use_layer;
  struct layer_border* layer;
  bool layer_failed;

  struct animation animation;

  // Only meaningful while fade_timer is running, otherwise focused decides
  float focus_level;
  uint64_t fade_last_tick;
  dispatch_source_t fade_timer;

  bool is_proxy;
  volatile bool is_destroyed;
  struct border* proxy;
  volatile uint32_t external_proxy_wid;

  struct settings* setting_override;

  uint64_t update_generation;
};

struct border* border_create();
void border_retain(struct border* border);
void border_release(struct border* border);
void border_destroy(struct border* border);
void border_fade_stop(struct border* border);

void border_move(struct border* border);
void border_update(struct border* border, bool try_async);
void border_invalidate_props(struct border* border);
void border_space_change_begin(void);
void border_set_focused(struct border* border, bool focused);
void border_hide(struct border* border);
void border_unhide(struct border* border);

struct settings* border_get_settings(struct border* border);
