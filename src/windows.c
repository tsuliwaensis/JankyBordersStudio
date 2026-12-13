// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#include "windows.h"
#include "parse.h"
#include "hashtable.h"
#include "border.h"
#include "misc/ax.h"
#include <string.h>
#include <time.h>
#include <libproc.h>

extern struct table g_window_pins;
extern pid_t g_pid;
extern struct settings g_settings;

// Loaded via dlsym in main.c
extern CFArrayRef (*JBSLSWindowIteratorGetCornerRadii)(CFTypeRef);

#define MAX_CLOSING_WINDOWS 8
#define CLOSING_WINDOW_TTL_NS (450ULL * NSEC_PER_MSEC)

struct closing_window_entry {
  uint32_t wid;
  uint64_t expire_ns;
};

static struct closing_window_entry g_closing_windows[MAX_CLOSING_WINDOWS];
static int g_closing_window_count = 0;

static void closing_windows_prune(uint64_t now) {
  int out = 0;
  for (int i = 0; i < g_closing_window_count; ++i) {
    if (g_closing_windows[i].expire_ns > now) {
      g_closing_windows[out++] = g_closing_windows[i];
    }
  }
  g_closing_window_count = out;
}

void windows_mark_closing(uint32_t wid) {
  if (!wid) return;
  uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
  uint64_t expire_ns = now + CLOSING_WINDOW_TTL_NS;
  closing_windows_prune(now);

  for (int i = 0; i < g_closing_window_count; ++i) {
    if (g_closing_windows[i].wid == wid) {
      g_closing_windows[i].expire_ns = expire_ns;
      return;
    }
  }
  if (g_closing_window_count >= MAX_CLOSING_WINDOWS) {
    memmove(g_closing_windows,
            g_closing_windows + 1,
            sizeof(struct closing_window_entry) * (MAX_CLOSING_WINDOWS - 1));
    g_closing_window_count = MAX_CLOSING_WINDOWS - 1;
  }
  g_closing_windows[g_closing_window_count++] = (struct closing_window_entry){
    .wid = wid,
    .expire_ns = expire_ns
  };
}

void windows_clear_closing(uint32_t wid) {
  if (!wid) return;
  int out = 0;
  for (int i = 0; i < g_closing_window_count; ++i) {
    if (g_closing_windows[i].wid != wid) {
      g_closing_windows[out++] = g_closing_windows[i];
    }
  }
  g_closing_window_count = out;
}

static bool windows_is_closing(uint32_t wid) {
  if (!wid || g_closing_window_count == 0) return false;
  uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
  closing_windows_prune(now);
  for (int i = 0; i < g_closing_window_count; ++i) {
    if (g_closing_windows[i].wid == wid) return true;
  }
  return false;
}

void windows_forget_pin(uint32_t wid) {
  free(table_find(&g_window_pins, &wid));
  table_remove(&g_window_pins, &wid);
}

void windows_resolve_pin(struct border* border) {
  struct pinned_settings* pin = table_find(&g_window_pins, &border->target_wid);
  if (!pin || pin->owner_connection != window_owner_connection(border->target_wid)) {
    free(border->setting_override);
    border->setting_override = NULL;
    return;
  }

  if (!border->setting_override) {
    border->setting_override = malloc(sizeof(*border->setting_override));
    if (!border->setting_override) error("Could not allocate per-window settings.\n");
  }
  *border->setting_override = resolve_pin(&g_settings, pin);
}

static bool matches_app(struct table* list, char* bundle, char* stem, char* identifier, char* executable, char* legacy) {
  return (identifier && table_find(list, identifier)) || (bundle && table_find(list, bundle))
      || (*stem && table_find(list, stem)) || (executable && table_find(list, executable))
      || (*legacy && table_find(list, legacy));
}

// Window discovery commonly visits several windows of the same app in succession.
static char* filter_bundle_identifier(const char* path) {
  static char last_path[PROC_PIDPATHINFO_MAXSIZE], key[PROC_PIDPATHINFO_MAXSIZE];
  if (strcmp(last_path, path) != 0) {
    strlcpy(last_path, path, sizeof(last_path));
    key[0] = 0;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8*)path, strlen(path), true);
    CFBundleRef bundle = url ? CFBundleCreate(NULL, url) : NULL;
    CFStringRef identifier = bundle ? CFBundleGetIdentifier(bundle) : NULL;
    if (identifier && CFStringGetCString(identifier, key + 7, sizeof(key) - 7, kCFStringEncodingUTF8))
      memcpy(key, "bundle:", 7);
    if (bundle) CFRelease(bundle);
    if (url) CFRelease(url);
  }
  return *key ? key : NULL;
}

