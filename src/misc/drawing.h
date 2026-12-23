// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

// Overlap neighboring side regions slightly, so that their antialiased edges add
// up to full coverage instead of leaving a hairline seam where they meet
#define BORDER_SIDE_OVERLAP 0.25f

// Clockwise, as drawing_clip_to_side rotates by one quarter turn per side
enum border_side {
  BORDER_SIDE_TOP,
  BORDER_SIDE_RIGHT,
  BORDER_SIDE_BOTTOM,
  BORDER_SIDE_LEFT,
  BORDER_SIDE_COUNT
};

// The per side clip extends this far past `rect` to cover everything drawn
// outside of it. The value is unconstrained: the context is already clipped to
// the border frame, so only the part of the trapezoid inside the frame paints.
#define BORDER_SIDE_OUTSET 1000.0f

struct gradient {
  enum { TL_TO_BR, TR_TO_BL } direction;
  uint32_t color1;
  uint32_t color2;
};

static inline bool colors_are_uniform(const uint32_t colors[BORDER_SIDE_COUNT]) {
  return colors[0] == colors[1]
      && colors[0] == colors[2]
      && colors[0] == colors[3];
}

static inline void colors_from_hex(uint32_t hex, float* a, float* r, float* g, float* b) {
  *a = ((hex >> 24) & 0xff) / 255.f;
  *r = ((hex >> 16) & 0xff) / 255.f;
  *g = ((hex >> 8) & 0xff) / 255.f;
  *b = ((hex >> 0) & 0xff) / 255.f;
}

static inline void colors_mix(uint32_t color1,
                              uint32_t color2,
                              float* a,
                              float* r,
                              float* g,
                              float* b) {
  float a1, r1, g1, b1;
  float a2, r2, g2, b2;
  colors_from_hex(color1, &a1, &r1, &g1, &b1);
  colors_from_hex(color2, &a2, &r2, &g2, &b2);

  float alpha_sum = a1 + a2;
  *a = alpha_sum / 2.0f;
  if (alpha_sum > 0.0f) {
    *r = (r1 * a1 + r2 * a2) / alpha_sum;
    *g = (g1 * a1 + g2 * a2) / alpha_sum;
    *b = (b1 * a1 + b2 * a2) / alpha_sum;
  } else {
    *r = 0.0f;
    *g = 0.0f;
    *b = 0.0f;
  }
}

static inline uint32_t colors_lerp(uint32_t from, uint32_t to, float t) {
  float fa, fr, fg, fb, ta, tr, tg, tb;
  colors_from_hex(from, &fa, &fr, &fg, &fb);
  colors_from_hex(to, &ta, &tr, &tg, &tb);

  // Mix premultiplied colors, such that fading from or to a transparent
  // color does not pass through its (invisible) rgb components
  float a = fa + (ta - fa) * t;
  if (a <= 0.f) return 0;
  float r = (fr * fa + (tr * ta - fr * fa) * t) / a;
  float g = (fg * fa + (tg * ta - fg * fa) * t) / a;
  float b = (fb * fa + (tb * ta - fb * fa) * t) / a;

  return ((uint32_t)lroundf(a * 255.f) << 24)
         | ((uint32_t)lroundf(r * 255.f) << 16)
         | ((uint32_t)lroundf(g * 255.f) << 8)
         | (uint32_t)lroundf(b * 255.f);
}

static inline void drawing_set_fill(CGContextRef context, uint32_t color) {
  float a,r,g,b;
  colors_from_hex(color, &a, &r, &g, &b);
  CGContextSetRGBFillColor(context, r, g, b, a);
}

static inline void drawing_set_stroke(CGContextRef context, uint32_t color) {
  float a,r,g,b;
  colors_from_hex(color, &a, &r, &g, &b);
  CGContextSetRGBStrokeColor(context, r, g, b, a);
}

