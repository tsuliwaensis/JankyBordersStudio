// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#include "events.h"
#include "misc/extern.h"
#include "windows.h"
#include "border.h"
#include "misc/ax.h"
#include "misc/window.h"
#include "misc/mission_control.h"

#include <pthread.h>
#include <string.h>
#include <time.h>

extern struct table g_windows;
extern pid_t g_pid;
extern struct settings g_settings;

// Requests are coalesced into one pending run at the earliest deadline asked
// for, plus a trailing run at the latest one, so that a storm of events can
// neither push the run out nor drop the longer delay it asked for.
struct coalesced_job {
  bool pending;
  uint32_t generation;
  uint64_t deadline;
  uint64_t latest;
};

#define COALESCE_SLACK_NS (1 * NSEC_PER_MSEC)

static void schedule_coalesced(struct coalesced_job* job, uint64_t delay_us, dispatch_block_t action) {
  if (!pthread_main_np()) {
    dispatch_async(dispatch_get_main_queue(), ^{
      schedule_coalesced(job, delay_us, action);
    });
    return;
  }

  uint64_t delay_ns = delay_us * NSEC_PER_USEC;
  uint64_t deadline = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) + delay_ns;

  if (job->latest < deadline) job->latest = deadline;

  if (job->pending && job->deadline <= deadline) return;

  job->pending = true;
  job->deadline = deadline;
  uint32_t generation = ++job->generation;

  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)delay_ns),
                 dispatch_get_main_queue(), ^{
    if (job->generation != generation) return;
    job->pending = false;
    action();

    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    uint64_t latest = job->latest;
    job->latest = 0;
    if (latest > now + COALESCE_SLACK_NS) {
      schedule_coalesced(job, (latest - now) / NSEC_PER_USEC, action);
    }
  });
}

static struct coalesced_job g_focus_job;
static struct coalesced_job g_space_job;

static inline void schedule_focus_update(uint64_t delay_us) {
  schedule_coalesced(&g_focus_job, delay_us, ^{
    windows_determine_and_focus_active_window(&g_windows);
  });
}

static inline void schedule_space_update(uint64_t delay_us) {
  schedule_coalesced(&g_space_job, delay_us, ^{
    windows_draw_borders_on_current_spaces(&g_windows);
  });
}

#ifdef DEBUG
static void dump_event(void* data, size_t data_length) {
  for (size_t i = 0; i < data_length; i++) {
    printf("%02x ", *((unsigned char*)data + i));
  }
  printf("\n");
}

static void event_watcher(uint32_t event, void* data, size_t data_length, void* context) {
  static int count = 0;
  printf("(%d) Event: %d; Payload:\n", ++count, event);
  dump_event(data, data_length);
}
#endif

static bool is_own_window(int cid, uint32_t wid) {
  int wid_cid = 0;
  SLSGetWindowOwner(cid, wid, &wid_cid);
  pid_t pid = 0;
  SLSConnectionGetPID(wid_cid, &pid);
  return pid == g_pid;
}

static void window_spawn_handler(uint32_t event, void* data, size_t data_length, int cid) {
  if (!data || data_length < sizeof(struct window_spawn_data)) return;

  struct window_spawn_data spawn_data;
  memcpy(&spawn_data, data, sizeof(spawn_data));

  struct table* windows = &g_windows;
  uint32_t wid = spawn_data.wid;
  uint64_t sid = spawn_data.sid;

  if (!wid || !sid || is_own_window(cid, wid)) return;

  if (event == EVENT_WINDOW_CREATE) mission_control_window_created(cid, wid);
  else if (event == EVENT_WINDOW_DESTROY) mission_control_window_destroyed(cid, wid);

  if (event == EVENT_WINDOW_CREATE) {
    windows_clear_closing(wid);
    if (windows_window_create(windows, wid, sid)) {
      debug("Window Created: %u %llu\n", wid, (unsigned long long)sid);
      windows_determine_and_focus_active_window(windows);
    } else {
      windows_track_pending_window(windows, wid);
    }
    schedule_focus_update(10000);
    schedule_focus_update(350000);
  } else if (event == EVENT_WINDOW_DESTROY) {
    // WindowServer may still report the old owner during the destruction event.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 350 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      if (!window_is_valid(wid)) windows_forget_pin(wid);
    });
    windows_mark_closing(wid);
    windows_untrack_pending_window(windows, wid);
    if (windows_window_destroy(windows, wid, sid)) {
      debug("Window Destroyed: %u %llu\n", wid, (unsigned long long)sid);
    }
    windows_determine_and_focus_active_window(windows);
    schedule_focus_update(50000);
    schedule_focus_update(350000);
  }
}

