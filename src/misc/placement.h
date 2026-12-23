// SPDX-License-Identifier: GPL-3.0-only
// Adapted from qeesung/JankyBorders for JankyBorders Studio.

#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <math.h>
#include <stdbool.h>

enum border_position { POSITION_OUTSIDE, POSITION_INSIDE, POSITION_AUTO };
enum inset_edge {
  INSET_LEFT = 1, INSET_RIGHT = 2, INSET_TOP = 4, INSET_BOTTOM = 8,
  INSET_ALL = INSET_LEFT | INSET_RIGHT | INSET_TOP | INSET_BOTTOM
};

static inline bool valid_window_frame(CGRect rect) {
  return isfinite(rect.origin.x) && isfinite(rect.origin.y)
      && isfinite(rect.size.width) && isfinite(rect.size.height)
      && rect.size.width > 0 && rect.size.height > 0
      && isfinite(CGRectGetMaxX(rect)) && isfinite(CGRectGetMaxY(rect));
}

// Work in WindowServer coordinates. An edge on the seam between two
// displays belongs to the display containing most of the target.
static inline unsigned clipped_edges(CGRect window, CGFloat clearance,
                                     const CGRect* displays, size_t count) {
  CGFloat best = 0;
  CGRect screen = CGRectNull;
  for (size_t i = 0; i < count; ++i) {
    CGRect overlap = CGRectIntersection(window, displays[i]);
    if (CGRectIsEmpty(overlap)) continue;
    CGFloat area = overlap.size.width * overlap.size.height;
    if (area > best) { best = area; screen = displays[i]; }
  }
  if (!best) return 0;
  unsigned edges = 0;
  if (CGRectGetMinX(window) - clearance < CGRectGetMinX(screen)) edges |= INSET_LEFT;
  if (CGRectGetMaxX(window) + clearance > CGRectGetMaxX(screen)) edges |= INSET_RIGHT;
  if (CGRectGetMinY(window) - clearance < CGRectGetMinY(screen)) edges |= INSET_TOP;
  if (CGRectGetMaxY(window) + clearance > CGRectGetMaxY(screen)) edges |= INSET_BOTTOM;
  return edges;
}

static inline unsigned window_inset_edges(CGRect window, CGFloat clearance) {
  CGDirectDisplayID ids[32];
  CGRect screens[32];
  uint32_t count = 0;
  if (CGGetActiveDisplayList(32, ids, &count) != kCGErrorSuccess) return 0;
  for (uint32_t i = 0; i < count; ++i) screens[i] = CGDisplayBounds(ids[i]);
  return clipped_edges(window, clearance, screens, count);
}

// The drawing context has a bottom-left origin. Leave the same gap on
// the inside of a clipped edge as on the outside of an unobstructed edge.
static inline CGRect placed_stroke(CGRect bounds, unsigned edges, CGFloat width, CGFloat gap) {
  CGFloat distance = gap + width / 2;
  CGFloat left = edges & INSET_LEFT ? distance : -distance;
  CGFloat right = edges & INSET_RIGHT ? distance : -distance;
  CGFloat top = edges & INSET_TOP ? distance : -distance;
  CGFloat bottom = edges & INSET_BOTTOM ? distance : -distance;
  return CGRectMake(bounds.origin.x + left, bounds.origin.y + bottom,
                    bounds.size.width - left - right, bounds.size.height - top - bottom);
}