static inline void drawing_set_stroke_and_fill(CGContextRef context, uint32_t color, float glow) {
  float a,r,g,b;
  colors_from_hex(color, &a, &r, &g, &b);
  CGContextSetRGBFillColor(context, r, g, b, a);
  CGContextSetRGBStrokeColor(context, r, g, b, a);

  if (glow > 0.f) {
    CGColorRef color_ref = CGColorCreateGenericRGB(r, g, b, glow);
    CGContextSetShadowWithColor(context, CGSizeZero, 10.0, color_ref);
    CGColorRelease(color_ref);
  }
}

static inline void drawing_clip_between_rect_and_path(CGContextRef context, CGRect frame, CGPathRef path) {
  CGMutablePathRef clip_path = CGPathCreateMutable();
  CGPathAddRect(clip_path, NULL, frame);
  CGPathAddPath(clip_path, NULL, path);
  CGContextAddPath(context, clip_path);
  CGContextEOClip(context);
  CFRelease(clip_path);
}

// Clips the context to the region of `rect` that belongs to `side`, i.e. the
// region closer to this side than to any other. Neighboring regions meet at the
// 45 degree lines through the corners, like the mitered joints of a picture
// frame.
static inline void drawing_clip_to_side(CGContextRef context, CGRect rect, enum border_side side) {
  bool horizontal = side == BORDER_SIDE_TOP || side == BORDER_SIDE_BOTTOM;

  // Distance from the center to the side (a) and half the length of the side (b)
  float a = 0.5f * (horizontal ? rect.size.height : rect.size.width);
  float b = 0.5f * (horizontal ? rect.size.width : rect.size.height)
            + BORDER_SIDE_OVERLAP;

  // The region ends where it meets the opposing side (a) or where the diagonals
  // of the two adjacent corners cross (b)
  float depth = fminf(a, b);

  // The top region, centered in the rect, u along the side and v towards it.
  // The outer edge sits on the same diagonal through the corner for any outset,
  // and the context is already clipped to the frame, so BORDER_SIDE_OUTSET only
  // needs to be large enough to reach past it.
  CGPoint trapezoid[] = { { -(b + BORDER_SIDE_OUTSET), a + BORDER_SIDE_OUTSET },
                          {  (b + BORDER_SIDE_OUTSET), a + BORDER_SIDE_OUTSET },
                          {  (b - depth),  a - depth  },
                          { -(b - depth),  a - depth  } };

  // The other sides are the same shape rotated a quarter turn each, which is why
  // enum border_side is ordered clockwise
  CGAffineTransform transform = CGAffineTransformRotate(
                                  CGAffineTransformMakeTranslation(
                                    CGRectGetMidX(rect),
                                    CGRectGetMidY(rect)            ),
                                  -M_PI_2 * (double)side            );

  CGMutablePathRef path = CGPathCreateMutable();
  CGPathAddLines(path, &transform, trapezoid, 4);
  CGPathCloseSubpath(path);

  CGContextAddPath(context, path);
  CGContextClip(context);
  CFRelease(path);
}

static inline CGPathRef drawing_create_rect_path(CGRect rect, float inset) {
  return CGPathCreateWithRect(CGRectInset(rect, inset, inset), NULL);
}

static inline CGPathRef drawing_create_rounded_rect_path(CGRect rect, float border_radius) {
  if (border_radius == 0.f) return CGPathCreateWithRect(rect, NULL);
  return CGPathCreateWithRoundedRect(rect, border_radius, border_radius, NULL);
}

// With a gap, every style uses an outline. Offset the stroke's centre by
// half its width as well, leaving the full gap clear at its inner edge.
// Keep the window's original path for the optional background fill.
static inline void drawing_prepare_gap(CGContextRef context, CGRect frame,
                                       CGRect* bounds, float* radius,
                                       float gap, float width, bool glow) {
  if (gap <= 0.f) return;
  if (glow) {
    CGRect hole = CGRectInset(*bounds, -gap, -gap);
    CGPathRef clip = drawing_create_rounded_rect_path(hole, *radius > 0 ? *radius + gap : 0);
    drawing_clip_between_rect_and_path(context, frame, clip);
    CGPathRelease(clip);
  }
  float outset = gap + width / 2.f;
  *bounds = CGRectInset(*bounds, -outset, -outset);
  if (*radius > 0.f) *radius += outset;
}

