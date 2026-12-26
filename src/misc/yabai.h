// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include <dispatch/dispatch.h>
#define _YABAI_INTEGRATION

#ifdef _YABAI_INTEGRATION
#include "extern.h"
#include "../windows.h"
#include "../mach.h"
#include <CoreVideo/CoreVideo.h>
#include <pthread.h>

extern bool g_mission_control_active;

// Additional border interfaces needed for the yabai integration
void border_init(struct border* border, int cid);
void border_create_window(struct border* border, CGRect frame, bool unmanaged, bool hidpi);
void border_update_internal(struct border* border, struct settings* settings);

struct track_transform_payload {
  int cid;
  uint32_t proxy_wid;
  uint32_t target_wid;
  CGAffineTransform initial_transform;
};

struct yabai_proxy_payload {
  struct border* proxy;
  CGRect proxy_frame;
  struct settings settings;
  int num_border_wids;
  uint32_t border_wids[BORDER_MAX_PIECES];
  uint32_t external_proxy_wid;
};

static CVReturn track_transform(CVDisplayLinkRef display_link, const CVTimeStamp* now, const CVTimeStamp* output_time, CVOptionFlags flags, CVOptionFlags* flags_out, void* context) {
  struct animation* animation = context;
  usleep(0.25*animation->frame_time);

  struct track_transform_payload* payload = animation->context;
  CGAffineTransform target_transform, border_transform;
  CGError error = SLSGetWindowTransform(payload->cid,
                                        payload->target_wid,
                                        &target_transform   );

  if (error != kCGErrorSuccess) return kCVReturnSuccess;

  border_transform = CGAffineTransformConcat(target_transform,
                                             payload->initial_transform);

  CFTypeRef transaction = SLSTransactionCreate(payload->cid);
  if (transaction) {
    SLSTransactionSetWindowTransform(transaction, payload->proxy_wid, 0, 0, border_transform);
    SLSTransactionCommit(transaction, 0);
    CFRelease(transaction);
  }
  return kCVReturnSuccess;
}

static bool yabai_proxy_begin_proc(struct yabai_proxy_payload info) {
  struct border* proxy = info.proxy;
  pthread_mutex_lock(&proxy->mutex);
  CGRect proxy_frame = info.proxy_frame;
  if (proxy->is_destroyed || !proxy->num_pieces || !animation_stop(&proxy->animation)) {
    pthread_mutex_unlock(&proxy->mutex);
    return false;
  }
  proxy->frame = CGRectNull;
  border_update_internal(proxy, &info.settings);
  struct track_transform_payload* payload = proxy->num_pieces && !proxy->too_small
                                            ? malloc(sizeof(*payload)) : NULL;
  if (!payload) {
    pthread_mutex_unlock(&proxy->mutex);
    return false;
  }

  payload->proxy_wid = proxy->wids[0];
  payload->target_wid = info.external_proxy_wid;
  payload->cid = proxy->cid;

  payload->initial_transform = CGAffineTransformIdentity;
  payload->initial_transform.a = proxy->target_bounds.size.width
                                / proxy_frame.size.width;
  payload->initial_transform.d = proxy->target_bounds.size.height
                                / proxy_frame.size.height;
  payload->initial_transform.tx = 0.5*(proxy->frame.size.width
                                 - proxy->target_bounds.size.width);
  payload->initial_transform.ty = 0.5*(proxy->frame.size.height
                                 - proxy->target_bounds.size.height);

  if (!animation_start(&proxy->animation, track_transform, payload)) {
    pthread_mutex_unlock(&proxy->mutex);
    return false;
  }

  CFTypeRef transaction = g_mission_control_active || !proxy->num_pieces
                          ? NULL
                          : SLSTransactionCreate(proxy->cid);
  if (transaction) {
    SLSTransactionOrderWindow(transaction,
                              proxy->wids[0],
                              proxy->inset_edges ? BORDER_ORDER_ABOVE : info.settings.border_order,
                              info.external_proxy_wid    );

    for (int i = 0; i < info.num_border_wids; ++i)
      SLSTransactionSetWindowAlpha(transaction, info.border_wids[i], 0.f);
    SLSTransactionSetWindowAlpha(transaction, proxy->wids[0], 1.f);
    SLSTransactionCommit(transaction, 0);
    CFRelease(transaction);
  }

  pthread_mutex_unlock(&proxy->mutex);
  return transaction != NULL;
}

static void yabai_proxy_end_proc(struct border* border, uint32_t wid) {
  pthread_mutex_lock(&border->mutex);
  if (!border->is_destroyed && !border->proxy
      && border->external_proxy_wid == wid) {
    border->external_proxy_wid = 0;
    border->tags_applied = false;
    border_update_internal(border, border_get_settings(border));
    CFTypeRef transaction = SLSTransactionCreate(border->cid);
    if (transaction) {
      for (int i = 0; i < border->num_pieces; ++i)
        SLSTransactionSetWindowAlpha(transaction, border->wids[i], 1.f);
      SLSTransactionCommit(transaction, 0);
      CFRelease(transaction);
    }
  }
  pthread_mutex_unlock(&border->mutex);
}

