// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#include "border.h"
#include "hashtable.h"
#include "layer.h"
#include "misc/extern.h"
#include "windows.h"
#include <math.h>
#include <pthread.h>
#include <time.h>

#define BORDER_FADE_INTERVAL (NSEC_PER_SEC / 120)

// Adaptive debounce: a space change triggers a burst of events (unhide, level,
// reorder, focus) that each cause a redraw and visible flicker, so during a
// space transition (see border_space_change_begin) collapse bursts with a long
// debounce; otherwise redraw almost immediately so the border tracks focus.
#define DEBOUNCE_NORMAL_NS (5 * NSEC_PER_MSEC)
#define DEBOUNCE_SPACE_NS  (80 * NSEC_PER_MSEC)
#define SPACE_SETTLE_NS    (500 * NSEC_PER_MSEC)

extern struct settings g_settings;
extern bool g_mission_control_active;

static uint64_t g_space_change_deadline = 0;

struct settings* border_get_settings(struct border* border) {
  assert(pthread_main_np() != 0);
  return border->setting_override ? border->setting_override : &g_settings;
}

void border_retain(struct border* border) {
  if (!border) return;
  __atomic_add_fetch(&border->ref_count, 1, __ATOMIC_RELAXED);
}

void border_release(struct border* border) {
  if (!border) return;
  if (__atomic_sub_fetch(&border->ref_count, 1, __ATOMIC_ACQ_REL) == 0) {
    pthread_mutex_destroy(&border->mutex);
    free(border->setting_override);
    free(border);
  }
}

static void border_destroy_window(struct border* border) {
  if (border->layer) layer_border_destroy(border->layer);
  for (int i = 0; i < border->num_pieces; ++i) {
    SLSReleaseWindow(border->cid, border->wids[i]);
  }
  border->num_pieces = 0;
  drawing_nine_slice_release(&border->nine_slice);
  border->layer = NULL;
  border->use_layer = false;
  border->tags_applied = false;
  border->applied_sticky = false;
  border->applied_sid = 0;
  border->is_hidden = true;
}

// Keep tracking the target and its overrides. Only the render surfaces are
// disposable once the inactive style is fully transparent and its fade is over.
static bool border_release_invisible_surface(struct border* border, const struct settings* settings) {
  if (border->focused || border->fade_timer || border->is_proxy || border->external_proxy_wid
      || !border_inactive_is_invisible(settings)) return false;

  if (border->num_pieces) border_destroy_window(border);
  return true;
}

static bool border_check_too_small(struct border* border, CGRect window_frame) {
  CGRect smallest_rect = CGRectInset(window_frame, 1.0, 1.0);
  if (smallest_rect.size.width < 2.f * border->inner_radius
      || smallest_rect.size.height < 2.f * border->inner_radius) {
    return true;
  }
  return false;
}

static bool border_calculate_bounds(struct border* border, CGRect* frame, struct settings* settings) {
  CGRect window_frame;
  if (border->is_proxy) window_frame = border->target_bounds;
  else if (SLSGetWindowBounds(border->cid, border->target_wid, &window_frame) != kCGErrorSuccess) {
    border_hide(border);
    return false;
  }

  border->target_bounds = window_frame;
  border->too_small = border_check_too_small(border, window_frame);
  if (border->too_small) {
    border_hide(border);
    return false;
  }

  float border_offset = - settings->border_width - BORDER_PADDING;
  *frame = CGRectInset(window_frame, border_offset, border_offset);

  border->origin = frame->origin;
  frame->origin = CGPointZero;

  window_frame.origin = (CGPoint){ -border_offset, -border_offset };
  border->drawing_bounds = window_frame;

  return true;
}

static void border_clear_ring(CGContextRef context, CGRect frame, float thickness) {
  if (frame.size.width <= 2.f * thickness
      || frame.size.height <= 2.f * thickness) {
    CGContextClearRect(context, frame);
    return;
  }

  float inner_height = frame.size.height - 2.f * thickness;
  CGRect strips[4] = {
    { { frame.origin.x, frame.origin.y },
      { frame.size.width, thickness } },
    { { frame.origin.x, CGRectGetMaxY(frame) - thickness },
      { frame.size.width, thickness } },
    { { frame.origin.x, frame.origin.y + thickness },
      { thickness, inner_height } },
    { { CGRectGetMaxX(frame) - thickness, frame.origin.y + thickness },
      { thickness, inner_height } },
  };

  for (int i = 0; i < 4; ++i) CGContextClearRect(context, strips[i]);
}