static inline void drawing_add_rect_with_inset(CGContextRef context, CGRect rect, float inset) {
  CGPathRef square_path = drawing_create_rect_path(rect, inset);
  CGContextAddPath(context, square_path);
  CFRelease(square_path);
}

static inline void drawing_add_rounded_rect(CGContextRef context, CGRect rect, float border_radius) {
  CGPathRef stroke_path = drawing_create_rounded_rect_path(rect, border_radius);
  CGContextAddPath(context, stroke_path);
  CFRelease(stroke_path);
}

// Paints `path` with one color per side of `rect`, clipping each pass to the
// region belonging to that side. A border whose sides share one color is painted
// in a single pass, and so is a NULL `colors`, which keeps whichever color the
// context already carries.
static inline void drawing_paint_path(CGContextRef context, CGPathRef path, CGRect rect, const uint32_t* colors, float glow, bool fill) {
  bool per_side = colors && !colors_are_uniform(colors);

  for (int side = 0; side < (per_side ? BORDER_SIDE_COUNT : 1); side++) {
    if (per_side && !(colors[side] & 0xff000000)) continue;

    CGContextSaveGState(context);
    if (per_side) drawing_clip_to_side(context, rect, side);
    if (colors) drawing_set_stroke_and_fill(context, colors[side], glow);

    CGContextAddPath(context, path);
    if (fill) CGContextFillPath(context);
    else CGContextStrokePath(context);
    CGContextRestoreGState(context);
  }
}

static inline void drawing_draw_square_with_inset(CGContextRef context, CGRect rect, float inset, const uint32_t* colors, float glow) {
  CGPathRef square_path = drawing_create_rect_path(rect, inset);
  drawing_paint_path(context, square_path, rect, colors, glow, true);
  CFRelease(square_path);
}

static inline void drawing_draw_square_gradient_with_inset(CGContextRef context, CGGradientRef gradient, CGPoint dir[2], CGRect rect, float inset) {
  drawing_add_rect_with_inset(context, rect, inset);
  CGContextClip(context);
  CGContextDrawLinearGradient(context, gradient, dir[0], dir[1], 0);
}

static inline void drawing_draw_rounded_rect_with_inset(CGContextRef context, CGRect rect, float border_radius, bool fill, const uint32_t* colors, float glow) {
  CGPathRef stroke_path = drawing_create_rounded_rect_path(rect, border_radius);
  drawing_paint_path(context, stroke_path, rect, colors, glow, fill);
  CFRelease(stroke_path);
}

static inline void drawing_draw_rounded_gradient_with_inset(CGContextRef context, CGGradientRef gradient, CGPoint dir[2], CGRect rect, float border_radius) {
  drawing_add_rounded_rect(context, rect, border_radius);
  CGContextReplacePathWithStrokedPath(context);
  CGContextClip(context);
  CGContextDrawLinearGradient(context, gradient, dir[0], dir[1], 0);
}

static inline void drawing_draw_gradient_glow(CGContextRef context,
                                              const struct gradient* gradient,
                                              CGRect path_rect,
                                              float inset,
                                              float corner_radius,
                                              float blur_radius,
                                              float glow,
                                              bool square) {
  if (glow <= 0.f) return;
  float a, r, g, b;
  colors_mix(gradient->color1, gradient->color2, &a, &r, &g, &b);
  CGColorRef glow_color = CGColorCreateGenericRGB(r, g, b, a * glow);

  CGContextSaveGState(context);
  CGContextSetShadowWithColor(context, CGSizeZero, blur_radius, glow_color);
  CGColorRelease(glow_color);
  CGContextSetRGBFillColor(context, 1.0f, 1.0f, 1.0f, 1.0f);
  CGContextSetRGBStrokeColor(context, 1.0f, 1.0f, 1.0f, 1.0f);
  if (square) {
    drawing_add_rect_with_inset(context, path_rect, inset);
    CGContextFillPath(context);
  } else {
    drawing_add_rounded_rect(context, path_rect, corner_radius);
    CGContextStrokePath(context);
  }

  CGContextSetShadowWithColor(context, CGSizeZero, 0, NULL);
  CGContextSetBlendMode(context, kCGBlendModeDestinationOut);
  if (square) {
    drawing_add_rect_with_inset(context, path_rect, inset);
    CGContextFillPath(context);
  } else {
    drawing_add_rounded_rect(context, path_rect, corner_radius);
    CGContextStrokePath(context);
  }
  CGContextRestoreGState(context);
}

