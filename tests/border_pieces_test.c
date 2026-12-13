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
  float offset = settings->border_width + BORDER_PADDING;
  CGRect frame = { CGPointZero, { window.width + 2.f * offset,
                                  window.height + 2.f * offset } };
  border.drawing_bounds = (CGRect){ { offset, offset }, window };
  border.focused = true;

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
           "style=%c order=%d color=%d width=%.2f radius=%.0f "
           "window=%.0fx%.0f scale=%.0f proxy=%d bg=%d",
           settings->border_style, settings->border_order,
           settings->active_window.stype, settings->border_width, radius,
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

int main(void) {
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