static float border_clear_thickness(struct border* border, struct settings* settings) {
  // Stroke, padding, corner cutouts and the glow shadow all lie within this
  // distance of the frame edge.
  return settings->border_width + BORDER_PADDING + border->inner_radius + 12.f;
}

static void border_clear(struct border* border, CGContextRef context, CGRect frame, struct settings* settings) {
  // A fresh backing store is transparent already; a full clear would only
  // commit all of its interior pages.
  bool fresh = border->fresh_surface;
  bool dirty = border->interior_painted;
  border->fresh_surface = false;
  border->interior_painted = false;

  if ((settings->show_background || dirty) && !fresh) {
    CGContextClearRect(context, frame);
    return;
  }

  border_clear_ring(context,
                    frame,
                    border_clear_thickness(border, settings));
}

static struct gradient color_style_as_gradient(const struct color_style* style) {
  if (style->stype == COLOR_STYLE_GRADIENT) return style->gradient;
  return (struct gradient){ .direction = TL_TO_BR,
                            .color1 = style->colors[BORDER_SIDE_TOP],
                            .color2 = style->colors[BORDER_SIDE_BOTTOM] };
}

static struct color_style color_style_mix(const struct color_style* from,
                                          const struct color_style* to,
                                          float t,
                                          float* glow) {
  *glow = (from->glow ? 1.f - t : 0.f) + (to->glow ? t : 0.f);

  if (t <= 0.f) return *from;
  if (t >= 1.f) return *to;

  struct color_style mix = { .glow = *glow > 0.f };
  if (from->stype == COLOR_STYLE_GRADIENT
      || to->stype == COLOR_STYLE_GRADIENT) {
    struct gradient from_gradient = color_style_as_gradient(from);
    struct gradient to_gradient = color_style_as_gradient(to);
    mix.stype = COLOR_STYLE_GRADIENT;
    mix.gradient.direction = to->stype == COLOR_STYLE_GRADIENT
                             ? to_gradient.direction
                             : from_gradient.direction;
    mix.gradient.color1 = colors_lerp(from_gradient.color1,
                                      to_gradient.color1,
                                      t                    );
    mix.gradient.color2 = colors_lerp(from_gradient.color2,
                                      to_gradient.color2,
                                      t                    );
  } else {
    mix.stype = COLOR_STYLE_SOLID;
    for (int i = 0; i < BORDER_SIDE_COUNT; i++) {
      mix.colors[i] = colors_lerp(from->colors[i], to->colors[i], t);
    }
  }
  return mix;
}

static float border_effective_focus_level(const struct border* border) {
  if (!border->fade_timer) return border->focused ? 1.f : 0.f;
  // smoothstep easing
  return border->focus_level * border->focus_level
         * (3.f - 2.f * border->focus_level);
}

