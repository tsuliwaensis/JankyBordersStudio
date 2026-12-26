// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders PR #203 / PR #210 by upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/events.h"
#include "../src/mach.h"
#include "../src/parse.c"

static unsigned long test_hash_str(void* key) {
  unsigned long hash = 5381;
  char c;
  while ((c = *((char*)key++))) {
    hash = ((hash << 5) + hash) + c;
  }
  return hash;
}

static int test_cmp_str(void* a, void* b) {
  return strcmp((char*)a, (char*)b) == 0;
}

struct spawn_probe_state {
  uint32_t expected_wid;
  bool seen;
  size_t seen_len;
  uint32_t seen_wid;
};

static void test_spawn_event_cb(uint32_t event, void* data, size_t len, void* context) {
  struct spawn_probe_state* state = context;
  if (!state || event != EVENT_WINDOW_CREATE || !data || len < sizeof(struct window_spawn_data)) {
    return;
  }
  struct window_spawn_data spawn_data;
  memcpy(&spawn_data, data, sizeof(spawn_data));
  if (spawn_data.wid == state->expected_wid) {
    state->seen = true;
    state->seen_len = len;
    state->seen_wid = spawn_data.wid;
  }
}

static void test_drain_event_cb(CFMachPortRef port, void* message, CFIndex size, void* context) {
  int cid = SLSMainConnectionID();
  CGEventRef event = SLEventCreateNextEvent(cid);
  while (event) {
    CFRelease(event);
    event = SLEventCreateNextEvent(cid);
  }
}

static void assert_close(float actual, float expected) {
  assert(fabsf(actual - expected) < 0.0001f);
}

static void test_window_corner_radius(void) {
  assert(window_corner_radius(NULL) == 9);
  CFArrayRef empty = CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);
  assert(window_corner_radius(empty) == 9);
  CFRelease(empty);

  int32_t radii[] = {0, 16, -1, INT32_MAX};
  int32_t expected[] = {0, 16, 9, 9};
  for (size_t i = 0; i < sizeof(radii) / sizeof(*radii); ++i) {
    CFNumberRef value = CFNumberCreate(NULL, kCFNumberSInt32Type, &radii[i]);
    const void* values[] = {value};
    CFArrayRef array = CFArrayCreate(NULL, values, 1, &kCFTypeArrayCallBacks);
    assert(window_corner_radius(array) == expected[i]);
    CFRelease(array);
    CFRelease(value);
  }

  const void* invalid[] = {CFSTR("not a number")};
  CFArrayRef array = CFArrayCreate(NULL, invalid, 1, &kCFTypeArrayCallBacks);
  assert(window_corner_radius(array) == 9);
  CFRelease(array);
}

static void test_table_growth_and_reuse(void) {
  struct table table;
  table_init(&table, 64, test_hash_str, test_cmp_str);
  char key[32];
  int values[110];
  for (int i = 0; i < 110; ++i) {
    snprintf(key, sizeof(key), "window-%d", i);
    _table_add(&table, key, strlen(key) + 1, &values[i]);
  }
  assert(table.count == 110 && table.capacity == 256);
  for (int i = 0; i < 110; ++i) {
    snprintf(key, sizeof(key), "window-%d", i);
    assert(table_find(&table, key) == &values[i]);
    if (i % 2 == 0) table_remove(&table, key);
  }
  assert(table.count == 55);
  struct bucket** buckets = table.buckets;
  table_clear(&table);
  assert(table.count == 0 && table.buckets == buckets);
  for (int i = 0; i < table.capacity; ++i) assert(!table.buckets[i]);
  _table_add(&table, key, strlen(key) + 1, values);
  assert(table_find(&table, key) == values);
  table_free(&table);
}

