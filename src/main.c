// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#include "border.h"
#include "hashtable.h"
#include "events.h"
#include "misc/extern.h"
#include "windows.h"
#include "mach.h"
#include "parse.h"
#include "misc/connection.h"
#include "misc/ax.h"
#include "misc/yabai.h"
#include <stdio.h>
#include <dlfcn.h>

#define STUDIO_PORT_NAME CFSTR("com.rhpt.JankyBordersStudio.engine-status")
#define VERSION_OPT_LONG "--version"
#define VERSION_OPT_SHRT "-v"

#define HELP_OPT_LONG "--help"
#define HELP_OPT_SHRT "-h"

#define MAJOR 1
#define MINOR 9
#define PATCH 0

// Resolved via dlsym because of availability
CFArrayRef (* JBSLSWindowIteratorGetCornerRadii)(CFTypeRef) = NULL;

pid_t g_pid;
mach_port_t g_server_port;
struct table g_windows;
struct table g_window_pins;
struct mach_server g_mach_server;
bool g_mission_control_active = false;
struct settings g_settings = { .active_window = { .stype = COLOR_STYLE_SOLID,
                                                  .colors = { 0xffe1e3e4, 0xffe1e3e4,
                                                              0xffe1e3e4, 0xffe1e3e4 } },
                               .inactive_window = { .stype = COLOR_STYLE_SOLID,
                                                    .colors = { 0x00000000 } },
                               .background = { .stype = COLOR_STYLE_SOLID,
                                               .colors = { 0x00000000 }    },
                               .border_width = 4.f,
                               .border_style = BORDER_STYLE_ROUND,
                               .hidpi = false,
                               .force_cg = true,
                               .show_background = false,
                               .border_order = BORDER_ORDER_BELOW,
                               .ax_focus = false,
                               .active_only = false,
                               .fade_duration = 0.f                          };

static TABLE_HASH_FUNC(hash_windows) {
  return *(uint32_t *) key;
}

static TABLE_COMPARE_FUNC(cmp_windows) {
  return *(uint32_t *) key_a == *(uint32_t *) key_b;
}

static TABLE_HASH_FUNC(hash_blacklist) {
  // djb2 by Dan Bernstein
  unsigned long hash = 5381;
  char c;
  while ((c = *((char*)key++))) {
    hash = ((hash << 5) + hash) + c;
  }
  return hash;
}

static TABLE_COMPARE_FUNC(cmp_blacklist) {
  return strcmp((char*)key_a, (char*)key_b) == 0;
}

static bool apply_message(void* data, uint32_t len) {
  char* message = data;

  // The IPC payload is attacker-controlled: reject anything that is not a
  // non-empty, NUL-terminated blob so the strlen-based walks below stay in
  // bounds instead of running off the end of the received message.
  if (!message || len == 0 || message[len - 1] != '\0') return false;
  char* end = message + len;

  uint32_t wid = 0;
  bool reset = false;
  int expected_pid = 0;
  for (char* arg = message; arg < end && *arg; arg += strlen(arg) + 1) {
    if (sscanf(arg, "reset-override=%u", &wid) == 1) reset = true;
    else if (strncmp(arg, "apply-to=", 9) == 0) sscanf(arg, "apply-to=%u", &wid);
    else if (strncmp(arg, "owner-pid=", 10) == 0) sscanf(arg, "owner-pid=%d", &expected_pid);
  }
  if (wid) {
    int owner = window_owner_connection(wid);
    if (expected_pid) {
      pid_t actual = 0;
      if (!owner || SLSConnectionGetPID(owner, &actual) != kCGErrorSuccess || actual != expected_pid)
        return false;
    }
    if (reset) {
      windows_forget_pin(wid);
    } else {
      if (!owner) return false;
      struct pinned_settings* pin = calloc(1, sizeof(*pin));
      if (!pin) return false;
      pin->owner_connection = owner;
      for (char* arg = message; arg < end && *arg; arg += strlen(arg) + 1)
        parse_pinned_field(pin, arg);
      windows_forget_pin(wid);
      table_add(&g_window_pins, &wid, pin);
    }
    struct border* border = table_find(&g_windows, &wid);
    if (border) {
      windows_resolve_pin(border);
      border->needs_redraw = true;
      border_update(border, true);
    }
    windows_update_notifications(&g_windows);
    return true;
  }

  struct settings old = g_settings;
  unsigned old_filters = filter_revision;
  while (message < end && *message) {
    parse_settings(&g_settings, 1, &message);
    message += strlen(message) + 1;
  }
  uint32_t update_mask = settings_delta(&old, &g_settings, old_filters != filter_revision);
  for (int i = 0; i < g_window_pins.capacity; ++i) {
    for (struct bucket* pin = g_window_pins.buckets[i]; pin; pin = pin->next) {
      struct border* border = table_find(&g_windows, pin->key);
      if (border) windows_resolve_pin(border);
    }
  }
  if (old.ax_focus != g_settings.ax_focus) windows_determine_and_focus_active_window(&g_windows);
  if (update_mask & BORDER_UPDATE_MASK_RECREATE_ALL) {
    windows_recreate_all_borders(&g_windows);
  } else if ((update_mask & BORDER_UPDATE_MASK_ALL) == BORDER_UPDATE_MASK_ALL) {
    windows_update_all(&g_windows);
  } else if (update_mask & BORDER_UPDATE_MASK_ACTIVE) {
    windows_update_active(&g_windows);
  } else if (update_mask & BORDER_UPDATE_MASK_INACTIVE) {
    windows_update_inactive(&g_windows);
  }
  return true;
}

