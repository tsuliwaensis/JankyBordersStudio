// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include "helpers.h"

static inline uint64_t get_active_space_id(int cid) {
  uint32_t count = 0;
  CGGetActiveDisplayList(0, NULL, &count);

  CFStringRef uuid_ref;
  if (count == 1) {
    uint32_t did = 0;
    uint32_t count = 0;
    CGGetActiveDisplayList(1, &did, &count);
    if (count == 1) {
      CFUUIDRef uuid = CGDisplayCreateUUIDFromDisplayID(did);
      if (!uuid) return 0;
      uuid_ref = CFUUIDCreateString(NULL, uuid);
      CFRelease(uuid);
    }
    else {
      printf("[!] ERROR (id): No active display detected!\n");
      return 0;
    }
  } else {
    uuid_ref = SLSCopyActiveMenuBarDisplayIdentifier(cid);
  }

  if (!uuid_ref) return 0;
  uint64_t sid = SLSManagedDisplayGetCurrentSpace(cid, uuid_ref);
  CFRelease(uuid_ref);
  return sid;
}

static inline uint64_t display_space_id(int cid, CFTypeRef display) {
  if (!display || CFGetTypeID(display) != CFStringGetTypeID()) return 0;
  return SLSManagedDisplayGetCurrentSpace(cid, display);
}

static inline bool is_space_visible(int cid, uint64_t sid) {
  if (!sid) return false;
  CFArrayRef displays = SLSCopyManagedDisplays(cid);
  if (!displays) return false;
  CFIndex space_count = CFGetTypeID(displays) == CFArrayGetTypeID() ? CFArrayGetCount(displays) : 0;

  for (CFIndex i = 0; i < space_count; i++) {
    if (sid == display_space_id(cid, CFArrayGetValueAtIndex(displays, i))) {
      CFRelease(displays);
      return true;
    }
  }

  CFRelease(displays);
  return false;
}

static inline CFArrayRef copy_visible_spaces(int cid) {
  CFArrayRef displays = SLSCopyManagedDisplays(cid);
  CFIndex count = displays && CFGetTypeID(displays) == CFArrayGetTypeID() ? CFArrayGetCount(displays) : 0;
  if (count > 0) {
    uint64_t* sids = calloc((size_t)count, sizeof(uint64_t));
    if (sids) {
      CFIndex valid = 0;
      for (CFIndex i = 0; i < count; i++) {
        uint64_t sid = display_space_id(cid, CFArrayGetValueAtIndex(displays, i));
        if (sid) sids[valid++] = sid;
      }
      CFArrayRef result = valid > 0
                          ? cfarray_of_cfnumbers(sids,
                                                 sizeof(uint64_t),
                                                 valid,
                                                 kCFNumberSInt64Type)
                          : NULL;
      free(sids);
      if (displays) CFRelease(displays);
      if (result) return result;
    } else if (displays) {
      CFRelease(displays);
    }
  } else if (displays) {
    CFRelease(displays);
  }

  uint64_t active_sid = get_active_space_id(cid);
  if (!active_sid) return NULL;
  return cfarray_of_cfnumbers(&active_sid,
                              sizeof(uint64_t),
                              1,
                              kCFNumberSInt64Type);
}

// Validate the private WindowServer response before indexing any nested collection.
static inline uint64_t space_number(CFTypeRef value) {
  int64_t sid = 0;
  return value && CFGetTypeID(value) == CFNumberGetTypeID()
      && CFNumberGetValue(value, kCFNumberSInt64Type, &sid) && sid > 0 ? (uint64_t)sid : 0;
}

static inline CFArrayRef copy_space_ids(CFTypeRef displays) {
  if (!displays || CFGetTypeID(displays) != CFArrayGetTypeID()) return NULL;
  CFMutableArrayRef result = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
  if (!result) return NULL;
  for (CFIndex i = 0; i < CFArrayGetCount(displays); ++i) {
    CFTypeRef display = CFArrayGetValueAtIndex(displays, i);
    if (!display || CFGetTypeID(display) != CFDictionaryGetTypeID()) continue;
    CFTypeRef spaces = CFDictionaryGetValue(display, CFSTR("Spaces"));
    if (!spaces || CFGetTypeID(spaces) != CFArrayGetTypeID()) continue;
    for (CFIndex j = 0; j < CFArrayGetCount(spaces); ++j) {
      CFTypeRef space = CFArrayGetValueAtIndex(spaces, j);
      if (!space || CFGetTypeID(space) != CFDictionaryGetTypeID()) continue;
      CFTypeRef number = CFDictionaryGetValue(space, CFSTR("id64"));
      if (space_number(number)) CFArrayAppendValue(result, number);
    }
  }
  return result;
}
