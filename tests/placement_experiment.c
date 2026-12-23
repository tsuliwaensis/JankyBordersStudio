// SPDX-License-Identifier: GPL-3.0-only
// Inside and Outside ship in Studio. Center remains a test-only comparison.
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "../src/misc/placement.h"

// Composite an opaque window over a stroke for order=below. Count visible
// pixels along the centre of the left edge, well away from the corners.
static int visible_pixels(CGRect path, int scale, bool below) {
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  int n = 128 * scale;
  CGContextRef ctx = CGBitmapContextCreate(NULL, n, n, 8, n * 4, space,
                                            kCGImageAlphaPremultipliedLast);
  assert(ctx);
  CGColorSpaceRelease(space);
  CGContextScaleCTM(ctx, scale, scale);
  CGContextSetLineWidth(ctx, 6);
  CGContextSetRGBStrokeColor(ctx, 1, 0, 0, 1);
  CGContextStrokeRect(ctx, path);
  if (below) CGContextClearRect(ctx, CGRectMake(24, 24, 80, 80));
  CGContextFlush(ctx);
  const uint32_t* row = (uint32_t*)CGBitmapContextGetData(ctx) + n * (n / 2);
  int count = 0;
  for (int x = 0; x < n/2; ++x) if (row[x]) ++count;
  CGContextRelease(ctx);
  return count;
}

int main(void) {
  CGRect window = CGRectMake(24, 24, 80, 80);
  for (int scale = 1; scale <= 2; ++scale) {
    for (int gap = 0; gap <= 3; gap += 3) {
      CGRect inside = placed_stroke(window, INSET_LEFT | INSET_RIGHT | INSET_TOP | INSET_BOTTOM, 6, gap);
      CGRect outside = placed_stroke(window, 0, 6, gap);
      assert(CGRectGetMinX(inside) - 3 == 24 + gap);
      assert(CGRectGetMinX(outside) + 3 == 24 - gap);
      assert(visible_pixels(inside, scale, false) == 6 * scale);
      assert(visible_pixels(inside, scale, true) == 0);
      assert(visible_pixels(outside, scale, false) == 6 * scale);
      assert(visible_pixels(outside, scale, true) == 6 * scale);
    }
    // A centered stroke intersects the edge, so it cannot leave a clear gap.
    assert(visible_pixels(window, scale, false) == 6 * scale);
    assert(visible_pixels(window, scale, true) == 3 * scale);
  }
  puts("P2.3 passed at 1x/2x. Visible points below an opaque window: inside 0, center 3, outside 6.");
}
