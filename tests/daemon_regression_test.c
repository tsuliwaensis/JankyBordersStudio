// SPDX-License-Identifier: GPL-3.0-only
// Exercise the daemon's actual command path without connecting to a service.
#include <assert.h>
#include "../src/mach.h"

// Synthetic messages own no Mach rights or VM buffers. Count cleanup calls
// instead of passing their stack-backed descriptors to the kernel.
static int destroyed_messages;
static void capture_destroy(mach_msg_header_t* header) {
  assert(header);
  ++destroyed_messages;
}

#define mach_msg_destroy capture_destroy
#include "../src/mach.c"
#define main daemon_entry
#include "../src/main.c"
#undef main
#undef mach_msg_destroy

static int delivered_messages;
static MACH_HANDLER(capture_command) {
  assert(len == sizeof("width=5") && !memcmp(message, "width=5", len));
  ++delivered_messages;
}

static void check_mach_callbacks(void) {
  struct mach_server server = { .handler = capture_command };
  mach_msg_header_t header = { .msgh_size = sizeof(header) };
  CFMachPortCallBack callbacks[] = { mach_message_callback, yabai_message };
  for (size_t i = 0; i < 2; ++i) {
    void* context = i == 0 ? (void*)&server : (void*)&g_windows;
    destroyed_messages = 0;
    callbacks[i](NULL, NULL, sizeof(header), context);
    callbacks[i](NULL, &header, -1, context);
    callbacks[i](NULL, &header, sizeof(header) - 1, context);
    assert(destroyed_messages == 0);
    callbacks[i](NULL, &header, sizeof(header), context);
    assert(destroyed_messages == 1 && delivered_messages == 0);
  }

  char payload[] = "width=5";
  struct mach_message command = {
    .header = { .msgh_size = sizeof(command), .msgh_bits = MACH_MSGH_BITS_COMPLEX },
    .msgh_descriptor_count = 1,
    .descriptor = { .type = MACH_MSG_OOL_DESCRIPTOR, .address = payload, .size = sizeof(payload) }
  };
  destroyed_messages = 0;
  command.header.msgh_bits = 0;
  mach_message_callback(NULL, &command, sizeof(command), &server);
  assert(destroyed_messages == 1 && delivered_messages == 0);
  command.header.msgh_bits = MACH_MSGH_BITS_COMPLEX;
  mach_message_callback(NULL, &command, sizeof(command), &server);
  assert(destroyed_messages == 2 && delivered_messages == 1);
}

static int observed_count;
static CGError capture_ids(int cid, uint32_t* ids, int count) {
  (void)cid;
  bool observed[1538] = {0};
  for (int i = 0; i < count; ++i) {
    assert(ids[i] && ids[i] < 1538 && !observed[ids[i]]);
    observed[ids[i]] = true;
  }
  observed_count = count;
  return kCGErrorSuccess;
}

static bool focus_complete;
static uint32_t fake_front(int cid, bool* complete, const uint32_t* ignored, int count) {
  *complete = focus_complete;
  return 0;
}

#define resolve_front_window fake_front
#define SLSRequestNotificationsForWindows capture_ids
#include "../src/windows.c"

static uint64_t spaces[5];
static int moves;
static uint64_t direct_space(int cid, uint32_t wid) {
  assert(wid < 5);
  return spaces[wid];
}

static bool move_strips(int cid, const uint32_t* ids, int count, uint64_t sid) {
  assert(count == 2 && ids[0] == 2 && ids[1] == 4 && sid == spaces[0]);
  ++moves;
  for (int i = 0; i < count; ++i) spaces[ids[i]] = sid;
  return true;
}

// Model a failed managed move followed by a delayed add. A second strip
// has already joined its destination but still belongs to its old desktop.
static uint64_t extra_space[5];
static int adds, removals;
static uint64_t only_number(CFArrayRef array) {
  assert(CFArrayGetCount(array) == 1);
  return space_number(CFArrayGetValueAtIndex(array, 0));
}

static CFArrayRef copy_memberships(int cid, int selector, CFArrayRef windows) {
  uint64_t wid = only_number(windows);
  assert(selector == 7 && wid > 0 && wid <= 4);
  if (!spaces[wid]) return NULL;
  uint64_t ids[] = { spaces[wid], extra_space[wid] };
  return cfarray_of_cfnumbers(ids, sizeof(ids[0]), extra_space[wid] ? 2 : 1, kCFNumberSInt64Type);
}

static void add_membership(int cid, CFArrayRef windows, CFArrayRef target) {
  assert(only_number(windows) == 2 && only_number(target) == 42);
  if (++adds == 2) extra_space[2] = 42;
}

static void remove_membership(int cid, CFArrayRef windows, CFArrayRef old) {
  uint64_t wid = only_number(windows);
  assert((wid == 2 || wid == 4) && only_number(old) == 37);
  assert((spaces[wid] == 42 && extra_space[wid] == 37)
      || (spaces[wid] == 37 && extra_space[wid] == 42));
  spaces[wid] = 42;
  extra_space[wid] = 0;
  ++removals;
}

