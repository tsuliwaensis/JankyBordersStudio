// Verifies that splitting a border into strip windows is pixel-identical to
// drawing it into a single full-size window:
//  1. Every pixel of every piece equals the same pixel of the full rendering.
//  2. No drawn (non-transparent) pixel of the full rendering lies outside the
//     pieces, i.e. nothing of the border is cut off.
//  3. The pieces tile the frame without overlap.
//
// The border drawing code is included directly, such that the static drawing
// routines are tested exactly as they are used.
#include "../src/border.c"

struct settings g_settings;
pid_t g_pid;
mach_port_t g_server_port;
bool g_mission_control_active;

// CoreGraphics anti-aliasing is not bit-exact under translation: allow a
// difference of a few levels (out of 255) per channel on edge pixels.
#define CHANNEL_TOLERANCE 3

static int g_failures = 0;
static int g_max_diff = 0;

static int channel_diff(uint32_t a, uint32_t b) {
  int max = 0;
  for (int i = 0; i < 4; i++) {
    int d = abs((int)((a >> (8*i)) & 0xff) - (int)((b >> (8*i)) & 0xff));
    if (d > max) max = d;
  }
  return max;
}
static int g_cases = 0;

static CGContextRef bitmap_create(float width, float height, float scale) {
  size_t w = (size_t)ceilf(width * scale);
  size_t h = (size_t)ceilf(height * scale);
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  CGContextRef context = CGBitmapContextCreate(NULL,
                                               w,
                                               h,
                                               8,
                                               w * 4,
                                               space,
                                               kCGImageAlphaPremultipliedLast);
  CGColorSpaceRelease(space);
  CGContextScaleCTM(context, scale, scale);
  CGContextSetInterpolationQuality(context, kCGInterpolationNone);
  return context;
}

static void check_case(struct settings* settings, CGSize window, float radius, float scale, bool proxy) {
  g_cases++;
  settings->hidpi = scale == 2.f;
  struct border border;
  memset(&border, 0, sizeof(border));
  border.radius = radius;
  border.inner_radius = radius + 1;
  border.is_proxy = proxy;

  // Mirrors border_calculate_bounds
  float offset = settings->border_width + settings->border_gap + BORDER_PADDING;
  CGRect frame = { CGPointZero, { window.width + 2.f * offset,
                                  window.height + 2.f * offset } };
  border.drawing_bounds = (CGRect){ { offset, offset }, window };
  border.focused = true;
  if (settings->position == POSITION_AUTO) border.inset_edges = INSET_LEFT | INSET_TOP;
  if (settings->position == POSITION_INSIDE) border.inset_edges = INSET_ALL;

  CGRect pieces[BORDER_MAX_PIECES];
  int count = border_layout_pieces(&border, frame, settings, pieces);

  CGContextRef full = bitmap_create(frame.size.width, frame.size.height, scale);
  border_draw_piece(&border, full, frame, frame, settings);

  size_t fw = CGBitmapContextGetWidth(full);
  size_t fh = CGBitmapContextGetHeight(full);
  const uint32_t* full_pixels = CGBitmapContextGetData(full);
  uint8_t* covered = calloc(fw * fh, 1);
  char desc[256];
  snprintf(desc, sizeof(desc),
           "style=%c order=%d color=%d width=%.2f gap=%.2f radius=%.0f "
           "window=%.0fx%.0f scale=%.0f proxy=%d bg=%d",
           settings->border_style, settings->border_order,
           settings->active_window.stype, settings->border_width, settings->border_gap, radius,
           window.width, window.height, scale, proxy,
           settings->show_background);

  bool failed = false;
  if (count != 1 && count != 4) {
    printf("FAIL [%s]: unexpected piece count %d\n", desc, count);
    failed = true;
  }
  bool integral = frame.size.width == floorf(frame.size.width)
                  && frame.size.height == floorf(frame.size.height);
  if ((proxy || settings->show_background || !integral) && count != 1) {
    printf("FAIL [%s]: expected a single full window\n", desc);
    failed = true;
  }

  // In the gap cases all four sides are opaque. Check the intended edge
  // profile independently of the strip versus full-frame comparison.
  if (settings->border_gap > 0.f && settings->position == POSITION_OUTSIDE) {
    size_t first = BORDER_PADDING * scale;
    size_t last = first + settings->border_width * scale;
    for (size_t x = first; x < (size_t)(offset * scale); ++x) {
      unsigned alpha = full_pixels[(fh / 2) * fw + x] >> 24;
      if ((x < last && alpha < 250) || (x >= last && alpha != 0)) {
        printf("FAIL [%s]: left edge alpha at %zu = %u\n", desc, x, alpha);
        failed = true;
        break;
      }
    }
  }

  for (int i = 0; i < count && !failed; i++) {
    CGRect piece = pieces[i];
    if (piece.origin.x != floorf(piece.origin.x)
        || piece.origin.y != floorf(piece.origin.y)) {
      printf("FAIL [%s]: piece %d not on whole points\n", desc, i);
      failed = true;
      break;
    }
    CGContextRef context = bitmap_create(piece.size.width,
                                         piece.size.height,
                                         scale             );
    border_draw_piece(&border, context, frame, piece, settings);

    size_t pw = CGBitmapContextGetWidth(context);
    size_t ph = CGBitmapContextGetHeight(context);
    const uint32_t* pixels = CGBitmapContextGetData(context);
    size_t ox = (size_t)(piece.origin.x * scale);
    size_t oy = (size_t)(piece.origin.y * scale);
    for (size_t y = 0; y < ph && !failed; y++) {
      for (size_t x = 0; x < pw; x++) {
        size_t gx = ox + x, gy = oy + y;
        if (gx >= fw || gy >= fh) continue;
        if (covered[gy * fw + gx]) {
          printf("FAIL [%s]: piece %d overlaps at %zu,%zu\n", desc, i, gx, gy);
          failed = true;
          break;
        }
        covered[gy * fw + gx] = 1;
        uint32_t expected = full_pixels[gy * fw + gx];
        uint32_t actual = pixels[y * pw + x];
        int diff = channel_diff(expected, actual);
        if (diff > g_max_diff) g_max_diff = diff;
        if (diff > CHANNEL_TOLERANCE) {
          printf("FAIL [%s]: piece %d pixel %zu,%zu is %08x, expected %08x\n",
                 desc, i, gx, gy, actual, expected);
          failed = true;
          break;
        }
      }
    }
    CGContextRelease(context);
  }

  for (size_t y = 0; y < fh && !failed; y++) {
    for (size_t x = 0; x < fw; x++) {
      if (!covered[y * fw + x] && full_pixels[y * fw + x] != 0) {
        printf("FAIL [%s]: drawn pixel %zu,%zu (%08x) is not covered\n",
               desc, x, y, full_pixels[y * fw + x]);
        failed = true;
        break;
      }
    }
  }

  drawing_nine_slice_release(&border.nine_slice);
  free(covered);
  CGContextRelease(full);
  if (failed) g_failures++;
}