static void border_draw_slow(struct border* border, CGContextRef context, CGRect frame, struct settings* settings) {
  if (!context) return;

  CGContextSaveGState(context);

  float level = border_effective_focus_level(border);
  float glow = 0.f;
  struct color_style color_style = color_style_mix(&settings->inactive_window,
                                                   &settings->active_window,
                                                   level,
                                                   &glow                     );

  CGGradientRef gradient = NULL;
  CGPoint gradient_dir[2];
  if (color_style.stype == COLOR_STYLE_GRADIENT) {
    CGAffineTransform trans = CGAffineTransformMakeScale(frame.size.width,
                                                         frame.size.height);
    gradient = drawing_create_gradient(&color_style.gradient,
                                       trans,
                                       gradient_dir          );
    if (!gradient) {
      uint32_t fallback = color_style.gradient.color1;
      color_style.stype = COLOR_STYLE_SOLID;
      for (int i = 0; i < BORDER_SIDE_COUNT; i++) {
        color_style.colors[i] = fallback;
      }
    }
  }

  float solid_glow = color_style.glow ? glow : 0.f;

  CGContextSetLineWidth(context, settings->border_width);
  border_clear(border, context, frame, settings);

  CGRect path_rect = border->drawing_bounds;
  CGMutablePathRef inner_clip_path = CGPathCreateMutable();
  bool square_thick_above = settings->border_style == BORDER_STYLE_SQUARE
                            && settings->border_order == BORDER_ORDER_ABOVE
                            && settings->border_width >= BORDER_TSMW;
  if (square_thick_above) {
    // Inset the frame to overlap the rounding of macOS windows to create a
    // truly square border
    path_rect = CGRectInset(border->drawing_bounds,
                            BORDER_TSMN,
                            BORDER_TSMN            );

    CGPathAddRect(inner_clip_path, NULL, path_rect);
  } else {
    CGPathAddRoundedRect(inner_clip_path,
                         NULL,
                         CGRectInset(path_rect, 1.0, 1.0),
                         border->inner_radius,
                         border->inner_radius             );
  }
  drawing_clip_between_rect_and_path(context, frame, inner_clip_path);

  bool square = settings->border_style == BORDER_STYLE_SQUARE;
  float inset = -settings->border_width / 2.f;
  float corner_radius = settings->border_style == BORDER_STYLE_ROUND_UNIFORM
                        ? 9.0f
                        : border->radius;

  if (color_style.stype == COLOR_STYLE_SOLID) {
    if (square) {
      drawing_draw_square_with_inset(context,
                                     path_rect,
                                     inset,
                                     color_style.colors,
                                     solid_glow        );
    } else {
      if (settings->border_style == BORDER_STYLE_ROUND_UNIFORM) {
        drawing_draw_rounded_rect_with_inset(context,
                                             path_rect,
                                             corner_radius,
                                             true,
                                             color_style.colors,
                                             solid_glow        );
      }
      drawing_draw_rounded_rect_with_inset(context,
                                           path_rect,
                                           corner_radius,
                                           false,
                                           color_style.colors,
                                           solid_glow        );
    }
  } else if (color_style.stype == COLOR_STYLE_GRADIENT) {
    if (color_style.glow && glow > 0.f) {
      float blur_radius = square_thick_above ? BORDER_TSMN : 10.0f;
      drawing_draw_gradient_glow(context,
                                 &color_style.gradient,
                                 path_rect,
                                 inset,
                                 corner_radius,
                                 blur_radius,
                                 glow,
                                 square               );
    }

    if (settings->border_style == BORDER_STYLE_ROUND_UNIFORM) {
      uint32_t fill_colors[BORDER_SIDE_COUNT] = {
        color_style.gradient.color1,
        color_style.gradient.color1,
        color_style.gradient.color2,
        color_style.gradient.color2,
      };
      drawing_draw_rounded_rect_with_inset(context,
                                           path_rect,
                                           corner_radius,
                                           true,
                                           fill_colors,
                                           0.f            );
    }

    CGContextSaveGState(context);
    if (square) {
      drawing_draw_square_gradient_with_inset(context,
                                              gradient,
                                              gradient_dir,
                                              path_rect,
                                              inset       );
    } else {
      drawing_draw_rounded_gradient_with_inset(context,
                                               gradient,
                                               gradient_dir,
                                               path_rect,
                                               corner_radius  );
    }
    CGContextRestoreGState(context);
  }
  if (gradient) CGGradientRelease(gradient);

  if (settings->show_background && settings->border_order != BORDER_ORDER_ABOVE) {
    CGContextRestoreGState(context);
    CGContextSaveGState(context);
    color_style = settings->background;
    border->interior_painted = true;
    if (color_style.stype == COLOR_STYLE_SOLID) {
      // The background is a plain fill of a single color
      drawing_draw_filled_path(context,
                               inner_clip_path,
                               color_style.colors[0]);
    }
  }
  CFRelease(inner_clip_path);
  CGContextFlush(context);
  CGContextRestoreGState(context);
}

static bool border_nine_slice_style(struct border* border, struct settings* settings, struct nine_slice* ns) {
  if (settings->show_background || border->fade_timer) return false;
  if (settings->border_style != BORDER_STYLE_ROUND
      && settings->border_style != BORDER_STYLE_ROUND_UNIFORM) return false;

  struct color_style color_style = border->focused
                                   ? settings->active_window
                                   : settings->inactive_window;
  if (color_style.stype != COLOR_STYLE_SOLID
      || color_style.glow
      || !colors_are_uniform(color_style.colors)) {
    return false;
  }

  ns->color = color_style.colors[0];
  ns->border_width = settings->border_width;
  ns->outer_offset = settings->border_width + BORDER_PADDING;
  ns->uniform = settings->border_style == BORDER_STYLE_ROUND_UNIFORM;
  ns->corner_radius = ns->uniform ? 9.f : border->radius;
  ns->inner_radius = border->inner_radius;
  ns->scale = settings->hidpi ? 2.f : 1.f;
  return true;
}

static bool border_nine_slice_fits(CGRect frame, const struct nine_slice* ns) {
  // The blits are only pixel exact on an integral pixel grid
  float width_px = frame.size.width * ns->scale;
  float height_px = frame.size.height * ns->scale;
  if (width_px != floorf(width_px) || height_px != floorf(height_px))
    return false;

  float extent = drawing_nine_slice_extent(ns);
  return frame.size.width >= 2.f * extent
      && frame.size.height >= 2.f * extent;
}