static void test_number_arrays(void) {
  int32_t values[17];
  for (int i = 0; i < 17; ++i) values[i] = 100 + i;
  const int counts[] = {0, 1, 4, 16, 17};
  for (size_t i = 0; i < sizeof(counts) / sizeof(counts[0]); ++i) {
    CFArrayRef array = cfarray_of_cfnumbers(values, sizeof(*values), counts[i], kCFNumberSInt32Type);
    assert(array && CFArrayGetCount(array) == counts[i]);
    for (int j = 0; j < counts[i]; ++j) {
      int32_t value = 0;
      assert(CFNumberGetValue(CFArrayGetValueAtIndex(array, j), kCFNumberSInt32Type, &value));
      assert(value == values[j]);
    }
    CFRelease(array);
  }
}

static void test_mach_payload(void) {
  char payload[] = "width=5";
  struct mach_message message = {
    .header = { .msgh_size = sizeof(message), .msgh_bits = MACH_MSGH_BITS_COMPLEX },
    .msgh_descriptor_count = 1,
    .descriptor = { .type = MACH_MSG_OOL_DESCRIPTOR, .address = payload, .size = sizeof(payload) }
  };
  assert(mach_message_has_payload(&message, sizeof(message)));
  assert(!mach_message_has_payload(&message, sizeof(message.header)));
  assert(!mach_message_has_payload(&message, sizeof(message) - 1));
  message.header.msgh_size = sizeof(message.header);
  assert(!mach_message_has_payload(&message, sizeof(message)));
  message.header.msgh_size = sizeof(message);
  message.header.msgh_bits = 0;
  assert(!mach_message_has_payload(&message, sizeof(message)));
  message.header.msgh_bits = MACH_MSGH_BITS_COMPLEX;
  message.msgh_descriptor_count = 0;
  assert(!mach_message_has_payload(&message, sizeof(message)));
  message.msgh_descriptor_count = 2;
  assert(!mach_message_has_payload(&message, sizeof(message)));
  message.msgh_descriptor_count = 1;
  message.descriptor.type = MACH_MSG_PORT_DESCRIPTOR;
  assert(!mach_message_has_payload(&message, sizeof(message)));
  message.descriptor.type = MACH_MSG_OOL_DESCRIPTOR;
  message.descriptor.size = 0;
  assert(!mach_message_has_payload(&message, sizeof(message)));
  message.descriptor.size = sizeof(payload);
  message.descriptor.address = NULL;
  assert(!mach_message_has_payload(&message, sizeof(message)));
}

static void test_gap(void) {
  struct settings defaults = {0}, settings = defaults;
  char* positive = "gap=3.25";
  assert(parse_settings(&settings, 1, &positive) == BORDER_UPDATE_MASK_ALL);
  assert_close(settings.border_gap, 3.25f);
  assert(settings_delta(&defaults, &settings, false) == BORDER_UPDATE_MASK_ALL);
  char* invalid[] = { "gap=", "gap=NaN", "gap=inf", "gap=5pt", "gap=1e100" };
  assert(!parse_settings(&settings, 5, invalid));
  assert_close(settings.border_gap, 3.25f);

  struct pinned_settings pin = {0};
  parse_pinned_field(&pin, "gap=0");
  assert_close(resolve_pin(&settings, &pin).border_gap, 0.f);
  parse_pinned_field(&pin, "gap=2.5");
  char* negative = "gap=-2";
  assert(parse_settings(&settings, 1, &negative) == BORDER_UPDATE_MASK_ALL);
  assert_close(settings.border_gap, 0.f);
  assert_close(resolve_pin(&settings, &pin).border_gap, 2.5f);
  assert(!settings_delta(&defaults, &settings, false));
}