static inline void drawing_draw_filled_path(CGContextRef context, CGPathRef path, uint32_t color) {
  drawing_set_fill(context, color);
  drawing_set_stroke(context, 0);
  CGContextAddPath(context, path);
  CGContextFillPath(context);
}

static inline CGGradientRef drawing_create_gradient(const struct gradient* gradient, CGAffineTransform trans, CGPoint direction[2]) {
  float a1, a2, r1, r2, g1, g2, b1, b2;
  colors_from_hex(gradient->color1, &a1, &r1, &g1, &b1);
  colors_from_hex(gradient->color2, &a2, &r2, &g2, &b2);
  CGColorRef c[] = { CGColorCreateSRGB(r1, g1, b1, a1),
                     CGColorCreateSRGB(r2, g2, b2, a2) };
  if (!c[0] || !c[1]) {
    if (c[0]) CGColorRelease(c[0]);
    if (c[1]) CGColorRelease(c[1]);
    return NULL;
  }
  CFArrayRef cfc = CFArrayCreate(NULL,
                                 (const void **)c,
                                 2,
                                 &kCFTypeArrayCallBacks);
  if (!cfc) {
    CGColorRelease(c[0]);
    CGColorRelease(c[1]);
    return NULL;
  }
  CGGradientRef result = CGGradientCreateWithColors(NULL, cfc, NULL);
  CFRelease(cfc);
  CGColorRelease(c[0]);
  CGColorRelease(c[1]);
  if (gradient->direction == TR_TO_BL) {
    direction[0] = CGPointMake(1, 1);
    direction[1] = CGPointZero;
  } else if (gradient->direction == TL_TO_BR) {
    direction[0] = CGPointMake(0, 1);
    direction[1] = CGPointMake(1, 0);
  }
  direction[0] = CGPointApplyAffineTransform(direction[0], trans);
  direction[1] = CGPointApplyAffineTransform(direction[1], trans);
  return result;
}

// Nine slice: a solid rounded border is four cached corner rasterisations plus
// one row (or column) of each, stretched along the edge. The bands are sliced
// out of the corners instead of filled as rects because a stroke edge and a
// fill edge do not rasterise identically, and the corners are not mirrored
// because CoreGraphics resamples a mirrored arc.
struct nine_slice {
  uint32_t color;
  float border_width;
  float border_gap;
  float outer_offset;
  float corner_radius;
  float inner_radius;
  float scale;
  bool uniform;
};

static inline bool drawing_nine_slice_equal(const struct nine_slice* a, const struct nine_slice* b) {
  return a->color         == b->color
      && a->border_width  == b->border_width
      && a->border_gap    == b->border_gap
      && a->outer_offset  == b->outer_offset
      && a->corner_radius == b->corner_radius
      && a->inner_radius  == b->inner_radius
      && a->scale         == b->scale
      && a->uniform       == b->uniform;
}

// Distance from a frame corner past which nothing is curved anymore
static inline float drawing_nine_slice_extent(const struct nine_slice* ns) {
  float curved = ns->corner_radius > ns->inner_radius + 1.f
                 ? ns->corner_radius
                 : ns->inner_radius + 1.f;
  return ceilf(ns->outer_offset + curved) + 1.f;
}