static void border_draw_content(struct border* border, CGContextRef context, CGRect frame, struct settings* settings) {
  if (!context) return;

  struct nine_slice ns;
  if (!border_nine_slice_style(border, settings, &ns)) {
    drawing_nine_slice_release(&border->nine_slice);
    border_draw_slow(border, context, frame, settings);
    return;
  }

  if (!border_nine_slice_fits(frame, &ns)) {
    border_draw_slow(border, context, frame, settings);
    return;
  }

  if (!border->nine_slice.corner[0]
      || !drawing_nine_slice_equal(&border->nine_slice.key, &ns)) {
    if (!drawing_nine_slice_build(&border->nine_slice, &ns)) {
      border_draw_slow(border, context, frame, settings);
      return;
    }
  }

  CGContextSaveGState(context);

  border_clear(border, context, frame, settings);
  drawing_draw_nine_slice(context, frame, &border->nine_slice);

  CGContextFlush(context);
  CGContextRestoreGState(context);
}

// Splits the (origin zero) border frame into the pieces that actually need
// pixels. Everything drawn lies outside the target window's rounded outline,
// so only a ring of thickness `offset + corner radius` has to be backed.
static int border_layout_pieces(struct border* border, CGRect frame, struct settings* settings, CGRect pieces[BORDER_MAX_PIECES]) {
  float offset = settings->border_width + BORDER_PADDING;
  float inward = fmaxf(fmaxf(border->radius, border->inner_radius),
                       fmaxf(9.f, BORDER_TSMN                    )) + 2.f;
  float t = ceilf(offset + inward);
  float w = frame.size.width;
  float h = frame.size.height;

  // Fractional frame sizes (e.g. width=13.3) would put the pieces on a
  // different pixel grid than the full window: keep a single window there.
  if (border->is_proxy
      || settings->show_background
      || w != floorf(w)
      || h != floorf(h)
      || w <= 2.f * t
      || h <= 2.f * t + 1.f) {
    pieces[0] = frame;
    return 1;
  }

  // Piece origins are kept on whole points, such that every piece samples
  // the exact same pixel grid as a single full-size window would.
  float right = floorf(w - t);
  float bottom = floorf(h - t);
  pieces[0] = CGRectMake(0, 0, w, t);                         // top
  pieces[1] = CGRectMake(0, bottom, w, h - bottom);           // bottom
  pieces[2] = CGRectMake(0, t, t, bottom - t);                // left
  pieces[3] = CGRectMake(right, t, w - right, bottom - t);    // right
  return 4;
}

// Draws the part of the full border frame that is covered by `piece` into a
// context whose origin is the bottom left corner of that piece.
static void border_draw_piece(struct border* border, CGContextRef context, CGRect frame, CGRect piece, struct settings* settings) {
  // Pieces are top-left based, the context is bottom-left based: shift the
  // full border drawing such that this context shows its slice of it.
  CGContextTranslateCTM(context,
                        -piece.origin.x,
                        -(frame.size.height
                          - piece.origin.y
                          - piece.size.height));
  border_draw_content(border, context, frame, settings);
}

static void border_draw(struct border* border, CGRect frame, struct settings* settings) {
  bool complete = true;
  for (int i = 0; i < border->num_pieces; i++) {
    uint32_t wid = border->wids[i];
    // The drawing context is only kept alive while drawing: holding it keeps
    // a client-side copy of the backing store resident for every window.
    CGContextRef context = SLWindowContextCreate(border->cid, wid, NULL);
    if (context) {
      CGContextSetInterpolationQuality(context, kCGInterpolationNone);
      border_draw_piece(border, context, frame, border->pieces[i], settings);
      CGContextRelease(context);
      SLSFlushWindowContentRegion(border->cid, wid, NULL);
    } else {
      complete = false;
    }
    SLSWindowThaw(border->cid, wid);
  }
  border->needs_redraw = !complete;
}

static struct layer_style border_layer_style(struct border* border, struct settings* settings) {
  struct layer_style style = { 0 };
  float level = border_effective_focus_level(border);
  style.color = color_style_mix(&settings->inactive_window,
                                &settings->active_window,
                                level,
                                &style.glow_strength       );
  style.background = settings->background;
  style.show_background = settings->show_background
                          && settings->border_order != BORDER_ORDER_ABOVE;
  style.border_width = settings->border_width;
  style.outer_offset = settings->border_width + BORDER_PADDING;
  style.inner_radius = border->inner_radius;
  style.border_style = settings->border_style;
  style.corner_radius = settings->border_style == BORDER_STYLE_ROUND_UNIFORM
                        ? 9.f
                        : border->radius;
  style.truly_square = settings->border_style == BORDER_STYLE_SQUARE
                       && settings->border_order == BORDER_ORDER_ABOVE
                       && settings->border_width >= BORDER_TSMW;
  return style;
}

