// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders PR #210 by upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include "helpers.h"
#include "window.h"
#include "../windows.h"
#include <libproc.h>
#include <stdlib.h>

#include "mission_state.h"

extern struct table g_windows;
static struct mission_control_state mission_state;

static inline bool mission_control_window_exists(uint32_t wid, void* context) {
  int wid_cid = 0;
  return SLSGetWindowOwner(*(int*)context, wid, &wid_cid) == kCGErrorSuccess && wid_cid;
}

static inline bool mission_control_covers_display(CGRect bounds) {
  uint32_t count = 0;
  CGGetActiveDisplayList(0, NULL, &count);
  if (!count) return false;

  CGDirectDisplayID* displays = calloc(count, sizeof(CGDirectDisplayID));
  if (!displays) return false;
  CGGetActiveDisplayList(count, displays, &count);
  bool covers = false;
  for (uint32_t i = 0; i < count; i++) {
    if (CGRectEqualToRect(bounds, CGDisplayBounds(displays[i]))) {
      covers = true;
      break;
    }
  }
  free(displays);
  return covers;
}

static inline bool mission_control_is_backdrop(int cid, uint32_t wid) {
  if (window_query_props(cid, wid).level != MISSION_CONTROL_BACKDROP_LEVEL) return false;

  int wid_cid = 0;
  pid_t pid = 0;
  char name[PROC_PIDPATHINFO_MAXSIZE];
  SLSGetWindowOwner(cid, wid, &wid_cid);
  SLSConnectionGetPID(wid_cid, &pid);
  if (proc_name(pid, name, sizeof(name)) <= 0
      || strcmp(name, MISSION_CONTROL_OWNER) != 0) {
    return false;
  }

  CGRect bounds;
  return SLSGetWindowBounds(cid, wid, &bounds) == kCGErrorSuccess
      && mission_control_covers_display(bounds);
}

static inline void mission_control_exit() {
  debug("Mission Control Exit\n");
  g_mission_control_active = false;
  DELAY_ASYNC_EXEC_ON_MAIN_THREAD(50000, {
    windows_draw_borders_on_current_spaces(&g_windows);
    windows_determine_and_focus_active_window(&g_windows);
  });
}

static inline void mission_control_window_created(int cid, uint32_t wid) {
  if (!mission_control_tracks(&mission_state, wid) && mission_control_is_backdrop(cid, wid)
      && mission_control_add_backdrop(&mission_state, wid) == MISSION_CONTROL_TRANSITION_ENTER) {
    debug("Mission Control Enter (backdrop %d)\n", wid);
    g_mission_control_active = true;
    windows_hide_all(&g_windows);
  }
}

// Drops backdrops that no longer exist. A destroy event is also sent when a
// backdrop merely moves between spaces, so we check the window itself.
static inline void mission_control_prune(int cid) {
  if (mission_control_prune_state(&mission_state, mission_control_window_exists, &cid)
      == MISSION_CONTROL_TRANSITION_EXIT) mission_control_exit();
}

static inline void mission_control_window_destroyed(int cid, uint32_t wid) {
  if (!mission_control_tracks(&mission_state, wid)) return;
  mission_control_prune(cid);
}
