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

extern void _AXUIElementGetWindow(CFTypeRef window, uint32_t* wid);

static inline bool ax_check_trust(bool silent) {
  if (silent) return AXIsProcessTrusted();
  CFStringRef key =  kAXTrustedCheckOptionPrompt;
  CFDictionaryRef dict = CFDictionaryCreate(kCFAllocatorDefault, (const void**)&key, (const void**)&kCFBooleanTrue, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  bool trusted = AXIsProcessTrustedWithOptions(dict);
  CFRelease(dict);
  return trusted;
}

static inline uint32_t ax_resolve_front_window(int cid, bool* complete) {
  *complete = false;
  ProcessSerialNumber psn;
  if (get_focus_process_psn(&psn) != noErr) return 0;
  int target_cid = 0;
  if (SLSGetConnectionIDForPSN(cid, &psn, &target_cid) != kCGErrorSuccess || !target_cid) {
    return 0;
  }

  pid_t pid = 0;
  if (SLSConnectionGetPID(target_cid, &pid) != kCGErrorSuccess || pid <= 0) return 0;

  AXUIElementRef app = AXUIElementCreateApplication(pid);
  CFTypeRef window = NULL;
  if (!app) return 0;
  AXError status = AXUIElementCopyAttributeValue(app, kAXFocusedWindowAttribute, &window);
  *complete = status == kAXErrorNoValue || status == kAXErrorAttributeUnsupported;
  CFRelease(app);
  if (!window) return 0;
  uint32_t wid = 0;
  _AXUIElementGetWindow(window, &wid);
  CFRelease(window);
  *complete = wid != 0;
  return wid;
}

static inline uint32_t ax_get_front_window(int cid) {
  bool complete;
  return ax_resolve_front_window(cid, &complete);
}