static bool app_allowed(pid_t pid) {
  if (!g_blacklist_enabled && !g_whitelist_enabled) return true;
  char path[PROC_PIDPATHINFO_MAXSIZE] = {0}, legacy[PROC_PIDPATHINFO_MAXSIZE] = {0};
  char stem[PROC_PIDPATHINFO_MAXSIZE] = {0};
  proc_name(pid, legacy, sizeof(legacy));
  char* bundle = NULL;
  char* executable = NULL;
  char* identifier = NULL;
  if (proc_pidpath(pid, path, sizeof(path)) > 0) {
    executable = strrchr(path, '/');
    if (executable) ++executable;
    char* marker = strstr(path, ".app/Contents/");
    if (marker) {
      marker[4] = 0;
      bundle = strrchr(path, '/');
      if (bundle) {
        ++bundle;
        size_t stem_len = (size_t)(marker - bundle);
        if (stem_len > 0 && stem_len < sizeof(stem)) memcpy(stem, bundle, stem_len);
      }
      identifier = filter_bundle_identifier(path);
    }
  }
  return (!g_whitelist_enabled || matches_app(&g_whitelist, bundle, stem, identifier, executable, legacy))
      && (!g_blacklist_enabled || !matches_app(&g_blacklist, bundle, stem, identifier, executable, legacy));
}

uint32_t windows_active_window_id(int cid) {
  if (g_settings.ax_focus && AXIsProcessTrusted()) return ax_get_front_window(cid);

  uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
  closing_windows_prune(now);

  uint32_t ignored[MAX_CLOSING_WINDOWS];
  int count = g_closing_window_count;
  for (int i = 0; i < count; ++i) {
    ignored[i] = g_closing_windows[i].wid;
  }
  return get_front_window_excluding(cid, ignored, count);
}

#define MAX_PENDING_WINDOWS 64
static uint32_t g_pending_wids[MAX_PENDING_WINDOWS];
static int g_pending_wid_count = 0;

static void pending_wids_remove_raw(uint32_t wid) {
  int out = 0;
  for (int i = 0; i < g_pending_wid_count; ++i) {
    if (g_pending_wids[i] != wid) {
      g_pending_wids[out++] = g_pending_wids[i];
    }
  }
  g_pending_wid_count = out;
}

void windows_track_pending_window(struct table* windows, uint32_t wid) {
  if (!wid || table_find(windows, &wid)) return;
  int cid = SLSMainConnectionID();
  int wid_cid = 0;
  if (SLSGetWindowOwner(cid, wid, &wid_cid) != kCGErrorSuccess || !wid_cid) return;
  pid_t pid = 0;
  SLSConnectionGetPID(wid_cid, &pid);
  if (pid == g_pid || !app_allowed(pid)) return;

  for (int i = 0; i < g_pending_wid_count; ++i) {
    if (g_pending_wids[i] == wid) return;
  }
  if (g_pending_wid_count >= MAX_PENDING_WINDOWS) {
    memmove(g_pending_wids,
            g_pending_wids + 1,
            sizeof(uint32_t) * (MAX_PENDING_WINDOWS - 1));
    g_pending_wid_count = MAX_PENDING_WINDOWS - 1;
  }
  g_pending_wids[g_pending_wid_count++] = wid;
  windows_update_notifications(windows);
}

void windows_untrack_pending_window(struct table* windows, uint32_t wid) {
  if (!wid) return;
  int before = g_pending_wid_count;
  pending_wids_remove_raw(wid);
  if (g_pending_wid_count != before) {
    windows_update_notifications(windows);
  }
}

static struct border* windows_detach_first_border(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    if (bucket) {
      struct border* border = bucket->value;
      windows->buckets[i] = bucket->next;
      free(bucket);
      --windows->count;
      return border;
    }
  }

  return NULL;
}

static void windows_remove_all_except(struct table* windows, uint32_t wid) {
  bool removed_window = false;

  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket** bucket = &windows->buckets[i];
    while (*bucket) {
      struct bucket* current = *bucket;
      struct border* border = current->value;

      if (border && border->target_wid != wid) {
        *bucket = current->next;
        free(current);
        --windows->count;
        border_destroy(border);
        removed_window = true;
      } else {
        bucket = &current->next;
      }
    }
  }

  if (removed_window) windows_update_notifications(windows);
}