static void message_handler(void* data, uint32_t len) {
  apply_message(data, len);
}

static bool send_args_to_server(mach_port_t port, int argc, char** argv, bool acknowledge) {
  if (argc <= 1) return false;
  size_t message_length = 1;
  size_t argl[argc];

  for (int i = 1; i < argc; i++) {
    argl[i] = strlen(argv[i]);
    message_length += argl[i] + 1;
  }

  if (message_length > UINT32_MAX) return false;
  char* message = malloc(message_length);
  if (!message) return false;
  char* temp = message;

  for (int i = 1; i < argc; i++) {
    memcpy(temp, argv[i], argl[i]);
    temp += argl[i];
    *temp++ = '\0';
  }
  *temp++ = '\0';

  bool sent = false;
  CFMessagePortRef studio = acknowledge ? CFMessagePortCreateRemote(NULL, STUDIO_PORT_NAME) : NULL;
  if (studio) {
    CFDataRef data = CFDataCreate(NULL, (const UInt8*)message, message_length), reply = NULL;
    if (data) {
      SInt32 status = CFMessagePortSendRequest(studio, 3, data, 1, 2, kCFRunLoopDefaultMode, &reply);
      sent = status == kCFMessagePortSuccess && reply && CFDataGetLength(reply) == 1 && *CFDataGetBytePtr(reply);
      CFRelease(data);
    }
    if (reply) CFRelease(reply);
    CFRelease(studio);
  } else {
    sent = mach_send_message(port, message, (uint32_t)message_length);
  }
  free(message);
  return sent;
}

static void event_callback(CFMachPortRef port, void* message, CFIndex size, void* context) {
  int cid = SLSMainConnectionID();
  CGEventRef event = SLEventCreateNextEvent(cid);
  if (!event) return;
  do {
    CFRelease(event);
    event = SLEventCreateNextEvent(cid);
  } while (event);
}

void load_symbols() {
  // Register SkyLight's managed-window support before opening any border
  // connections. AppKit used to load this component as a dependency.
  void* management = dlopen("/System/Library/PrivateFrameworks/WindowManagement.framework/WindowManagement",
                            RTLD_LAZY | RTLD_LOCAL | RTLD_NODELETE);
  if (management) dlclose(management);
  if (__builtin_available(macOS 26.0, *)) {
    JBSLSWindowIteratorGetCornerRadii = dlsym(RTLD_DEFAULT, "SLSWindowIteratorGetCornerRadii");
  }
}

static CFDataRef engine_status(CFMessagePortRef port, SInt32 request, CFDataRef data, void* context) {
  if (request == 3) {
    CFIndex size = data ? CFDataGetLength(data) : 0;
    UInt8 applied = size > 0 && size <= UINT32_MAX && apply_message((void*)CFDataGetBytePtr(data), (uint32_t)size);
    return CFDataCreate(NULL, &applied, 1);
  }
  static bool requested_permission = false;
  if (request == 2 && !requested_permission && g_settings.ax_focus) {
    requested_permission = true;
    ax_check_trust(false);
  }
  char reply[64];
  int size = snprintf(reply, sizeof(reply), "%d %d %d", getpid(), AXIsProcessTrusted(), g_settings.ax_focus);
  return CFDataCreate(NULL, (const UInt8*)reply, size);
}