static void window_modify_handler(uint32_t event, void* data, size_t data_length, int cid) {
  if (!data || data_length < sizeof(uint32_t)) return;

  uint32_t wid = 0;
  memcpy(&wid, data, sizeof(wid));
  struct table* windows = &g_windows;

  if (is_own_window(cid, wid)) return;

  if (event == EVENT_WINDOW_MOVE) {
    debug("Window Move: %d\n", wid);
    windows_window_move(windows, wid);
    if (!table_find(windows, &wid)) {
      if (!g_settings.active_only) {
        windows_window_create(windows, wid, window_space_id(cid, wid));
      }
      schedule_focus_update(50000);
      schedule_focus_update(350000);
    }
  } else if (event == EVENT_WINDOW_RESIZE) {
    debug("Window Resize: %d\n", wid);
    windows_window_update(windows, wid);
    if (!table_find(windows, &wid)) {
      if (!g_settings.active_only) {
        windows_window_create(windows, wid, window_space_id(cid, wid));
      }
      schedule_focus_update(50000);
      schedule_focus_update(350000);
    }
  } else if (event == EVENT_WINDOW_REORDER) {
    debug("Window Reorder (and focus): %d\n", wid);
    if (!table_find(windows, &wid) && !g_settings.active_only) {
      windows_window_create(windows, wid, window_space_id(cid, wid));
    }
    windows_window_refresh(windows, wid);
    schedule_focus_update(10000);
    schedule_focus_update(350000);
  } else if (event == EVENT_WINDOW_LEVEL) {
    debug("Window Level: %d\n", wid);
    if (!table_find(windows, &wid) && !g_settings.active_only) {
      windows_window_create(windows, wid, window_space_id(cid, wid));
    }
    windows_window_refresh(windows, wid);
    schedule_focus_update(10000);
    schedule_focus_update(350000);
  } else if (event == EVENT_WINDOW_TITLE || event == EVENT_WINDOW_UPDATE) {
    debug("Window Focus\n");
    if (!table_find(windows, &wid) && !g_settings.active_only) {
      windows_window_create(windows, wid, window_space_id(cid, wid));
    }
    schedule_focus_update(20000);
    schedule_focus_update(350000);
  } else if (event == EVENT_WINDOW_UNHIDE) {
    debug("Window Unhide: %d\n", wid);
    windows_clear_closing(wid);
    if (!table_find(windows, &wid) && !g_settings.active_only) {
      windows_window_create(windows, wid, window_space_id(cid, wid));
    }
    windows_window_unhide(windows, wid);
    schedule_focus_update(10000);
    schedule_focus_update(350000);
  } else if (event == EVENT_WINDOW_HIDE) {
    debug("Window Hide: %d\n", wid);
    windows_window_hide(windows, wid);
    schedule_focus_update(10000);
    schedule_focus_update(350000);
  } else if (event == EVENT_WINDOW_CLOSE) {
    debug("Window Close: %d\n", wid);
    windows_forget_pin(wid);
    windows_mark_closing(wid);
    windows_untrack_pending_window(windows, wid);
    windows_window_destroy(windows, wid, 0);
    schedule_focus_update(10000);
    schedule_focus_update(350000);
  }
}