bool windows_window_create(struct table* windows, uint32_t wid, uint64_t sid) {
  if (windows_is_closing(wid)) return false;

  bool window_created = false;
  int cid = SLSMainConnectionID();
  int wid_cid = 0;
  SLSGetWindowOwner(cid, wid, &wid_cid);

  pid_t pid = 0;
  SLSConnectionGetPID(wid_cid, &pid);

  if (pid == g_pid || !app_allowed(pid)) return false;
  if (g_settings.active_only && wid != windows_active_window_id(cid)) return false;

  CFArrayRef target_ref = cfarray_of_cfnumbers(&wid,
                                               sizeof(uint32_t),
                                               1,
                                               kCFNumberSInt32Type);

  if (!target_ref) return false;

  CFTypeRef query = SLSWindowQueryWindows(cid, target_ref, 0x0);
  if (query) {
    CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
    if (iterator && SLSWindowIteratorGetCount(iterator) > 0) {
      if (SLSWindowIteratorAdvance(iterator)) {
        if (window_suitable(iterator)) {
          struct border* border = table_find(windows, &wid);
          if (!border) {
            border = g_settings.active_only
                     ? windows_detach_first_border(windows)
                     : NULL;
            if (border) {
              pthread_mutex_lock(&border->mutex);
              border_fade_stop(border);
              if (border->proxy) {
                border_destroy(border->proxy);
                border->proxy = NULL;
              }
              border->external_proxy_wid = 0;
              border->focused = false;
              border->needs_redraw = true;
              border->tags_applied = false;
              pthread_mutex_unlock(&border->mutex);
            } else {
              border = border_create();
            }
            table_add(windows, &wid, border);
            window_created = true;
          }

          int32_t radius = 0;

          // Determine window corner radius
          if (JBSLSWindowIteratorGetCornerRadii) {
            CFArrayRef radii_ref = JBSLSWindowIteratorGetCornerRadii(iterator);
            if (radii_ref && CFArrayGetCount(radii_ref) > 0) {
              CFNumberRef value = CFArrayGetValueAtIndex(radii_ref, 0);
              CFNumberGetValue(value, kCFNumberSInt32Type, &radius);
            }
            if (radii_ref) CFRelease(radii_ref);
          }
          radius = radius > 0 ? radius : 9;

          border->radius = radius;
          border->inner_radius = radius + 1;
          border->target_wid = wid;
          windows_resolve_pin(border);
          border->sid = sid;
          if (g_settings.active_only) border->focused = true;
          border_invalidate_props(border);
          border_update(border, false);
          pending_wids_remove_raw(wid);
          windows_update_notifications(windows);
        }
      }
    }
    if (iterator) CFRelease(iterator);
    CFRelease(query);
  }
  CFRelease(target_ref);

  return window_created;
}

static void windows_remove_all(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        border_destroy(border);
      }
      bucket = bucket->next;
    }
  }
  table_clear(windows);
  windows_update_notifications(windows);
}

void windows_recreate_all_borders(struct table* windows) {
  windows_remove_all(windows);
  windows_add_existing_windows(windows);
}

void windows_update_all(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border) {
          border_invalidate_props(border);
          border->needs_redraw = true;
          border_update(border, true);
        }
      }
      bucket = bucket->next;
    }
  }
}

void windows_update_active(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border && border->focused) {
          border->needs_redraw = true;
          border_update(border, true);
        }
      }
      bucket = bucket->next;
    }
  }
}

void windows_update_inactive(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border && !border->focused) {
          border->needs_redraw = true;
          border_update(border, true);
        }
      }
      bucket = bucket->next;
    }
  }
}

void windows_hide_all(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) border_hide(bucket->value);
      bucket = bucket->next;
    }
  }
}

void windows_window_update(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) border_update(border, true);
}

void windows_window_refresh(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) {
    border_invalidate_props(border);
    border_update(border, true);
  }
}

static bool windows_window_focus(struct table* windows, uint32_t wid) {
  bool found_window = false;
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border->focused && border->target_wid != wid) {
          if (g_settings.active_only) {
            border->focused = false;
          } else {
            border_invalidate_props(border);
            border_set_focused(border, false);
          }
        }

        if (border->target_wid == wid) {
          found_window = true;
          if (!border->focused) {
            border_invalidate_props(border);
            border_set_focused(border, true);
          } else if (!border->num_pieces || border->too_small || border->is_hidden) {
            border_invalidate_props(border);
            border_update(border, true);
          }
        }
      }
      bucket = bucket->next;
    }
  }

  return found_window;
}