static inline void yabai_proxy_begin(struct table* windows, uint32_t wid, uint32_t real_wid) {
  if (!real_wid || !wid) return;
  struct border* border = table_find(windows, &real_wid);

  if (border) {
    pthread_mutex_lock(&border->mutex);
    CGRect proxy_frame;
    if (g_mission_control_active || border_get_settings(border)->paused
        || border->is_destroyed || !border->num_pieces || border->is_hidden
        || SLSGetWindowBounds(border->cid, wid, &proxy_frame) != kCGErrorSuccess
        || !valid_window_frame(proxy_frame)) {
      pthread_mutex_unlock(&border->mutex);
      return;
    }
    if (!border->proxy) {
      struct border* proxy = malloc(sizeof(*proxy));
      if (!proxy) {
        pthread_mutex_unlock(&border->mutex);
        return;
      }
      border_init(proxy, border->cid);
      if (!animation_init(&proxy->animation)) {
        border_release(proxy);
        pthread_mutex_unlock(&border->mutex);
        return;
      }
      border->proxy = proxy;
      // This proxy borrows the real border's connection even if an end
      // event arrives before the queued first frame.
      border->proxy->is_proxy = true;
      border->proxy->target_wid = border->target_wid;
      border->proxy->sid = border->sid;
      border_create_window(border->proxy, CGRectNull, true, false);
      if (!border->proxy->num_pieces) {
        border_destroy(border->proxy);
        border->proxy = NULL;
        pthread_mutex_unlock(&border->mutex);
        return;
      }
      border->proxy->target_bounds = border->target_bounds;
      border->proxy->frame = border->frame;
      border->proxy->focused = border->focused;
      border->proxy->radius = border->radius;
      border->proxy->inner_radius = border->inner_radius;
    }
    border->external_proxy_wid = wid;

    struct yabai_proxy_payload payload = {
      .proxy = border->proxy,
      .proxy_frame = proxy_frame,
      .num_border_wids = border->num_pieces,
      .external_proxy_wid = wid,
      .settings = *border_get_settings(border)
    };
    memcpy(payload.border_wids, border->wids, sizeof(border->wids));
    // The Mach listener is on the main run loop. Commit the swap only
    // after the proxy has a working display link and transaction.
    if (!yabai_proxy_begin_proc(payload)) {
      border_destroy(border->proxy);
      border->proxy = NULL;
      yabai_proxy_end_proc(border, wid);
    }
    pthread_mutex_unlock(&border->mutex);
  }
}

static inline void yabai_proxy_end(struct table* windows, uint32_t wid, uint32_t real_wid) {
  if (!real_wid || !wid) return;
  struct border* border = (struct border*)table_find(windows, &real_wid);
  if (border) pthread_mutex_lock(&border->mutex);
  if (border && !border->is_destroyed && border->proxy && border->external_proxy_wid == wid) {
    struct border* proxy = border->proxy;
    border->proxy = NULL;

    CFTypeRef transaction = SLSTransactionCreate(border->cid);
    if (transaction) {
      if (proxy->num_pieces) SLSTransactionSetWindowAlpha(transaction, proxy->wids[0], 0.f);
      SLSTransactionCommit(transaction, 0);
      CFRelease(transaction);
    }

    border_destroy(proxy);
    yabai_proxy_end_proc(border, wid);
  }
  if (border) pthread_mutex_unlock(&border->mutex);
}

static void yabai_message(CFMachPortRef port, void* data, CFIndex size, void* context) {
  if (!mach_message_has_header(data, size)) return;
  struct mach_message* message = data;
  if (mach_message_has_payload(message, size)) {
    struct payload {
      uint32_t event;
      uint32_t count;
      uint32_t proxy_wid[512];
      uint32_t real_wid[512];
    };

    if (message->descriptor.size == sizeof(struct payload)) {
      struct payload* payload = message->descriptor.address;
      // count is attacker-controlled; the wid arrays are fixed at 512, so clamp
      // before indexing to avoid reading past the payload.
      uint32_t count = payload->count > 512 ? 512 : payload->count;
      if (payload->event == 1325) {
        for (uint32_t i = 0; i < count; i++) {
          yabai_proxy_begin(context,
                            payload->proxy_wid[i],
                            payload->real_wid[i]  );
        }
      } else if (payload->event == 1326) {
        for (uint32_t i = 0; i < count; i++) {
          yabai_proxy_end(context,
                          payload->proxy_wid[i],
                          payload->real_wid[i]  );
        }
      }
    }
  }
  mach_msg_destroy(&message->header);
}

static inline void yabai_register_mach_port(struct table* windows) {
  mach_listen(YABAI_PORT_NAME, 1, yabai_message, windows);
}
#endif
