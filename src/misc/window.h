// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include "extern.h"
#include "helpers.h"
#include "space.h"

#define WINDOW_TAG_DOCUMENT            (1ULL << 0)
#define WINDOW_TAG_FLOATING            (1ULL << 1)
#define WINDOW_TAG_ATTACHED            (1ULL << 7)
#define WINDOW_TAG_IGNORES_EVENTS      (1ULL << 9)
#define WINDOW_TAG_STICKY              (1ULL << 11)
#define WINDOW_TAG_KIT_VISIBLE         (1ULL << 13)
#define WINDOW_TAG_PREVENTS_ACTIVATION (1ULL << 16)
#define WINDOW_TAG_IGNORES_CYCLE       (1ULL << 18)
#define WINDOW_TAG_MODAL               (1ULL << 31)

static inline int32_t window_corner_radius(CFArrayRef radii) {
  int32_t radius = 9;
  if (radii && CFArrayGetCount(radii) > 0) {
    CFTypeRef value = CFArrayGetValueAtIndex(radii, 0);
    int32_t reported;
    if (value && CFGetTypeID(value) == CFNumberGetTypeID()
        && CFNumberGetValue(value, kCFNumberSInt32Type, &reported)
        && reported >= 0 && reported < INT32_MAX) {
      radius = reported;
    }
  }
  return radius;
}

static inline int window_owner_connection(uint32_t wid) {
  int cid = SLSMainConnectionID();
  int wid_cid = 0;
  CGError err = SLSGetWindowOwner(cid, wid, &wid_cid);
  return err == kCGErrorSuccess ? wid_cid : 0;
}

static inline bool window_is_valid(uint32_t wid) {
  return window_owner_connection(wid) != 0;
}

static inline bool window_is_passive_overlay(int level, uint64_t tags) {
  return (tags & WINDOW_TAG_IGNORES_EVENTS)
      && ((tags & (WINDOW_TAG_PREVENTS_ACTIVATION | WINDOW_TAG_IGNORES_CYCLE))
          || level >= CGWindowLevelForKey(kCGOverlayWindowLevelKey));
}

static inline bool window_attributes_suitable(uint32_t parent_wid,
                                              int level,
                                              uint64_t attributes,
                                              uint64_t tags,
                                              bool shown) {
  if (window_is_passive_overlay(level, tags)) return false;
  bool has_visible_attr = (attributes & 0x2) || (tags & 0x400000000000000ULL);
  if (parent_wid != 0 || (tags & WINDOW_TAG_ATTACHED)) {
    // AppKit sheets and text-input indicators can both be floating children
    // at the same level. The Caps Lock accessory carries bit 30, which is
    // absent on beginSheet: windows on normal and floating parents.
    const uint64_t sheet_tags = WINDOW_TAG_ATTACHED | WINDOW_TAG_FLOATING
                              | WINDOW_TAG_KIT_VISIBLE | WINDOW_TAG_IGNORES_CYCLE;
    const uint64_t excluded = WINDOW_TAG_DOCUMENT | WINDOW_TAG_IGNORES_EVENTS
                            | WINDOW_TAG_PREVENTS_ACTIVATION | (1ULL << 30);
    return parent_wid && (tags & sheet_tags) == sheet_tags && !(tags & excluded)
        && (has_visible_attr || ((tags & WINDOW_TAG_MODAL) && shown));
  }

  if ((tags & WINDOW_TAG_MODAL) && (has_visible_attr || shown)) {
    return true;
  }
  if (!has_visible_attr) return false;

  if (tags & WINDOW_TAG_DOCUMENT) {
    // A closing NSPopover loses its parent and attached tag before AppKit
    // orders it out. It retains bit 10 along with the Kit-visible and
    // ignore-cycle tags, even at normal document level.
    const uint64_t popover_tags = (1ULL << 10) | WINDOW_TAG_KIT_VISIBLE
                                | WINDOW_TAG_IGNORES_CYCLE;
    if ((tags & popover_tags) == popover_tags) return false;
    return !(tags & WINDOW_TAG_IGNORES_CYCLE) || level == 0;
  }
  return false;
}