void windows_window_move(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) border_move(border);
}

void windows_window_hide(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) border_hide(border);
}

void windows_window_unhide(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) border_unhide(border);
}

bool windows_window_destroy(struct table* windows, uint32_t wid, uint64_t sid) {
  struct border* border = table_find(windows, &wid);
  if (border && (border->sid == sid || border->sticky || sid == 0)) {
    table_remove(windows, &wid);
    border_destroy(border);
    windows_update_notifications(windows);
    return true;
  }
  return false;
}

void windows_update_notifications(struct table* windows) {
  int window_count = 0;
  uint32_t window_list[1024] = {};

  for (int i = 0; i < windows->capacity && window_count < 1024; ++i) {
    struct bucket *bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        if (window_count >= 1024) break;
        uint32_t wid = *(uint32_t *) bucket->key;
        window_list[window_count++] = wid;
      }
      bucket = bucket->next;
    }
  }

  for (int i = 0; i < g_window_pins.capacity && window_count < 1024; ++i) {
    for (struct bucket* pin = g_window_pins.buckets[i]; pin && window_count < 1024; pin = pin->next) {
      if (!table_find(windows, pin->key)) window_list[window_count++] = *(uint32_t*)pin->key;
    }
  }
  int kept = 0;
  for (int i = 0; i < g_pending_wid_count; ++i) {
    uint32_t wid = g_pending_wids[i];
    if (window_is_valid(wid) && !table_find(windows, &wid)) {
      g_pending_wids[kept++] = wid;
      if (window_count < 1024) {
        window_list[window_count++] = wid;
      }
    }
  }
  g_pending_wid_count = kept;

  int cid = SLSMainConnectionID();
  SLSRequestNotificationsForWindows(cid, window_list, window_count);
}

void windows_determine_and_focus_active_window(struct table* windows) {
  int cid = SLSMainConnectionID();
  uint32_t front_wid = windows_active_window_id(cid);

  debug("Front window: %d\n", front_wid);
  if (!windows_window_focus(windows, front_wid)) {
    debug("Taking slow window focus path: %d\n", front_wid);
    if (front_wid && windows_window_create(windows,
                                           front_wid,
                                           window_space_id(cid, front_wid))) {
      windows_window_focus(windows, front_wid);
    }
  }
  if (g_settings.active_only) windows_remove_all_except(windows, front_wid);
}

void windows_draw_borders_on_current_spaces(struct table* windows) {
  debug("Space Change: Consistency check\n");
  int cid = SLSMainConnectionID();

  if (g_settings.active_only) {
    windows_determine_and_focus_active_window(windows);
    return;
  }

  CFArrayRef displays = SLSCopyManagedDisplays(cid);
  if (!displays) return;
  CFIndex space_count = CFArrayGetCount(displays);
  if (space_count <= 0) {
    CFRelease(displays);
    return;
  }
  uint64_t* space_list = calloc((size_t)space_count, sizeof(uint64_t));
  if (!space_list) {
    CFRelease(displays);
    return;
  }

  for (CFIndex i = 0; i < space_count; i++) {
    space_list[i] = SLSManagedDisplayGetCurrentSpace(cid,
                                          CFArrayGetValueAtIndex(displays, i));
  }

  CFRelease(displays);

  CFArrayRef space_list_ref = cfarray_of_cfnumbers(space_list,
                                                   sizeof(uint64_t),
                                                   space_count,
                                                   kCFNumberSInt64Type);
  free(space_list);
  if (!space_list_ref) return;

  uint64_t set_tags = 0;
  uint64_t clear_tags = 0;
  CFArrayRef window_list = SLSCopyWindowsWithOptionsAndTags(cid,
                                                            0,
                                                            space_list_ref,
                                                            0x2,
                                                            &set_tags,
                                                            &clear_tags    );

  if (window_list) {
    CFTypeRef query = SLSWindowQueryWindows(cid, window_list, 0x0);
    if (query) {
      CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
      if (iterator) {
        while (SLSWindowIteratorAdvance(iterator)) {
          if (window_suitable(iterator)) {
            uint32_t wid = SLSWindowIteratorGetWindowID(iterator);
            struct border* border = table_find(windows, &wid);
            if (border) {
              border_invalidate_props(border);
              border_update(border, true);
            } else {
              debug("Creating Missing Window: %d\n", wid);
              windows_window_create(windows, wid, window_space_id(cid, wid));
            }
          }
        }
        CFRelease(iterator);
      }
      CFRelease(query);
    }
    CFRelease(window_list);
  }
  CFRelease(space_list_ref);
}