static void check_native_square_corner(void) {
  struct settings settings = {0};
  settings.active_window = (struct color_style){ .stype = COLOR_STYLE_SOLID,
    .colors = { 0xff00ff00, 0xff00ff00, 0xff00ff00, 0xff00ff00 } };
  settings.border_style = BORDER_STYLE_ROUND;
  settings.border_order = BORDER_ORDER_BELOW;
  settings.border_width = 8.f;

  uint32_t corner[2];
  for (int i = 0; i < 2; ++i) {
    struct border border = {0};
    border.radius = i ? 9.f : 0.f;
    border.inner_radius = border.radius + 1.f;
    border.focused = true;
    border.drawing_bounds = CGRectMake(16, 16, 100, 80);
    CGRect frame = CGRectMake(0, 0, 132, 112);
    CGContextRef context = bitmap_create(frame.size.width, frame.size.height, 1.f);
    border_draw_piece(&border, context, frame, frame, &settings);
    const uint32_t* pixels = CGBitmapContextGetData(context);
    corner[i] = pixels[12 * 132 + 12];
    drawing_nine_slice_release(&border.nine_slice);
    CGContextRelease(context);
  }

  ++g_cases;
  if ((corner[0] >> 24) < 240 || (corner[1] >> 24) > 10) {
    printf("FAIL [native square corner]: square=%08x rounded=%08x\n", corner[0], corner[1]);
    ++g_failures;
  }
}