static void (*add_to_spaces)(int, CFArrayRef, CFArrayRef) = add_membership;
static void (*remove_from_spaces)(int, CFArrayRef, CFArrayRef) = remove_membership;
#define SLSCopySpacesForWindows copy_memberships
#define SLSAddWindowsToSpaces add_to_spaces
#define SLSRemoveWindowsFromSpaces remove_from_spaces
#define window_direct_space_id direct_space
#define windows_send_to_space move_strips
#include "../src/border.c"

static void check_recovery(void) {
  struct border border;
  border_init(&border, 1);
  border.sid = 42;
  border.num_pieces = 4;
  for (int i = 1; i <= 4; ++i) border.wids[i-1] = i;
  spaces[0] = spaces[1] = spaces[3] = 42;
  spaces[2] = spaces[4] = 37;
  schedule_space_check(&border);
  border.sticky = true;
  schedule_space_check(&border); // Supersede the queued move.
  border.sticky = false;
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.15, false);
  assert(!moves && border.ref_count == 1);
  schedule_space_check(&border);
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.45, false);
  assert(moves == 1 && border.applied_sid == 42 && border.ref_count == 1);

  spaces[2] = 0;
  assert(!overlay_on_space(1, 2, 42, true));
  spaces[2] = extra_space[2] = 42;
  assert(!overlay_on_space(1, 2, 42, true));
  assert(!adds && !removals);
  spaces[2] = extra_space[4] = 37;
  extra_space[2] = 0;
  schedule_space_check(&border);
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.8, false);
  assert(moves == 1 && adds == 2 && removals == 2);
  assert(border.applied_sid == 42 && border.ref_count == 1);
  for (int i = 1; i <= 4; ++i) assert(spaces[i] == 42 && !extra_space[i]);

  // Simulate an incomplete query, then a superseded empty query. Neither
  // may destroy the active-only border. Use a stack fixture without surfaces.
  border.num_pieces = 0;
  border.focused = true;
  border.target_wid = 1;
  g_settings.active_only = true;
  table_add(&g_windows, &border.target_wid, &border);
  windows_determine_and_focus_active_window(&g_windows);
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.35, false);
  assert(!focus_retry_pending && border.focused && g_windows.count == 1);
  focus_complete = true;
  windows_determine_and_focus_active_window(&g_windows);
  assert(focus_retry_pending);
  windows_cancel_focus_retry();
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.35, false);
  assert(border.focused && g_windows.count == 1);
  table_remove(&g_windows, &border.target_wid);
  pthread_mutex_destroy(&border.mutex);
  g_settings.active_only = false;
}

static void check_close_during_proxy(void) {
  struct border* parent = malloc(sizeof(*parent));
  struct border* proxy = malloc(sizeof(*proxy));
  assert(parent && proxy);
  border_init(parent, 0);
  border_init(proxy, parent->cid);
  assert(animation_init(&proxy->animation));
  proxy->is_proxy = true;
  proxy->animation.context = malloc(1);
  assert(proxy->animation.context);
  parent->proxy = proxy;
  parent->external_proxy_wid = 7;
  border_retain(proxy);
  border_destroy(parent);
  assert(proxy->is_destroyed && !proxy->animation.context);
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
  assert(proxy->ref_count == 1);
  border_release(proxy);
}

static void check_codec(void) {
  char* args[] = { "apply-to=oops", "width=11" };
  void* payload;
  uint32_t length;
  assert(mach_encode_arguments(2, args, &payload, &length));
  char** decoded = NULL;
  int count;
  assert(mach_decode_arguments(payload, length, &decoded, &count));
  assert(count == 2 && !strcmp(decoded[0], args[0]) && !strcmp(decoded[1], args[1]));
  free(decoded);
  assert(!mach_decode_arguments(payload, length-2, &decoded, &count));
  assert(!mach_decode_arguments(payload, MACH_MESSAGE_MAX_PAYLOAD+1, &decoded, &count));
  assert(!apply_message(payload, length) && g_settings.border_width == 4);
  free(payload);
  char suffix[] = "width=8\0\0bad";
  assert(!apply_message(suffix, sizeof(suffix)));
  char short_suffix[] = "width=8\0\0X";
  assert(!apply_message(short_suffix, sizeof(short_suffix)-1));
  char legacy[] = "width=6\0\0";
  assert(apply_message(legacy, sizeof(legacy)) && g_settings.border_width == 6);
  char valid[] = "width=7\0gap=3\0";
  assert(apply_message(valid, sizeof(valid)));
  assert(g_settings.border_width == 7 && g_settings.border_gap == 3);
}

int main(void) {
  table_init(&g_windows, 8, hash_windows, cmp_windows);
  table_init(&g_window_pins, 8, hash_windows, cmp_windows);
  check_mach_callbacks();
  check_codec();
  check_recovery();
  check_close_during_proxy();
  for (uint32_t wid = 1; wid <= 1536; ++wid) table_add(&g_windows, &wid, (void*)true);
  uint32_t duplicate = 1, extra = 1537;
  table_add(&g_window_pins, &duplicate, (void*)true);
  table_add(&g_window_pins, &extra, (void*)true);
  windows_update_notifications(&g_windows);
  assert(observed_count == 1537);
  table_free(&g_windows);
  table_free(&g_window_pins);
  puts("Command codec, atomic updates and 1537 unique notifications passed.");
}