void windows_cleanup_orphaned_borders(struct table* windows) {
  bool removed = false;
  for (int i = 0; i < g_window_pins.capacity; ++i) {
    struct bucket* pin = g_window_pins.buckets[i];
    while (pin) {
      uint32_t wid = *(uint32_t*)pin->key;
      int owner = ((struct pinned_settings*)pin->value)->owner_connection;
      pin = pin->next;
      if (window_owner_connection(wid) != owner) {
        windows_forget_pin(wid);
        removed = true;
      }
    }
  }
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct bucket* next = bucket->next;
      if (bucket->value) {
        struct border* border = bucket->value;
        if (!window_is_valid(border->target_wid)) {
          debug("Cleaning up orphaned border for window: %d\n",
                border->target_wid);
          table_remove(windows, &border->target_wid);
          border_destroy(border);
          removed = true;
        }
      }
      bucket = next;
    }
  }
  int kept = 0;
  for (int i = 0; i < g_pending_wid_count; ++i) {
    if (window_is_valid(g_pending_wids[i])) {
      g_pending_wids[kept++] = g_pending_wids[i];
    } else {
      removed = true;
    }
  }
  g_pending_wid_count = kept;
  if (removed) windows_update_notifications(windows);
}

void windows_add_existing_windows(struct table* windows) {
  int cid = SLSMainConnectionID();

  if (g_settings.active_only) {
    windows_determine_and_focus_active_window(windows);
    return;
  }

  uint64_t* space_list = NULL;
  CFIndex space_count = 0;

  CFArrayRef display_spaces_ref = SLSCopyManagedDisplaySpaces(cid);
  if (display_spaces_ref) {
    CFIndex display_spaces_count = CFArrayGetCount(display_spaces_ref);
    for (CFIndex i = 0; i < display_spaces_count; ++i) {
      CFDictionaryRef display_ref
                               = CFArrayGetValueAtIndex(display_spaces_ref, i);
      CFArrayRef spaces_ref = CFDictionaryGetValue(display_ref,
                                                   CFSTR("Spaces"));
      CFIndex spaces_count = CFArrayGetCount(spaces_ref);

      space_list = (uint64_t*)realloc(space_list,
                                      sizeof(uint64_t)*(size_t)(space_count
                                                                + spaces_count));

      for (CFIndex j = 0; j < spaces_count; ++j) {
        CFDictionaryRef space_ref = CFArrayGetValueAtIndex(spaces_ref, j);
        CFNumberRef sid_ref = CFDictionaryGetValue(space_ref, CFSTR("id64"));
        CFNumberGetValue(sid_ref,
                         CFNumberGetType(sid_ref),
                         space_list + space_count + j);
      }
      space_count += spaces_count;
    }
    CFRelease(display_spaces_ref);
  }

  uint64_t set_tags = 0;
  uint64_t clear_tags = 0;

  CFArrayRef space_list_ref = cfarray_of_cfnumbers(space_list,
                                                   sizeof(uint64_t),
                                                   space_count,
                                                   kCFNumberSInt64Type);

  if (space_list_ref) {
    CFArrayRef window_list_ref = SLSCopyWindowsWithOptionsAndTags(cid,
                                                                  0,
                                                                  space_list_ref,
                                                                  0x2,
                                                                  &set_tags,
                                                                  &clear_tags  );
    if (window_list_ref) {
      CFIndex count = CFArrayGetCount(window_list_ref);
      if (count > 0) {
        CFTypeRef query = SLSWindowQueryWindows(cid, window_list_ref, 0x0);
        if (query) {
          CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
          if (iterator) {
            while (SLSWindowIteratorAdvance(iterator)) {
              if (window_suitable(iterator)) {
                uint32_t wid = SLSWindowIteratorGetWindowID(iterator);
                windows_window_create(windows, wid, window_space_id(cid, wid));
              }
            }
            CFRelease(iterator);
          }
          CFRelease(query);
        }
        windows_update_notifications(windows);
      }
      CFRelease(window_list_ref);
    }
    CFRelease(space_list_ref);
  }
  free(space_list);
  windows_determine_and_focus_active_window(windows);
}