static void test_commands(void) {
  struct settings settings = { .border_width = 7, .border_style = BORDER_STYLE_SQUARE };
  char* malformed[] = { "width=5pt", "width=nan", "width=-2", "width=0", "style=bogus",
    "order=apple", "fade_duration=200ms", "apply-to=0", "apply-to=oops", "apply-to=-1",
    "apply-to=4294967296", "reset-override=1x", "owner-pid=200", "owner-pid=0",
    "active_color=0x123456789", "inactive_color=0x1,0x2,0x3,0x4,", "position=center" };
  for (size_t i = 0; i < sizeof(malformed)/sizeof(*malformed); ++i) {
    char* args[] = { "blacklist=Test", "width=11", malformed[i] };
    assert(!parse_settings(&settings, 3, args));
    assert(!filter_revision && !g_blacklist.count && settings.border_width == 7);
    assert(!parse_settings(&settings, 1, &malformed[i]));
  }
  char* invalid[] = {"apply-to=1", "reset-override=1", "owner-pid=-1", "owner-pid=0",
    "owner-pid=12abc", "owner-pid=2147483648", "active_only=on", "whitelist=A"};
  for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
    char* args[] = {"apply-to=1", "width=5", invalid[i]};
    assert(!parse_settings(&settings, 3, args));
    assert(settings.border_width == 7 && !g_whitelist.count);
  }
  char* valid[] = {"order=a", "gap=0", "owner-pid=123", "apply-to=7"};
  assert(parse_settings(&settings, 4, valid));
  assert(settings.owner_pid == 123 && settings.apply_to == 7 && settings.border_order == BORDER_ORDER_ABOVE);
  char* pause[] = {"position=auto", "style=none"};
  assert(parse_settings(&settings, 2, pause));
  assert(settings.paused && settings.position == POSITION_AUTO && settings.border_style == BORDER_STYLE_SQUARE);
  struct pinned_settings pin = {0};
  parse_pinned_field(&pin, "style=u");
  assert(resolve_pin(&settings, &pin).paused);
  char* resume[] = {"style=s", "order=b", "position=default"};
  assert(parse_settings(&settings, 3, resume));
  assert(!settings.paused && settings.position == POSITION_OUTSIDE && settings.border_order == BORDER_ORDER_BELOW);
  assert(resolve_pin(&settings, &pin).border_style == BORDER_STYLE_ROUND_UNIFORM);
  char* inside[] = {"position=inside", "renderer=layer", "background_color=0xff123456",
                    "inactive_color=0x00000000", "gap=3"};
  assert(parse_settings(&settings, 5, inside));
  assert(settings.position == POSITION_INSIDE && settings.border_order == BORDER_ORDER_BELOW);
  assert(!settings_layer_allowed(&settings) && border_inactive_is_invisible(&settings));
  parse_pinned_field(&pin, "position=inside");
  char* outside[] = {"position=outside"};
  assert(parse_settings(&settings, 1, outside));
  assert(settings.position == POSITION_OUTSIDE && settings.border_gap == 3);
  assert(settings.show_background && !border_inactive_is_invisible(&settings));
  assert(resolve_pin(&settings, &pin).position == POSITION_INSIDE);
  parse_pinned_field(&pin, "position=default");
  assert(resolve_pin(&settings, &pin).position == POSITION_OUTSIDE);
}

static void test_space_data(void) {
  CFErrorRef error = NULL;
  const char xml[] = "<plist version=\"1.0\"><array><string>invalid</string><dict/>"
    "<dict><key>Spaces</key><array><dict/><dict><key>id64</key><integer>-1</integer></dict>"
    "<dict><key>id64</key><string>4</string></dict>"
    "<dict><key>id64</key><integer>4294967297</integer></dict></array></dict></array></plist>";
  CFDataRef data = CFDataCreate(NULL, (const UInt8*)xml, sizeof(xml)-1);
  CFPropertyListRef displays = CFPropertyListCreateWithData(NULL, data, 0, NULL, &error);
  assert(displays && !error && !copy_space_ids(NULL) && !copy_space_ids(CFSTR("bad")));
  CFArrayRef ids = copy_space_ids(displays);
  assert(ids && CFArrayGetCount(ids) == 1 && space_number(CFArrayGetValueAtIndex(ids, 0)) == 4294967297ULL);
  CFRelease(ids);
  CFRelease(displays);
  CFRelease(data);
  assert(!valid_window_frame(CGRectZero) && !valid_window_frame(CGRectNull));
  assert(!valid_window_frame(CGRectMake(NAN, 0, 100, 100)));
  assert(!valid_window_frame(CGRectMake(0, 0, INFINITY, 100)));
  CGRect screens[] = { CGRectMake(-800, -100, 800, 600), CGRectMake(0, 0, 1000, 700) };
  assert(clipped_edges(CGRectMake(-795,-100,400,300),8,screens,2) == (INSET_LEFT | INSET_TOP));
  assert(clipped_edges(CGRectMake(8,8,984,684),8,screens,2) == 0);
  assert(clipped_edges(CGRectMake(-20,50,500,300),8,screens,2) == INSET_LEFT);
  assert(clipped_edges(screens[1],8,screens,2) == 15);
}