// Comparing full frames with strips alone cannot detect an incorrect common
// color. Sample the corner fill against the same gradient on a blank surface.
static void check_corner_gradient(int direction, int scale, bool translucent, bool glow) {
  struct settings settings = { .border_width = 4, .border_style = BORDER_STYLE_ROUND_UNIFORM,
    .active_window = { .stype = COLOR_STYLE_GRADIENT, .glow = glow,
      .gradient = { direction, translucent ? 0x80ff0000 : 0xffff0000, 0xff0000ff } } };
  struct border border = { .focused = true, .radius = 24, .inner_radius = 25,
                           .drawing_bounds = CGRectMake(12, 12, 200, 200) };
  CGRect frame = CGRectMake(0, 0, 224, 224);
  CGContextRef actual = bitmap_create(224, 224, scale);
  CGContextRef expected = bitmap_create(224, 224, scale);
  border_draw_piece(&border, actual, frame, frame, &settings);
  CGPoint points[2];
  CGGradientRef gradient = drawing_create_gradient(&settings.active_window.gradient,
      CGAffineTransformMakeScale(224, 224), points);
  CGContextDrawLinearGradient(expected, gradient, points[0], points[1], 0);
  CGContextFlush(expected);
  const uint32_t *a = CGBitmapContextGetData(actual), *e = CGBitmapContextGetData(expected);
  int worst = 0;
  for (int i = 0; i < 4; ++i) {
    int x = (i & 1) ? 224 * scale - 1 - 18 * scale : 18 * scale;
    int y = (i & 2) ? 224 * scale - 1 - 18 * scale : 18 * scale;
    size_t index = y * 224 * scale + x;
    int diff = channel_diff(a[index], e[index]);
    if (diff > worst) worst = diff;
  }
  ++g_cases;
  if (worst > CHANNEL_TOLERANCE) {
    ++g_failures;
    printf("FAIL corner gradient direction=%d scale=%d translucent=%d glow=%d diff=%d\n",
           direction, scale, translucent, glow, worst);
  }
  CGGradientRelease(gradient);
  CGContextRelease(actual);
  CGContextRelease(expected);
}

static void check_placement(unsigned edges, int scale, float gap, char style) {
  struct settings settings = { .border_style = style, .border_width = 6, .border_gap = gap,
    .position = edges == INSET_ALL ? POSITION_INSIDE : POSITION_AUTO, .border_order = BORDER_ORDER_BELOW, .show_background = true,
    .background = { .stype = COLOR_STYLE_SOLID, .color = 0xffff0000 },
    .active_window = { .stype = COLOR_STYLE_SOLID, .colors = { ~0u, ~0u, ~0u, ~0u } } };
  settings.active_window.glow = edges == 15 && gap > 0;
  int offset = 14 + gap, n = 160 + 2 * offset;
  struct border border = { .focused = true, .radius = 16, .inner_radius = 17,
    .inset_edges = edges,
    .drawing_bounds = CGRectMake(offset, offset, 160, 160) };
  CGRect frame = CGRectMake(0, 0, n, n);
  CGContextRef full = bitmap_create(n, n, scale);
  border_draw_piece(&border, full, frame, frame, &settings);
  const uint32_t* pixels = CGBitmapContextGetData(full);
  int size = n * scale;
  int failures = 0;
  for (unsigned side = 1; side <= INSET_BOTTOM; side <<= 1) {
    int start = ((edges & side) ? offset + gap : offset - gap - 6) * scale;
    for (int i = 0; i < size/2; ++i) {
      int coord = side == INSET_RIGHT || side == INSET_BOTTOM ? size-1-i : i;
      int index = side <= INSET_RIGHT ? size/2 * size + coord : coord * size + size/2;
      bool stroke = i >= start && i < start + 6 * scale;
      if (pixels[index] >> 24 != (stroke ? 255 : 0)) ++failures;
    }
  }
  ++g_cases;
  if (failures) {
    ++g_failures;
    printf("FAIL placement edges=%u scale=%d gap=%g style=%c bad=%d\n", edges, scale, gap, style, failures);
  }
  CGContextRelease(full);
}