static inline void drawing_draw_round_solid(CGContextRef context, CGRect frame, CGRect bounds, const struct nine_slice* ns) {
  CGContextSaveGState(context);
  drawing_set_stroke_and_fill(context, ns->color, 0.f);
  CGContextSetLineWidth(context, ns->border_width);

  CGMutablePathRef inner_clip_path = CGPathCreateMutable();
  CGPathAddRoundedRect(inner_clip_path,
                       NULL,
                       CGRectInset(bounds, 1.0, 1.0),
                       ns->inner_radius,
                       ns->inner_radius             );
  drawing_clip_between_rect_and_path(context, frame, inner_clip_path);
  CFRelease(inner_clip_path);

  float radius = ns->corner_radius;
  drawing_prepare_gap(context, frame, &bounds, &radius, ns->border_gap, ns->border_width, false);
  if (ns->uniform && ns->border_gap == 0.f) {
    drawing_draw_rounded_rect_with_inset(context, bounds, radius, true, NULL, 0.f);
  }
  drawing_draw_rounded_rect_with_inset(context, bounds, radius, false, NULL, 0.f);
  CGContextRestoreGState(context);
}

#define NINE_SLICE_BL 0
#define NINE_SLICE_BR 1
#define NINE_SLICE_TL 2
#define NINE_SLICE_TR 3

#define NINE_SLICE_LEFT   0
#define NINE_SLICE_RIGHT  1
#define NINE_SLICE_BOTTOM 2
#define NINE_SLICE_TOP    3

// Bands are one pixel along the edge, trimmed across it to the painted span:
// near is the distance from the frame edge to that span
struct nine_slice_cache {
  struct nine_slice key;
  CGImageRef corner[4];
  CGImageRef band[4];
  float near[4];
  float thickness[4];
};

static inline void drawing_nine_slice_release(struct nine_slice_cache* cache) {
  for (int i = 0; i < 4; ++i) {
    if (cache->band[i]) CGImageRelease(cache->band[i]);
    if (cache->corner[i]) CGImageRelease(cache->corner[i]);
    cache->band[i] = NULL;
    cache->corner[i] = NULL;
    cache->near[i] = 0.f;
    cache->thickness[i] = 0.f;
  }
}

// Renders a 2x2 corner square border, offset so that corner index lands in the
// bitmap. Device RGB keeps the colour conversion identical to the window's.
static inline CGContextRef drawing_nine_slice_corner(const struct nine_slice* ns, int index) {
  float extent = drawing_nine_slice_extent(ns);
  size_t pixels = (size_t)(extent * ns->scale + 0.5f);
  if (pixels == 0) return NULL;

  CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
  CGContextRef context = CGBitmapContextCreate(NULL,
                                               pixels,
                                               pixels,
                                               8,
                                               0,
                                               color_space,
                                               (CGBitmapInfo)kCGImageAlphaPremultipliedFirst
                                               | kCGBitmapByteOrder32Host    );
  CGColorSpaceRelease(color_space);
  if (!context) return NULL;

  CGContextScaleCTM(context, ns->scale, ns->scale);
  CGContextTranslateCTM(context,
                        (index == NINE_SLICE_BR || index == NINE_SLICE_TR)
                        ? -extent : 0.f,
                        (index == NINE_SLICE_TL || index == NINE_SLICE_TR)
                        ? -extent : 0.f                                   );

  CGRect frame = { { 0.f, 0.f }, { 2.f * extent, 2.f * extent } };
  CGRect bounds = CGRectInset(frame, ns->outer_offset, ns->outer_offset);
  drawing_draw_round_solid(context, frame, bounds, ns);
  return context;
}

static inline void drawing_nine_slice_span(const uint8_t* pixels, size_t stride, size_t count, size_t* first, size_t* last) {
  *first = count;
  *last = 0;
  for (size_t i = 0; i < count; ++i) {
    const uint8_t* p = pixels + i * stride;
    if (p[0] || p[1] || p[2] || p[3]) {
      if (i < *first) *first = i;
      *last = i + 1;
    }
  }
  if (*first > *last) *first = *last;
}