static bool border_layer_draw(struct border* border, CGRect frame, struct settings* settings) {
  struct layer_style style = border_layer_style(border, settings);
  if (!layer_border_update(border->layer, &style, frame.size)) {
    border->layer_failed = true;
    return false;
  }
  border->needs_redraw = false;
  return true;
}

void border_create_window(struct border* border, CGRect frame, bool unmanaged, bool hidpi) {
  pthread_mutex_lock(&border->mutex);
  int cid = border->cid;

  border->use_layer = false;
  border->layer = NULL;

  if (settings_layer_allowed(border_get_settings(border))
      && !border->layer_failed
      && !unmanaged
      && !border->is_proxy) {
    uint32_t layer_wid = 0;
    border->layer = layer_border_create(cid, frame, unmanaged, hidpi, &layer_wid);
    if (border->layer) {
      border->wids[0] = layer_wid;
      border->num_pieces = 1;
      border->pieces[0] = frame;
      border->use_layer = true;
    }
  }

  if (!border->use_layer) {
    debug("Drawing this border into a backing store\n");
    border->num_pieces = border_layout_pieces(border, frame, border_get_settings(border), border->pieces);
    for (int i = 0; i < border->num_pieces; ++i) {
      CGRect shape = {CGPointZero, border->pieces[i].size};
      border->wids[i] = window_create(cid, CGRectIsNull(frame) ? frame : shape, hidpi, unmanaged);
      if (!border->wids[i]) {
        // Release only the strips that were actually created. A subsequent
        // update can retry the full layout.
        border->num_pieces = i;
        border_destroy_window(border);
        pthread_mutex_unlock(&border->mutex);
        return;
      }
    }
  }

  border->frame = frame;
  border->needs_redraw = true;
  border->fresh_surface = true;

  if (!border->sid) border->sid = window_space_id(cid, border->target_wid);
  if (windows_send_to_space(cid, border->wids, border->num_pieces, border->sid)) {
    border->applied_sid = border->sid;
  }
  pthread_mutex_unlock(&border->mutex);
}