int main(void) {
  for (int scale = 1; scale <= 2; ++scale) {
    for (int i = 0; i < 2; ++i) {
      int direction = i ? TL_TO_BR : TR_TO_BL;
      check_corner_gradient(direction, scale, false, false);
      check_corner_gradient(direction, scale, true, false);
      check_corner_gradient(direction, scale, false, true);
    }
    for (unsigned edges = 1; edges <= 15; ++edges) {
      check_placement(edges, scale, 0, BORDER_STYLE_SQUARE);
      check_placement(edges, scale, 3, BORDER_STYLE_ROUND);
      check_placement(edges, scale, 3, BORDER_STYLE_ROUND_UNIFORM);
    }
  }
  check_native_square_corner();
  struct color_style colors[] = {
    { .stype = COLOR_STYLE_SOLID, .colors = { 0xff76f78e, 0xff76f78e, 0xff76f78e, 0xff76f78e } },
    { .stype = COLOR_STYLE_SOLID, .glow = true, .colors = { 0xff7aa2f7, 0xff7aa2f7, 0xff7aa2f7, 0xff7aa2f7 } },
    { .stype = COLOR_STYLE_GRADIENT,
      .gradient = { TL_TO_BR, 0xffff0000, 0xff0000ff } },
    { .stype = COLOR_STYLE_GRADIENT,
      .gradient = { TR_TO_BL, 0x8000ff00, 0xffff00ff } },
  };
  char styles[] = { BORDER_STYLE_ROUND,
                    BORDER_STYLE_ROUND_UNIFORM,
                    BORDER_STYLE_SQUARE         };
  int orders[] = { BORDER_ORDER_ABOVE, BORDER_ORDER_BELOW };
  float widths[] = { 1.f, 2.5f, 5.f, 8.f, 13.3f, 60.f };
  float radii[] = { 0.f, 9.f, 16.f, 26.f };
  CGSize windows[] = { { 800, 600 }, { 1728, 1117 }, { 301, 77 },
                       { 120, 90 }, { 40, 40 } };
  float scales[] = { 1.f, 2.f };

  for (int c = 0; c < sizeof(colors) / sizeof(*colors); c++)
  for (int s = 0; s < sizeof(styles); s++)
  for (int o = 0; o < sizeof(orders) / sizeof(*orders); o++)
  for (int w = 0; w < sizeof(widths) / sizeof(*widths); w++)
  for (int r = 0; r < sizeof(radii) / sizeof(*radii); r++)
  for (int win = 0; win < sizeof(windows) / sizeof(*windows); win++)
  for (int sc = 0; sc < sizeof(scales) / sizeof(*scales); sc++) {
    struct settings settings = { 0 };
    settings.active_window = colors[c];
    settings.inactive_window = colors[c];
    settings.border_style = styles[s];
    settings.border_order = orders[o];
    settings.border_width = widths[w];
    check_case(&settings, windows[win], radii[r], scales[sc], false);
  }

  struct settings special = { .border_style = BORDER_STYLE_ROUND, .border_width = 8,
                              .border_order = BORDER_ORDER_ABOVE };
  special.active_window = (struct color_style){ .stype = COLOR_STYLE_SOLID,
    .colors = { 0xffaa2233, 0xff00aabb, 0xffaabbcc, 0xff555588 } };
  check_case(&special, (CGSize){ 480, 320 }, 16, 2, false);
  special.active_window = colors[2];
  special.active_window.glow = true;
  check_case(&special, (CGSize){ 480, 320 }, 16, 2, false);

  // Exercise cached and uncached paths, square outlines, glow, and
  // backgrounds with both integral and fractional outward spacing.
  struct color_style spaced_colors[] = { colors[0], colors[1], colors[2], special.active_window,
    { .stype = COLOR_STYLE_SOLID, .colors = { 0xffaa2233, 0xff00aabb, 0xffaabbcc, 0xff555588 } } };
  for (int c = 0; c < sizeof(spaced_colors) / sizeof(*spaced_colors); ++c)
  for (int s = 0; s < sizeof(styles) / sizeof(*styles); ++s)
  for (int sc = 0; sc < 2; ++sc) {
    struct settings spaced = { .border_style = styles[s], .border_width = 6.f,
                               .border_gap = 3.f, .border_order = BORDER_ORDER_ABOVE,
                               .active_window = spaced_colors[c] };
    check_case(&spaced, (CGSize){ 240, 130 }, 16.f, scales[sc], false);
    spaced.position = POSITION_AUTO;
    check_case(&spaced, (CGSize){ 240, 130 }, 16.f, scales[sc], false);
    spaced.position = POSITION_INSIDE;
    spaced.border_order = BORDER_ORDER_BELOW;
    check_case(&spaced, (CGSize){ 240, 130 }, 16.f, scales[sc], false);
    spaced.border_gap = 0.f;
    check_case(&spaced, (CGSize){ 240, 130 }, 16.f, scales[sc], false);
    spaced.border_gap = 3.f;
    spaced.border_order = BORDER_ORDER_ABOVE;
    spaced.position = POSITION_OUTSIDE;
    spaced.border_width = 60.f;
    check_case(&spaced, (CGSize){ 240, 130 }, 0.f, scales[sc], false);
    spaced.border_width = 4.f;
    spaced.border_gap = 2.5f;
    spaced.border_order = BORDER_ORDER_BELOW;
    spaced.show_background = true;
    spaced.background = colors[0];
    check_case(&spaced, (CGSize){ 240, 130 }, 9.f, scales[sc], false);
  }

  // Configurations that have to stay a single full window
  struct settings settings = { 0 };
  settings.active_window = colors[0];
  settings.border_style = BORDER_STYLE_ROUND;
  settings.border_order = BORDER_ORDER_BELOW;
  settings.border_width = 5.f;
  check_case(&settings, (CGSize){ 800, 600 }, 9.f, 2.f, true);
  settings.show_background = true;
  settings.background = (struct color_style){ .stype = COLOR_STYLE_SOLID,
                                              .colors = { 0x40ffffff, 0x40ffffff, 0x40ffffff, 0x40ffffff }         };
  check_case(&settings, (CGSize){ 800, 600 }, 9.f, 2.f, false);

  printf("%d/%d cases passed (max channel difference: %d/255)\n",
         g_cases - g_failures,
         g_cases,
         g_max_diff           );
  return g_failures ? 1 : 0;
}