int main(void) {
  test_gap();
  test_mach_payload();
  test_window_corner_radius();
  test_table_growth_and_reuse();
  test_number_arrays();
  table_init(&g_blacklist, 16, test_hash_str, test_cmp_str);
  table_init(&g_whitelist, 16, test_hash_str, test_cmp_str);
  test_commands();
  test_space_data();

  struct settings settings = {};
  char glow_gradient[] =
      "active_color=glow(gradient(top_left=0xffff0000,bottom_right=0xff0000ff))";
  char* glow_gradient_arguments[] = { glow_gradient };

  uint32_t mask = parse_settings(&settings, 1, glow_gradient_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_GRADIENT);
  assert(settings.active_window.glow);
  assert(settings.active_window.gradient.direction == TL_TO_BR);
  assert(settings.active_window.gradient.color1 == 0xffff0000);
  assert(settings.active_window.gradient.color2 == 0xff0000ff);

  char reverse_glow_gradient[] =
      "active_color=glow(gradient(top_right=0xff00ff00,bottom_left=0xffffffff))";
  char* reverse_glow_gradient_arguments[] = { reverse_glow_gradient };
  mask = parse_settings(&settings, 1, reverse_glow_gradient_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.glow);
  assert(settings.active_window.gradient.direction == TR_TO_BL);

  char plain_gradient[] =
      "active_color=gradient(top_left=0xff010203,bottom_right=0xff040506)";
  char* plain_gradient_arguments[] = { plain_gradient };
  mask = parse_settings(&settings, 1, plain_gradient_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_GRADIENT);
  assert(!settings.active_window.glow);
  assert(settings.active_window.gradient.direction == TL_TO_BR);

  char solid_glow[] = "active_color=glow(0xff123456)";
  char* solid_glow_arguments[] = { solid_glow };
  mask = parse_settings(&settings, 1, solid_glow_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_SOLID);
  assert(settings.active_window.glow);
  assert(settings.active_window.color == 0xff123456);
  assert(colors_are_uniform(settings.active_window.colors));

  char plain_solid[] = "active_color=0xffabcdef";
  char* plain_solid_arguments[] = { plain_solid };
  mask = parse_settings(&settings, 1, plain_solid_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_SOLID);
  assert(!settings.active_window.glow);
  assert(settings.active_window.color == 0xffabcdef);
  assert(colors_are_uniform(settings.active_window.colors));

  // Per-side colors (2-side top/bottom and 4-side clockwise, plain & glow)
  char two_sides[] = "active_color=0xffff0000,0xff0000ff";
  char* two_sides_arguments[] = { two_sides };
  mask = parse_settings(&settings, 1, two_sides_arguments);
  assert(mask == BORDER_UPDATE_MASK_ACTIVE);
  assert(settings.active_window.stype == COLOR_STYLE_SOLID);
  assert(!settings.active_window.glow);
  assert(settings.active_window.colors[BORDER_SIDE_TOP] == 0xffff0000);
  assert(settings.active_window.colors[BORDER_SIDE_BOTTOM] == 0xff0000ff);
  assert(settings.active_window.colors[BORDER_SIDE_RIGHT] == 0);
  assert(settings.active_window.colors[BORDER_SIDE_LEFT] == 0);

  char four_sides_glow[] =
      "inactive_color=glow(0xff111111,0xff222222,0xff333333,0xff444444)";
  char* four_sides_arguments[] = { four_sides_glow };
  mask = parse_settings(&settings, 1, four_sides_arguments);
  assert(mask == BORDER_UPDATE_MASK_INACTIVE);
  assert(settings.inactive_window.stype == COLOR_STYLE_SOLID);
  assert(settings.inactive_window.glow);
  assert(settings.inactive_window.colors[BORDER_SIDE_TOP] == 0xff111111);
  assert(settings.inactive_window.colors[BORDER_SIDE_RIGHT] == 0xff222222);
  assert(settings.inactive_window.colors[BORDER_SIDE_BOTTOM] == 0xff333333);
  assert(settings.inactive_window.colors[BORDER_SIDE_LEFT] == 0xff444444);

  struct color_style previous_style = settings.active_window;
  char invalid[] = "active_color=glow(0xff123456)trailing";
  char invalid_three[] = "active_color=0xff111111,0xff222222,0xff333333";
  char* invalid_arguments[] = { invalid, invalid_three };
  mask = parse_settings(&settings, 2, invalid_arguments);
  assert(mask == 0);
  assert(memcmp(&settings.active_window,
                &previous_style,
                sizeof(struct color_style)) == 0);

  // Renderer, active_only, and filter list options
  char renderer_cg[] = "renderer=cg";
  char active_only_on[] = "active_only=on";
  char blacklist_arg[] = "blacklist=Safari,kitty";
  char* extra_args[] = { renderer_cg, active_only_on, blacklist_arg };
  mask = parse_settings(&settings, 3, extra_args);
  assert(mask == BORDER_UPDATE_MASK_RECREATE_ALL);
  assert(settings.force_cg);
  assert(settings.active_only);
  assert(g_blacklist_enabled);
  assert(table_find(&g_blacklist, "Safari") != NULL);
  assert(table_find(&g_blacklist, "kitty") != NULL);

  unsigned revision = filter_revision;
  char* reordered[] = { "blacklist=kitty,Safari,kitty" };
  parse_settings(&settings, 1, reordered);
  assert(filter_revision == revision);
  struct settings global = settings;
  struct pinned_settings pin = {0};
  parse_pinned_field(&pin, "width=4");
  global.border_width = 7;
  struct settings resolved = resolve_pin(&global, &pin);
  assert(resolved.border_width == 4);
  assert(resolved.border_style == global.border_style);
  assert(!settings_delta(&global, &global, false));
  assert(settings_delta(&settings, &global, false) == BORDER_UPDATE_MASK_ALL);
  global.force_cg = !settings.force_cg;
  assert(settings_delta(&settings, &global, false) == BORDER_UPDATE_MASK_RECREATE_ALL);
  resolved = resolve_pin(&global, &pin);
  assert(resolved.border_width == 4 && resolved.force_cg == global.force_cg);

  float a, r, g, b;
  colors_mix(0xffff0000, 0xff0000ff, &a, &r, &g, &b);
  assert_close(a, 1.0f);
  assert_close(r, 0.5f);
  assert_close(g, 0.0f);
  assert_close(b, 0.5f);

  colors_mix(0x00ff0000, 0xff0000ff, &a, &r, &g, &b);
  assert_close(a, 0.5f);
  assert_close(r, 0.0f);
  assert_close(g, 0.0f);
  assert_close(b, 1.0f);

  assert(colors_lerp(0xffff0000, 0xff0000ff, 0.0f) == 0xffff0000);
  assert(colors_lerp(0xffff0000, 0xff0000ff, 1.0f) == 0xff0000ff);
  assert(colors_lerp(0xffff0000, 0xff0000ff, 0.5f) == 0xff800080);

  // Fading from transparent keeps the target rgb instead of passing through
  // the invisible black of 0x00000000
  assert(colors_lerp(0x00000000, 0xffffffff, 0.5f) == 0x80ffffff);
  assert(colors_lerp(0xffffffff, 0x00000000, 0.5f) == 0x80ffffff);
  assert(colors_lerp(0x00000000, 0x00ffffff, 0.5f) == 0);

  char fade[] = "fade_duration=200";
  char* fade_arguments[] = { fade };
  mask = parse_settings(&settings, 1, fade_arguments);
  assert(mask == BORDER_UPDATE_MASK_SETTING);
  assert_close(settings.fade_duration, 200.0f);

  char fade_zero[] = "fade_duration=0";
  char* fade_zero_arguments[] = { fade_zero };
  mask = parse_settings(&settings, 1, fade_zero_arguments);
  assert(mask == BORDER_UPDATE_MASK_SETTING);
  assert_close(settings.fade_duration, 0.0f);

  settings.fade_duration = 150.0f;
  char fade_negative[] = "fade_duration=-5";
  char fade_inf[] = "fade_duration=inf";
  char fade_nan[] = "fade_duration=nan";
  char* fade_invalid_arguments[] = { fade_negative, fade_inf, fade_nan };
  mask = parse_settings(&settings, 3, fade_invalid_arguments);
  assert(mask == 0);
  assert_close(settings.fade_duration, 150.0f);

  char apply_to_arg[] = "apply-to=4242";
  char* apply_to_args[] = { apply_to_arg };
  mask = parse_settings(&settings, 1, apply_to_args);
  assert(mask == BORDER_UPDATE_MASK_SETTING);
  assert(settings.apply_to == 4242);
  assert(!settings.reset_override);

  char reset_override_arg[] = "reset-override=9001";
  char* reset_override_args[] = { reset_override_arg };
  mask = parse_settings(&settings, 1, reset_override_args);
  assert(mask == BORDER_UPDATE_MASK_SETTING);
  assert(settings.apply_to == 9001);
  assert(settings.reset_override);

  // Layer windows are only used while inactive borders are invisible
  struct settings layer = { 0 };
  layer.inactive_window.stype = COLOR_STYLE_SOLID;
  assert(settings_layer_allowed(&layer));
  layer.inactive_window.colors[BORDER_SIDE_LEFT] = 0x44414550;
  assert(!settings_layer_allowed(&layer));
  layer.active_only = true;
  assert(settings_layer_allowed(&layer));
  layer.force_cg = true;
  assert(!settings_layer_allowed(&layer));
  layer = (struct settings){ 0 };
  layer.inactive_window.stype = COLOR_STYLE_GRADIENT;
  layer.inactive_window.gradient.color2 = 0x80ffffff;
  assert(!settings_layer_allowed(&layer));
  layer.inactive_window.gradient.color2 = 0x00ffffff;
  assert(settings_layer_allowed(&layer));
  layer.show_background = true;
  layer.border_order = BORDER_ORDER_BELOW;
  assert(!settings_layer_allowed(&layer));
  layer.border_order = BORDER_ORDER_ABOVE;
  assert(settings_layer_allowed(&layer));

  // Window suitability and focus-blocking rules for modals, About windows, sheets, and overlays
  assert(window_attributes_suitable(0, 0, 0x2, WINDOW_TAG_DOCUMENT, true));
  assert(window_attributes_suitable(0, 0, 0x2, WINDOW_TAG_DOCUMENT | WINDOW_TAG_IGNORES_CYCLE, true));
  assert(window_attributes_suitable(0, 8, 0x2, WINDOW_TAG_DOCUMENT | WINDOW_TAG_MODAL, true));
  assert(window_attributes_suitable(0, 8, 0x0, WINDOW_TAG_DOCUMENT | WINDOW_TAG_MODAL, true));
  assert(window_attributes_suitable(0, 8, 0x2, WINDOW_TAG_FLOATING | WINDOW_TAG_IGNORES_CYCLE | WINDOW_TAG_MODAL, true));
  assert(!window_attributes_suitable(0, 8, 0x0, WINDOW_TAG_DOCUMENT | WINDOW_TAG_MODAL, false));
  assert(!window_attributes_suitable(22563, 0, 0x2, WINDOW_TAG_DOCUMENT | WINDOW_TAG_ATTACHED | WINDOW_TAG_IGNORES_CYCLE, true));
  assert(!window_attributes_suitable(22587, 0, 0x2, WINDOW_TAG_FLOATING | WINDOW_TAG_ATTACHED | WINDOW_TAG_IGNORES_CYCLE, true));
  // WindowServer tags observed on an AppKit beginSheet: window and on
  // ordinary addChildWindow: and NSPopover windows on the same parent.
  const uint64_t sheet = 0x1000c2082ULL;
  assert(window_attributes_suitable(22587, 0, 0x2, sheet, true));
  assert(window_attributes_suitable(22587, 3, 0x2, sheet, true));
  // Caps Lock text-input accessory observed on macOS 27.3.
  assert(!window_attributes_suitable(22587, 3, 0x2, 0x1400c2082ULL, true));
  assert(!window_blocks_focus(22587, 3, 0x2, 0x1400c2082ULL));

  const int overlay_level = CGWindowLevelForKey(kCGOverlayWindowLevelKey);
  const uint64_t click_through = WINDOW_TAG_DOCUMENT | WINDOW_TAG_IGNORES_EVENTS;
  assert(!window_attributes_suitable(0, overlay_level, 0x2, click_through, true));
  assert(!window_attributes_suitable(0, 0, 0x2, click_through | WINDOW_TAG_PREVENTS_ACTIVATION | WINDOW_TAG_MODAL, true));
  assert(!window_blocks_focus(0, 0, 0x2, click_through | WINDOW_TAG_PREVENTS_ACTIVATION));
  assert(window_attributes_suitable(0, overlay_level, 0x2, WINDOW_TAG_DOCUMENT, true));
  assert(!window_attributes_suitable(0, 0, 0x2, sheet, true));
  assert(!window_attributes_suitable(22587, 0, 0, sheet, false));
  assert(!window_attributes_suitable(22587, 0, 0x2, sheet | WINDOW_TAG_IGNORES_EVENTS, true));
  assert(!window_attributes_suitable(22587, 0, 0x2, sheet | WINDOW_TAG_PREVENTS_ACTIVATION, true));
  assert(!window_attributes_suitable(22587, 0, 0x2, 0x1404c2081ULL, true));
  assert(!window_attributes_suitable(22587, 0, 0x2, 0x1400c2481ULL, true));
  // Same visible popover during dismissal, after AppKit detaches it.
  assert(!window_attributes_suitable(0, 0, 0x2, 0x1400c2401ULL, true));
  assert(!window_blocks_focus(0, 0, 0x2, 0x1400c2401ULL));
  assert(window_attributes_suitable(0, 0, 0x2, 0x1400c2001ULL, true));
  assert(!window_attributes_suitable(0, 3, 0x2, WINDOW_TAG_FLOATING | WINDOW_TAG_IGNORES_CYCLE, true));
  assert(!window_attributes_suitable(0, 3, 0x2, WINDOW_TAG_IGNORES_CYCLE, true));
  assert(!window_attributes_suitable(0, -2147483601, 0x2, WINDOW_TAG_FLOATING | WINDOW_TAG_IGNORES_CYCLE, true));
  assert(!window_attributes_suitable(0, -2147483624, 0x2, 0, true));
  assert(!window_attributes_suitable(0, 24, 0x2, 0, true));

  assert(!window_blocks_focus(22563, 0, 0x2, WINDOW_TAG_DOCUMENT | WINDOW_TAG_ATTACHED | WINDOW_TAG_IGNORES_CYCLE));
  assert(!window_blocks_focus(22587, 0, 0x2, WINDOW_TAG_FLOATING | WINDOW_TAG_ATTACHED | WINDOW_TAG_IGNORES_CYCLE));
  assert(!window_blocks_focus(0, 3, 0x2, WINDOW_TAG_FLOATING | WINDOW_TAG_IGNORES_CYCLE));
  assert(!window_blocks_focus(0, -2147483624, 0x2, 0));
  assert(window_blocks_focus(0, 0, 0x2, 0));

  ProcessSerialNumber test_psn;
  (void)get_focus_process_psn(&test_psn);
  (void)get_front_window(SLSMainConnectionID());
  (void)get_front_window_excluding(SLSMainConnectionID(), NULL, 0);

  // Verify 12-byte packed SkyLight spawn payload decoding
  assert(sizeof(struct window_spawn_data) == 12);
  uint8_t raw_spawn[12] = {
    0x78, 0x56, 0x34, 0x12, 0x09, 0x00, 0x00, 0x00,
    0x2a, 0x01, 0x00, 0x00
  };
  struct window_spawn_data decoded_spawn;
  memcpy(&decoded_spawn, raw_spawn, sizeof(decoded_spawn));
  assert(decoded_spawn.sid == 0x0000000912345678ULL);
  assert(decoded_spawn.wid == 0x0000012aU);

  int test_cid = SLSMainConnectionID();
  mach_port_t event_port = 0;
  if (test_cid != 0 && SLSGetEventPort(test_cid, &event_port) == kCGErrorSuccess && event_port) {
    CFArrayRef spaces = SLSCopyManagedDisplaySpaces(test_cid);
    if (spaces) {
      bool has_spaces = CFArrayGetCount(spaces) > 0;
      CFRelease(spaces);
      if (has_spaces) {
        struct spawn_probe_state probe = { 0 };
        SLSRegisterNotifyProc(test_spawn_event_cb, EVENT_WINDOW_CREATE, &probe);
        CFMachPortRef cf_mach_port = CFMachPortCreateWithPort(NULL, event_port, test_drain_event_cb, NULL, false);
        CFRunLoopSourceRef source = cf_mach_port ? CFMachPortCreateRunLoopSource(NULL, cf_mach_port, 0) : NULL;
        if (cf_mach_port && source) {
          _CFMachPortSetOptions(cf_mach_port, 0x40);
          CFRunLoopAddSource(CFRunLoopGetCurrent(), source, kCFRunLoopDefaultMode);

          CGRect rect = CGRectMake(-9999, -9999, 64, 64);
          CFTypeRef region = NULL;
          CGSNewRegionWithRect(&rect, &region);
          uint32_t probe_wid = 0;
          if (region && SLSNewWindow(test_cid, 2, -9999, -9999, region, &probe_wid) == kCGErrorSuccess && probe_wid) {
            probe.expected_wid = probe_wid;
            SLSSetWindowAlpha(test_cid, probe_wid, 0.f);
            CFTypeRef tr = SLSTransactionCreate(test_cid);
            if (tr) {
              SLSTransactionOrderWindow(tr, probe_wid, 1, 0);
              SLSTransactionCommit(tr, 1);
              CFRelease(tr);
            }
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.2, false);
            assert(probe.seen);
            assert(probe.seen_len >= sizeof(struct window_spawn_data));
            assert(probe.seen_wid == probe_wid);
            SLSReleaseWindow(test_cid, probe_wid);
          }
          if (region) CFRelease(region);
          CFRunLoopRemoveSource(CFRunLoopGetCurrent(), source, kCFRunLoopDefaultMode);
        }
        if (source) CFRelease(source);
        if (cf_mach_port) {
          CFMachPortInvalidate(cf_mach_port);
          CFRelease(cf_mach_port);
        }
      }
    }
  }

  table_free(&g_blacklist);
  table_free(&g_whitelist);
  puts("color style parsing, per-side colors, glow mixing, options and fade: ok");
  return 0;
}