static inline bool window_blocks_focus(uint32_t parent_wid,
                                       int level,
                                       uint64_t attributes,
                                       uint64_t tags) {
  return parent_wid == 0
      && level == 0
      && (attributes & 0x2)
      && !(tags & WINDOW_TAG_ATTACHED)
      && !(tags & WINDOW_TAG_IGNORES_CYCLE)
      && !window_is_passive_overlay(level, tags);
}

static inline bool window_suitable(CFTypeRef iterator) {
  uint32_t wid = SLSWindowIteratorGetWindowID(iterator);
  uint32_t parent_wid = SLSWindowIteratorGetParentID(iterator);
  int level = SLSWindowIteratorGetLevel(iterator);
  uint64_t attributes = SLSWindowIteratorGetAttributes(iterator);
  uint64_t tags = SLSWindowIteratorGetTags(iterator);
  bool shown = false;
  if (wid
      && (tags & WINDOW_TAG_MODAL)
      && !((attributes & 0x2) || (tags & 0x400000000000000ULL))) {
    SLSWindowIsOrderedIn(SLSMainConnectionID(), wid, &shown);
  }
  return window_attributes_suitable(parent_wid, level, attributes, tags, shown);
}

static inline bool window_has_visible_sheet(int cid, uint32_t wid) {
  CFArrayRef group = SLSCopyAssociatedWindows(cid, wid);
  if (!group) return false;
  // The ordering group includes the target itself.
  CFTypeRef query = CFArrayGetCount(group) > 1 ? SLSWindowQueryWindows(cid, group, 0) : NULL;
  CFRelease(group);
  if (!query) return false;
  CFTypeRef it = SLSWindowQueryResultCopyWindows(query);
  bool shown = false;
  while (it && !shown && SLSWindowIteratorAdvance(it)) {
    if (SLSWindowIteratorGetParentID(it) == wid && window_suitable(it)) {
      SLSWindowIsOrderedIn(cid, SLSWindowIteratorGetWindowID(it), &shown);
    }
  }
  if (it) CFRelease(it);
  CFRelease(query);
  return shown;
}

struct window_props {
  uint64_t tags;
  int level;
};

static inline struct window_props window_query_props(int cid, uint32_t wid) {
  struct window_props props = {0};
  CFArrayRef windows = cfarray_of_cfnumbers(&wid, sizeof(wid), 1, kCFNumberSInt32Type);
  if (!windows) return props;
  CFTypeRef query = SLSWindowQueryWindows(cid, windows, 0);
  if (query) {
    CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
    if (iterator && SLSWindowIteratorAdvance(iterator)) {
      props.tags = SLSWindowIteratorGetTags(iterator);
      props.level = SLSWindowIteratorGetLevel(iterator);
    }
    if (iterator) CFRelease(iterator);
    CFRelease(query);
  }
  CFRelease(windows);
  return props;
}

static inline bool window_is_ignored(uint32_t wid,
                                      const uint32_t* ignored_wids,
                                      int ignored_count) {
  for (int i = 0; i < ignored_count; ++i) {
    if (ignored_wids[i] == wid) return true;
  }
  return false;
}