static inline bool drawing_nine_slice_build(struct nine_slice_cache* cache, const struct nine_slice* ns) {
  drawing_nine_slice_release(cache);
  cache->key = *ns;

  float extent = drawing_nine_slice_extent(ns);
  float scale = ns->scale;
  size_t pixels = (size_t)(extent * scale + 0.5f);
  if (pixels == 0) return false;

  CGContextRef corner[4] = { NULL, NULL, NULL, NULL };
  bool ok = true;

  for (int i = 0; i < 4; ++i) {
    corner[i] = drawing_nine_slice_corner(ns, i);
    if (!corner[i]) ok = false;
  }

  for (int i = 0; ok && i < 4; ++i) {
    cache->corner[i] = CGBitmapContextCreateImage(corner[i]);
    if (!cache->corner[i]) ok = false;
  }

  for (int i = 0; ok && i < 4; ++i) {
    bool vertical = (i == NINE_SLICE_LEFT || i == NINE_SLICE_RIGHT);
    int source = i == NINE_SLICE_RIGHT ? NINE_SLICE_BR
               : i == NINE_SLICE_TOP   ? NINE_SLICE_TL
                                       : NINE_SLICE_BL;

    const uint8_t* data = CGBitmapContextGetData(corner[source]);
    size_t row_bytes = CGBitmapContextGetBytesPerRow(corner[source]);
    size_t first, last;

    // The row (or column) of the corner farthest from its edge is the profile
    // of the straight band; image row 0 is the top row
    if (vertical) {
      drawing_nine_slice_span(data, 4, pixels, &first, &last);
    } else {
      drawing_nine_slice_span(data + (pixels - 1) * 4, row_bytes, pixels,
                              &first, &last                             );
    }

    if (last <= first) {
      cache->thickness[i] = 0.f;
      continue;
    }

    CGRect slice = vertical
                   ? CGRectMake((float)first, 0.f, (float)(last - first), 1.f)
                   : CGRectMake((float)(pixels - 1), (float)first,
                                1.f, (float)(last - first));
    cache->band[i] = CGImageCreateWithImageInRect(cache->corner[source], slice);
    if (!cache->band[i]) { ok = false; break; }

    cache->thickness[i] = (float)(last - first) / scale;

    cache->near[i] = (i == NINE_SLICE_LEFT || i == NINE_SLICE_TOP)
                     ? (float)first / scale
                     : extent - (float)last / scale;
  }

  for (int i = 0; i < 4; ++i) if (corner[i]) CGContextRelease(corner[i]);
  if (!ok) drawing_nine_slice_release(cache);
  return ok;
}

static inline void drawing_draw_nine_slice(CGContextRef context, CGRect frame, const struct nine_slice_cache* cache) {
  float extent = drawing_nine_slice_extent(&cache->key);
  float width = frame.size.width;
  float height = frame.size.height;
  float span_x = width - 2.f * extent;
  float span_y = height - 2.f * extent;
  float far_x = width - extent;
  float far_y = height - extent;

  float x = frame.origin.x;
  float y = frame.origin.y;

  const float* near = cache->near;
  const float* thick = cache->thickness;

  CGRect corners[4] = {
    { { x,         y         }, { extent, extent } },
    { { x + far_x, y         }, { extent, extent } },
    { { x,         y + far_y }, { extent, extent } },
    { { x + far_x, y + far_y }, { extent, extent } },
  };

  CGRect bands[4] = {
    { { x + near[0], y + extent }, { thick[0], span_y } },
    { { x + width - near[1] - thick[1], y + extent }, { thick[1], span_y } },
    { { x + extent, y + near[2] }, { span_x, thick[2] } },
    { { x + extent, y + height - near[3] - thick[3] }, { span_x, thick[3] } },
  };

  CGContextSaveGState(context);
  CGContextSetInterpolationQuality(context, kCGInterpolationNone);

  for (int i = 0; i < 4; ++i)
    CGContextDrawImage(context, corners[i], cache->corner[i]);

  for (int i = 0; i < 4; ++i) {
    bool vertical = (i == NINE_SLICE_LEFT || i == NINE_SLICE_RIGHT);
    if (!cache->band[i]) continue;
    if ((vertical ? span_y : span_x) <= 0.f) continue;
    CGContextDrawImage(context, bands[i], cache->band[i]);
  }

  CGContextRestoreGState(context);
}