void border_update_internal(struct border* border, struct settings* settings) {
  if (border->is_destroyed) return;
  if (border->external_proxy_wid) {
    border->stale_props = true;
    return;
  }

  if (border_release_invisible_surface(border, settings) || g_mission_control_active) return;

  int cid = border->cid;
  CGRect frame;
  if (!border_calculate_bounds(border, &frame, settings)) return;

  // The sticky tag is not cached, no event announces a change of it
  bool refetch_props = border->stale_props || !border->num_pieces;
  if (refetch_props) {
    uint64_t current_sid = window_space_id(cid, border->target_wid);
    if (current_sid) border->sid = current_sid;
  }

  struct window_props props = window_query_props(cid, border->target_wid);
  border->sticky = props.tags & WINDOW_TAG_STICKY;
  if (!border->sticky && border->applied_sticky) {
    // Active-only mode can reuse the same strips for a different target.
    // Drop their all-Spaces tag before assigning the new Space.
    uint64_t sticky = WINDOW_TAG_STICKY;
    for (int i = 0; i < border->num_pieces; ++i)
      SLSClearWindowTags(cid, border->wids[i], &sticky, 0x40);
    border->applied_sticky = false;
    border->applied_sid = 0;
  }
  if (!border->sticky && !is_space_visible(cid, border->sid)) return;

  bool shown = false;
  SLSWindowIsOrderedIn(cid, border->target_wid, &shown);
  if (!shown && !border->is_proxy) {
    border_hide(border);
    return;
  }

  if (refetch_props) {
    border->level = props.level;
    border->sub_level = window_sub_level(cid, border->target_wid);
    border->has_visible_sheet = !border->is_proxy
                              && window_has_visible_sheet(cid, border->target_wid);
    border->stale_props = false;
  }

  int level = border->level;
  int sub_level = border->sub_level;

  // Ordering above a parent places the border above its entire sheet group.
  int order = border->has_visible_sheet ? BORDER_ORDER_BELOW : settings->border_order;
  bool pin_above = order == BORDER_ORDER_ABOVE
                   && border->focused
                   && !border->is_proxy;

  // Switch renderers when the settings no longer (or now again) allow layer
  // windows, e.g. after the inactive color became visible at runtime
  if (border->num_pieces && !border->is_proxy) {
    bool want_layer = settings_layer_allowed(settings) && !border->layer_failed;
    if (want_layer != border->use_layer) border_destroy_window(border);
  }

  CGRect pieces[BORDER_MAX_PIECES] = {frame};
  int count = border_layout_pieces(border, frame, settings, pieces);
  if (!border->use_layer && border->num_pieces && count != border->num_pieces) {
    border_destroy_window(border);
  }

  if (!border->num_pieces) {
    border_create_window(border,
                         frame,
                         border->is_proxy,
                         settings->hidpi  );
    if (!border->num_pieces) return;
  } else if (!border->sticky && border->sid && border->applied_sid != border->sid) {
    if (windows_send_to_space(cid, border->wids, border->num_pieces, border->sid)) {
      border->applied_sid = border->sid;
    }
  }

  if (border->use_layer && border->has_visible_sheet) {
    // Layer windows cannot be stacked beneath a sheet during a focus fade.
    border_hide(border);
    return;
  }

  bool disabled_update = false;
  if (border->use_layer) pieces[0] = frame;
  if (!CGRectEqualToRect(frame, border->frame)
      || !CGRectEqualToRect(pieces[0], border->pieces[0])) {
    disabled_update = true;
    SLSDisableUpdate(cid);
    for (int i = 0; i < border->num_pieces; ++i) {
      border->pieces[i] = pieces[i];
      CGRect shape = {CGPointZero, pieces[i].size};
      CFTypeRef region = NULL;
      CGSNewRegionWithRect(&shape, &region);
      if (!region) {
        border_destroy_window(border);
        SLSReenableUpdate(cid);
        return;
      }
      if (!border->use_layer) SLSWindowFreezeWithOptions(cid, border->wids[i], NULL);
      SLSSetWindowShape(cid, border->wids[i], border->origin.x + pieces[i].origin.x,
                        border->origin.y + pieces[i].origin.y, region);
      CFRelease(region);
    }
    border->fresh_surface = true;
    border->needs_redraw = true;
    border->frame = frame;
  }

  if (border->use_layer && !border_layer_draw(border, frame, settings)) {
    border_destroy_window(border);
    border_create_window(border, frame, border->is_proxy, settings->hidpi);
    if (!border->num_pieces) {
      if (disabled_update) SLSReenableUpdate(cid);
      return;
    }
  }

  if (!border->use_layer && border->needs_redraw) {
    border_draw(border, frame, settings);
  }

  CFTypeRef transaction = SLSTransactionCreate(cid);
  if (!transaction) {
    if (disabled_update) SLSReenableUpdate(cid);
    return;
  }
  for (int i = 0; i < border->num_pieces; i++) {
    uint32_t wid = border->wids[i];
    CGPoint origin = CGPointMake(border->origin.x + border->pieces[i].origin.x, border->origin.y + border->pieces[i].origin.y);
    SLSTransactionMoveWindowWithGroup(transaction, wid, origin);

    if (!border->is_proxy) {
      // A reused active-only border may still be transparent if focus
      // changed while its previous target was being animated by yabai.
      if (!border->tags_applied) SLSTransactionSetWindowAlpha(transaction, wid, 1.f);
      CGAffineTransform transform = CGAffineTransformIdentity;
      transform.tx = -origin.x;
      transform.ty = -origin.y;
      SLSTransactionSetWindowTransform(transaction, wid, 0, 0, transform);
    }
    SLSTransactionSetWindowLevel(transaction, wid, level);
    SLSTransactionSetWindowSubLevel(transaction, wid, pin_above ? sub_level + 1 : sub_level);
    SLSTransactionOrderWindow(transaction,
                              wid,
                              order,
                              border->target_wid      );
  }
  SLSTransactionCommit(transaction, 0);
  CFRelease(transaction);
  border->is_hidden = false;

  if (!border->tags_applied
      || refetch_props
      || border->applied_sticky != border->sticky) {
    uint64_t set_tags = (1ULL << 1) | (1ULL << 9);
    uint64_t clear_tags = 0;

    if (border->sticky) {
      set_tags |= WINDOW_TAG_STICKY;
      clear_tags |= (1ULL << 45);
    }

    for (int i = 0; i < border->num_pieces; ++i) {
      SLSSetWindowTags(cid, border->wids[i], &set_tags, 0x40);
      SLSClearWindowTags(cid, border->wids[i], &clear_tags, 0x40);
    }

    border->tags_applied = true;
    border->applied_sticky = border->sticky;
  }

  if (disabled_update) SLSReenableUpdate(cid);
}