static inline uint32_t resolve_front_window(int cid, bool* complete,
                                                  const uint32_t* ignored_wids,
                                                  int ignored_count) {
  *complete = false;
  uint32_t wid = 0;

  ProcessSerialNumber psn;
  if (get_focus_process_psn(&psn) != noErr) return 0;
  int target_cid = 0;
  if (SLSGetConnectionIDForPSN(cid, &psn, &target_cid) != kCGErrorSuccess || !target_cid) {
    return 0;
  }

  uint64_t set_tags = 0;
  uint64_t clear_tags = 0;
  CFArrayRef space_list_ref = copy_visible_spaces(cid);
  if (!space_list_ref) return 0;

  CFArrayRef window_list = SLSCopyWindowsWithOptionsAndTags(cid,
                                                            target_cid,
                                                            space_list_ref,
                                                            0x2,
                                                            &set_tags,
                                                            &clear_tags    );
  if (window_list) {
    CFIndex window_count = CFArrayGetCount(window_list);
    if (window_count > 0) {
      CFTypeRef query = SLSWindowQueryWindows(cid, window_list, 0x0);
      if (query) {
        CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
        if (iterator && SLSWindowIteratorGetCount(iterator) > 0) {
          *complete = true;
          while (SLSWindowIteratorAdvance(iterator)) {
            uint32_t candidate_wid = SLSWindowIteratorGetWindowID(iterator);
            if (!candidate_wid
                || window_is_ignored(candidate_wid,
                                     ignored_wids,
                                     ignored_count)) {
              continue;
            }
            bool shown = false;
            if (SLSWindowIsOrderedIn(cid, candidate_wid, &shown) != kCGErrorSuccess) {
              *complete = false;
              break;
            }
            if (!shown) continue;

            if (window_suitable(iterator)) {
              wid = candidate_wid;
              break;
            }
            uint32_t parent_wid = SLSWindowIteratorGetParentID(iterator);
            uint64_t tags = SLSWindowIteratorGetTags(iterator);
            uint64_t attributes = SLSWindowIteratorGetAttributes(iterator);
            int level = SLSWindowIteratorGetLevel(iterator);
            if (window_blocks_focus(parent_wid, level, attributes, tags)) {
              // A non-suitable modal or level-0 window of the focused process
              // is ordered in front and holds focus.
              wid = 0;
              break;
            }
          }
        }
        if (iterator) CFRelease(iterator);
        CFRelease(query);
      }
    } else {
      *complete = true;
      debug("Empty window list\n");
    }
    CFRelease(window_list);
  }
  CFRelease(space_list_ref);
  return wid;
}

static inline uint32_t get_front_window_excluding(int cid, const uint32_t* ignored, int count) {
  bool complete;
  return resolve_front_window(cid, &complete, ignored, count);
}

static inline uint32_t get_front_window(int cid) {
  return get_front_window_excluding(cid, NULL, 0);
}

static inline uint64_t window_direct_space_id(int cid, uint32_t wid) {
  uint64_t sid = 0;

  CFArrayRef window_list_ref = cfarray_of_cfnumbers(&wid,
                                                    sizeof(uint32_t),
                                                    1,
                                                    kCFNumberSInt32Type);
  if (!window_list_ref) return 0;

  CFArrayRef space_list_ref = SLSCopySpacesForWindows(cid,
                                                      0x7,
                                                      window_list_ref);


  if (space_list_ref) {
    if (CFGetTypeID(space_list_ref) == CFArrayGetTypeID() && CFArrayGetCount(space_list_ref))
      sid = space_number(CFArrayGetValueAtIndex(space_list_ref, 0));
    CFRelease(space_list_ref);
  }
  CFRelease(window_list_ref);
  return sid;
}

static inline uint64_t window_space_id(int cid, uint32_t wid) {
  uint64_t sid = window_direct_space_id(cid, wid);
  if (sid) return sid;

  CFStringRef uuid = SLSCopyManagedDisplayForWindow(cid, wid);
  if (uuid) {
    uint64_t sid = SLSManagedDisplayGetCurrentSpace(cid, uuid);
    CFRelease(uuid);
    return sid;
  }

  return 0;
}