int main(int argc, char** argv) {
  if (argc > 1 && ((strcmp(argv[1], VERSION_OPT_LONG) == 0)
                   || (strcmp(argv[1], VERSION_OPT_SHRT) == 0))) {
    fprintf(stdout, "borders-v%d.%d.%d\n", MAJOR, MINOR, PATCH);
    exit(EXIT_SUCCESS);
  }

  if (argc > 1 && ((strcmp(argv[1], HELP_OPT_LONG) == 0)
                   || (strcmp(argv[1], HELP_OPT_SHRT) == 0))) {
    fprintf(stdout, "Refer to the man page for help: man borders\n");
    exit(EXIT_SUCCESS);
  }

  bool update_only = argc > 1 && strcmp(argv[1], "--update-only") == 0;
  bool start_only = argc > 1 && strcmp(argv[1], "--start-only") == 0;
  if (update_only || start_only) { ++argv; --argc; }

  table_init(&g_blacklist, 64, hash_blacklist, cmp_blacklist);
  table_init(&g_whitelist, 64, hash_blacklist, cmp_blacklist);
  g_settings.ax_focus = ax_check_trust(true);

  uint32_t update_mask = parse_settings(&g_settings, argc - 1, argv + 1);
  mach_port_t server_port = mach_get_bs_port(BS_NAME);
  if (server_port) {
    bool update = !start_only && update_mask;
    bool sent = update && send_args_to_server(server_port, argc, argv, update_only);
    mach_port_deallocate(mach_task_self(), server_port);
    if (start_only) error("A borders daemon already owns the service.\n");
    if (update) return sent ? EXIT_SUCCESS : EXIT_FAILURE;
    error("A borders instance is already running and no valid arguments"
          " where provided. To modify properties of the running instance"
          " provide them as arguments.\n");
  }

  if (update_only) error("The borders daemon is unavailable.\n");
  load_symbols();
  pid_for_task(mach_task_self(), &g_pid);
  table_init(&g_window_pins, 64, hash_windows, cmp_windows);
  table_init(&g_windows, 64, hash_windows, cmp_windows);

  g_server_port = create_connection_server_port();

  int cid = SLSMainConnectionID();
  events_register(cid);

  mach_port_t port;
  CGError err = SLSGetEventPort(cid, &port);
  if (err == kCGErrorSuccess) {
    CFMachPortRef cf_mach_port = CFMachPortCreateWithPort(NULL,
                                                          port,
                                                          event_callback,
                                                          NULL,
                                                          false          );

    _CFMachPortSetOptions(cf_mach_port, 0x40);
    CFRunLoopSourceRef source = CFMachPortCreateRunLoopSource(NULL,
                                                              cf_mach_port,
                                                              0            );

    CFRunLoopAddSource(CFRunLoopGetCurrent(), source, kCFRunLoopDefaultMode);
    CFRelease(cf_mach_port);
    CFRelease(source);
  }

  if (!mach_server_begin(&g_mach_server, message_handler))
    error("Could not acquire the borders service.\n");
  CFMessagePortRef status = CFMessagePortCreateLocal(NULL, STUDIO_PORT_NAME,
                                                    engine_status, NULL, NULL);
  if (status) CFMessagePortSetDispatchQueue(status, dispatch_get_main_queue());
  windows_add_existing_windows(&g_windows);
  if (!update_mask) execute_config_file("borders", "bordersrc");

  #ifdef _YABAI_INTEGRATION
  yabai_register_mach_port(&g_windows);
  #endif

  dispatch_source_t cleanup_timer = dispatch_source_create(
      DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
  dispatch_source_set_timer(cleanup_timer,
                            dispatch_time(DISPATCH_TIME_NOW, 60ull * NSEC_PER_SEC),
                            60ull * NSEC_PER_SEC,
                            10ull * NSEC_PER_SEC);
  dispatch_source_set_event_handler(cleanup_timer, ^{
    windows_cleanup_orphaned_borders(&g_windows);
  });
  dispatch_resume(cleanup_timer);

  signal(SIGTERM, SIG_IGN);
  dispatch_source_t sigterm_source = dispatch_source_create(
      DISPATCH_SOURCE_TYPE_SIGNAL, SIGTERM, 0, dispatch_get_main_queue());
  dispatch_source_set_event_handler(sigterm_source, ^{
    exit(EXIT_SUCCESS);
  });
  dispatch_resume(sigterm_source);

  CFRunLoopRun();
  return 0;
}