void border_init(struct border* border, int cid) {
  memset(border, 0, sizeof(struct border));
  border->ref_count = 1;
  pthread_mutexattr_t mattr;
  pthread_mutexattr_init(&mattr);
  pthread_mutexattr_settype(&mattr, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&border->mutex, &mattr);
  pthread_mutexattr_destroy(&mattr);
  animation_init(&border->animation);
  border->stale_props = true;
  if (cid) border->cid = cid;
  else border->cid = SLSMainConnectionID();
}

struct border* border_create() {
  struct border* border = malloc(sizeof(struct border));
  int cid = 0;
  SLSNewConnection(0, &cid);
  border_init(border, cid);
  return border;
}

void border_fade_stop(struct border* border) {
  if (!border->fade_timer) return;
  dispatch_source_cancel(border->fade_timer);
  dispatch_release(border->fade_timer);
  border->fade_timer = NULL;
}

static void border_fade_step(struct border* border) {
  pthread_mutex_lock(&border->mutex);
  if (border->is_destroyed) {
    border_fade_stop(border);
    pthread_mutex_unlock(&border->mutex);
    return;
  }

  struct settings* settings = border_get_settings(border);

  uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
  float step = settings->fade_duration > 0.f
               ? (now - border->fade_last_tick) / 1e6f
                 / settings->fade_duration
               : 1.f;
  border->fade_last_tick = now;

  float target = border->focused ? 1.f : 0.f;
  border->focus_level = border->focus_level < target
                        ? fminf(border->focus_level + step, target)
                        : fmaxf(border->focus_level - step, target);

  // The final frame is drawn from the focus state alone
  if (border->focus_level == target) border_fade_stop(border);

  if (border_release_invisible_surface(border, settings)) {
    pthread_mutex_unlock(&border->mutex);
    return;
  }

  // A skipped frame is redrawn by the next regular update
  border->needs_redraw = true;
  if (border->num_pieces
      && !border->too_small
      && !border->external_proxy_wid
      && !g_mission_control_active  ) {
    if (border->use_layer) {
      if (!border_layer_draw(border, border->frame, settings)) {
        border_destroy_window(border);
        border_create_window(border, border->frame, border->is_proxy, settings->hidpi);
        if (border->num_pieces) border_draw(border, border->frame, settings);
      }
    } else if (border->num_pieces) {
      border_draw(border, border->frame, settings);
    }
    if (border->focused && border->is_hidden) border_unhide(border);
  }
  pthread_mutex_unlock(&border->mutex);
}

void border_set_focused(struct border* border, bool focused) {
  struct settings* settings = border_get_settings(border);

  pthread_mutex_lock(&border->mutex);
  if (settings->fade_duration > 0.f && !border->fade_timer) {
    border->focus_level = border->focused ? 1.f : 0.f;
    border->fade_last_tick = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    border->fade_timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,
                                                0,
                                                0,
                                                dispatch_get_main_queue());
    dispatch_source_set_timer(border->fade_timer,
                              dispatch_time(DISPATCH_TIME_NOW,
                                            BORDER_FADE_INTERVAL),
                              BORDER_FADE_INTERVAL,
                              NSEC_PER_MSEC                     );
    dispatch_source_set_event_handler(border->fade_timer, ^{
      border_fade_step(border);
    });
    dispatch_resume(border->fade_timer);
  }
  border->focused = focused;
  border->needs_redraw = true;
  pthread_mutex_unlock(&border->mutex);

  border_update(border, true);
}

void border_destroy(struct border* border) {
  if (!border) return;
  pthread_mutex_lock(&border->mutex);
  if (border->is_destroyed) {
    pthread_mutex_unlock(&border->mutex);
    return;
  }
  border->is_destroyed = true;
  pthread_mutex_unlock(&border->mutex);

  border_hide(border);
  dispatch_async(dispatch_get_main_queue(), ^{
    pthread_mutex_lock(&border->mutex);
    border_fade_stop(border);
    border_destroy_window(border);
    if (border->proxy) {
      border_destroy(border->proxy);
      border->proxy = NULL;
    }
    animation_stop(&border->animation);
    if (!border->is_proxy && border->cid != SLSMainConnectionID())
      SLSReleaseConnection(border->cid);
    pthread_mutex_unlock(&border->mutex);
    border_release(border);
  });
}