extern mach_port_t g_server_port;
static inline int32_t window_sub_level(int cid, uint32_t wid) {
  if (!g_server_port) return 0;
  mach_msg_id_t request = 0x73c3;
  if (__builtin_available(macOS 26.0, *)) request = 0x76e3;

  mach_msg_id_t response = 0x7427;
  if (__builtin_available(macOS 26.0, *)) response = 0x7747;

  #pragma pack(push,2)
  struct {
    struct {
      mach_msg_header_t header;
      NDR_record_t NDR_record;
    } info;

    struct {
      int32_t wid;
    } payload;

    struct {
      int32_t sub_level;
      int64_t padding;
    } response;
  } msg = { 0 };
  #pragma pack(pop)

  msg.info.NDR_record = NDR_record;
  msg.info.header.msgh_remote_port = g_server_port;
  msg.info.header.msgh_local_port = mig_get_special_reply_port();
  msg.info.header.msgh_bits = MACH_MSGH_BITS_SET(MACH_MSG_TYPE_COPY_SEND,
                                                 MACH_MSG_TYPE_MAKE_SEND_ONCE,
                                                 0,
                                                 MACH_MSGH_BITS_REMOTE_MASK  );

  msg.info.header.msgh_id = request;
  msg.payload.wid = wid;

  kern_return_t error = mach_msg(&msg.info.header,
                                 MACH_SEND_MSG
                                 | MACH_SEND_SYNC_OVERRIDE
                                 | MACH_SEND_PROPAGATE_QOS
                                 | MACH_RCV_MSG
                                 | MACH_RCV_SYNC_WAIT,
                                 sizeof(msg.info) + sizeof(msg.payload),
                                 sizeof(msg),
                                 msg.info.header.msgh_local_port,
                                 MACH_MSG_TIMEOUT_NONE,
                                 MACH_PORT_NULL                         );
  
  if (error != KERN_SUCCESS) {
    printf("SubLevel: Error receiving message.\n");
    mig_dealloc_special_reply_port(msg.info.header.msgh_local_port);
    return 0;
  }

  if (msg.info.header.msgh_id != response) {
    printf("SubLevel: Invalid message received\n");
    mach_msg_destroy(&msg.info.header);
    return 0;
  }

  return msg.response.sub_level;
}

static inline bool windows_send_to_space(int cid, const uint32_t* wids, int count, uint64_t sid) {
  if (!sid || count <= 0) return false;
  CFArrayRef windows = cfarray_of_cfnumbers(wids, sizeof(*wids), count, kCFNumberSInt32Type);
  if (!windows) return false;
  // Track submission. SkyLight can return a nonzero value for a completed move.
  SLSMoveWindowsToManagedSpace(cid, windows, sid);
  CFRelease(windows);
  return true;
}

static inline void window_disable_shadow(uint32_t wid) {
  CFIndex shadow_density = 0;
  CFNumberRef shadow_density_cf = CFNumberCreate(kCFAllocatorDefault,
                                                 kCFNumberCFIndexType,
                                                 &shadow_density      );

  const void *keys[1] = { CFSTR("com.apple.WindowShadowDensity") };
  const void *values[1] = { shadow_density_cf };
  CFDictionaryRef shadow_props_cf = CFDictionaryCreate(NULL,
                                             keys,
                                             values,
                                             1,
                                             &kCFTypeDictionaryKeyCallBacks,
                                             &kCFTypeDictionaryValueCallBacks);

  SLSWindowSetShadowProperties(wid, shadow_props_cf);
  CFRelease(shadow_density_cf);
  CFRelease(shadow_props_cf);
}

static inline uint32_t window_create(int cid, CGRect frame, bool hidpi, bool unmanaged) {
  uint32_t wid = 0;
  CFTypeRef frame_region = NULL;
  uint64_t set_tags = (1ULL << 1) | (1ULL << 9);
  uint64_t clear_tags = 0;

  CGSNewRegionWithRect(&frame, &frame_region);
  if (!frame_region) return 0;

  if (unmanaged) {
    CFTypeRef empty_region = CGRegionCreateEmptyRegion();
    SLSNewWindowWithOpaqueShapeAndContext(cid,
                                          kCGBackingStoreBuffered,
                                          frame_region,
                                          empty_region,
                                          13 | (1 << 18),
                                          &set_tags,
                                          -9999,
                                          -9999,
                                          64,
                                          &wid,
                                          NULL                    );
    if (wid) SLSSetWindowAlpha(cid, wid, 0.f);
    if (empty_region) CFRelease(empty_region);
  } else {
    SLSNewWindow(cid,
                 kCGBackingStoreBuffered,
                 -9999,
                 -9999,
                 frame_region,
                 &wid                    );
  }
  CFRelease(frame_region);

  if (!wid) return 0;

  SLSSetWindowResolution(cid, wid, hidpi ? 2.0f : 1.0f);
  SLSSetWindowTags(cid, wid, &set_tags, 64);
  SLSClearWindowTags(cid, wid, &clear_tags, 64);
  SLSSetWindowOpacity(cid, wid, 0);
  window_disable_shadow(wid);

  return wid;
}