static uint32_t g_front_app_generation = 0;

static void prime_space_notifications(int cid) {
  CFArrayRef spaces = SLSCopyManagedDisplaySpaces(cid);
  if (spaces) CFRelease(spaces);
}

static void schedule_launch_focus_retry(uint32_t generation, int attempt) {
  static const uint64_t delays_ms[] = { 100, 250, 500, 1000 };
  const int max_attempts = (int)(sizeof(delays_ms) / sizeof(delays_ms[0]));
  if (attempt >= max_attempts) return;

  dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                               (int64_t)(delays_ms[attempt] * NSEC_PER_MSEC)),
                 dispatch_get_main_queue(), ^{
    if (generation != g_front_app_generation) return;
    int cid = SLSMainConnectionID();
    uint32_t front_wid = windows_active_window_id(cid);
    if (front_wid) {
      if (!g_settings.active_only) {
        windows_draw_borders_on_current_spaces(&g_windows);
      }
      windows_determine_and_focus_active_window(&g_windows);
      return;
    }
    schedule_launch_focus_retry(generation, attempt + 1);
  });
}

static void front_app_handler(uint32_t event, void* data, size_t _, int cid) {
  windows_cancel_focus_retry();
  mission_control_prune(cid);
  debug("Window Focus\n");
  uint32_t generation = ++g_front_app_generation;
  schedule_focus_update(10000);
  schedule_focus_update(250000);
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 25 * NSEC_PER_MSEC),
                 dispatch_get_main_queue(), ^{
    if (generation != g_front_app_generation) return;
    if (windows_active_window_id(SLSMainConnectionID()) == 0) {
      schedule_launch_focus_retry(generation, 0);
    }
  });
}

static void space_handler() {
  // Open the transition window so border_update uses the long (anti-flicker)
  // debounce for the burst of events the space switch animation produces.
  ++g_front_app_generation;
  windows_cancel_focus_retry();
  border_space_change_begin();

  int cid = SLSMainConnectionID();
  prime_space_notifications(cid);

  if (g_settings.active_only) {
    uint32_t front_wid = (g_settings.ax_focus && AXIsProcessTrusted())
                         ? ax_get_front_window(cid)
                         : get_front_window(cid);

    if (front_wid
        && window_space_id(cid, front_wid) == get_active_space_id(cid)) {
      windows_draw_borders_on_current_spaces(&g_windows);
    }
  }

  // Not all native-fullscreen windows have yet updated their space id...
  schedule_space_update(20000);
  schedule_focus_update(100000);
}

void events_register(int cid) {
  void* cid_ctx = (void*)(intptr_t)cid;
  prime_space_notifications(cid);

  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_CLOSE, cid_ctx);
  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_MOVE, cid_ctx);
  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_RESIZE, cid_ctx);
  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_LEVEL, cid_ctx);
  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_UNHIDE, cid_ctx);
  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_HIDE, cid_ctx);
  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_TITLE, cid_ctx);
  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_REORDER, cid_ctx);
  SLSRegisterNotifyProc(window_modify_handler, EVENT_WINDOW_UPDATE, cid_ctx);
  SLSRegisterNotifyProc(window_spawn_handler, EVENT_WINDOW_CREATE, cid_ctx);
  SLSRegisterNotifyProc(window_spawn_handler, EVENT_WINDOW_DESTROY, cid_ctx);

  SLSRegisterNotifyProc(space_handler, EVENT_SPACE_CHANGE, cid_ctx);

  SLSRegisterNotifyProc(front_app_handler, EVENT_FRONT_CHANGE, cid_ctx);

#ifdef DEBUG
  for (int i = 0; i < 2000; i++) {
    SLSRegisterNotifyProc(event_watcher, i, NULL);
  }
#endif
}