void border_move(struct border* border) {
  pthread_mutex_lock(&border->mutex);
  if (border->is_destroyed || border->external_proxy_wid) {
    pthread_mutex_unlock(&border->mutex);
    return;
  }
  pthread_mutex_unlock(&border->mutex);

  float border_width = border_get_settings(border)->border_width;
  border_retain(border);
  dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_HIGH, 0), ^{
    pthread_mutex_lock(&border->mutex);
    if (border->is_destroyed || border->external_proxy_wid) {
      pthread_mutex_unlock(&border->mutex);
      border_release(border);
      return;
    }
    CGRect window_frame;
    if (SLSGetWindowBounds(border->cid, border->target_wid, &window_frame) != kCGErrorSuccess) {
      pthread_mutex_unlock(&border->mutex);
      border_release(border);
      return;
    }
    CGPoint origin = { .x = window_frame.origin.x
                            - border_width
                            - BORDER_PADDING,
                       .y = window_frame.origin.y
                            - border_width
                            - BORDER_PADDING          };

    if (border->num_pieces) {
      CFTypeRef transaction = SLSTransactionCreate(border->cid);
      if (transaction) {
        for (int i = 0; i < border->num_pieces; ++i) {
          CGPoint p = CGPointMake(origin.x + border->pieces[i].origin.x, origin.y + border->pieces[i].origin.y);
          SLSTransactionMoveWindowWithGroup(transaction, border->wids[i], p);
        }
        SLSTransactionCommit(transaction, 0);
        CFRelease(transaction);
      }
    }
    border->target_bounds = window_frame;
    border->origin = origin;
    pthread_mutex_unlock(&border->mutex);
    border_release(border);
  });
}

void border_space_change_begin(void) {
  g_space_change_deadline = dispatch_time(DISPATCH_TIME_NOW, SPACE_SETTLE_NS);
}

void border_update(struct border* border, bool try_async) {
  if (!border) return;
  if (!pthread_main_np()) {
    border_retain(border);
    dispatch_async(dispatch_get_main_queue(), ^{
      if (!border->is_destroyed) border_update(border, try_async);
      border_release(border);
    });
    return;
  }

  pthread_mutex_lock(&border->mutex);
  if (border->is_destroyed) {
    pthread_mutex_unlock(&border->mutex);
    return;
  }
  uint64_t gen = ++border->update_generation;
  pthread_mutex_unlock(&border->mutex);

  uint64_t delay = dispatch_time(DISPATCH_TIME_NOW, 0) < g_space_change_deadline
      ? DEBOUNCE_SPACE_NS
      : DEBOUNCE_NORMAL_NS;

  border_retain(border);
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)delay),
                 dispatch_get_main_queue(), ^{
    pthread_mutex_lock(&border->mutex);
    if (!border->is_destroyed && gen == border->update_generation) {
      struct settings* settings = border_get_settings(border);
      border_update_internal(border, settings);
    }
    pthread_mutex_unlock(&border->mutex);
    border_release(border);
  });
}

void border_invalidate_props(struct border* border) {
  pthread_mutex_lock(&border->mutex);
  border->stale_props = true;
  pthread_mutex_unlock(&border->mutex);
}

void border_hide(struct border* border) {
  pthread_mutex_lock(&border->mutex);
  border->is_hidden = true;
  if (border->num_pieces) {
    CFTypeRef transaction = SLSTransactionCreate(border->cid);
    if (transaction) {
      for (int i = 0; i < border->num_pieces; ++i)
        SLSTransactionOrderWindow(transaction, border->wids[i], 0, border->target_wid);
      SLSTransactionCommit(transaction, 0);
      CFRelease(transaction);
    }
  }
  pthread_mutex_unlock(&border->mutex);
}

void border_unhide(struct border* border) {
  pthread_mutex_lock(&border->mutex);
  struct settings* settings = border_get_settings(border);
  if (border->is_destroyed
      || border->too_small
      || g_mission_control_active
      || border->external_proxy_wid
      || (border->use_layer && border->has_visible_sheet)
      || (!border->sticky && !is_space_visible(border->cid, border->sid))
      || (!border->focused
          && !border->fade_timer
          && !border->is_proxy
          && border_inactive_is_invisible(settings))) {
    pthread_mutex_unlock(&border->mutex);
    return;
  }

  if (!border->num_pieces) {
    pthread_mutex_unlock(&border->mutex);
    border_invalidate_props(border);
    border_update(border, true);
    return;
  }

  CFTypeRef transaction = SLSTransactionCreate(border->cid);
  if (transaction) {
    int order = border->has_visible_sheet ? BORDER_ORDER_BELOW : settings->border_order;
    for (int i = 0; i < border->num_pieces; ++i)
      SLSTransactionOrderWindow(transaction, border->wids[i], order, border->target_wid);
    SLSTransactionCommit(transaction, 0);
    CFRelease(transaction);
    border->is_hidden = false;
  }
  pthread_mutex_unlock(&border->mutex);
}
