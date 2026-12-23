// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include <stdlib.h>
#include "border.h"
#include "hashtable.h"

void windows_update_inactive(struct table* windows);
void windows_update_active(struct table* windows);
void windows_update_all(struct table* windows);
void windows_update_notifications(struct table* windows);

void windows_hide_all(struct table* windows);
void windows_window_update(struct table* windows, uint32_t wid);
void windows_window_refresh(struct table* windows, uint32_t wid);
void windows_window_hide(struct table* windows, uint32_t wid);
void windows_window_unhide(struct table* windows, uint32_t wid);
void windows_window_move(struct table* windows, uint32_t wid);
bool windows_window_create(struct table* windows, uint32_t wid, uint64_t sid);
bool windows_window_destroy(struct table* windows, uint32_t wid, uint64_t sid);
void windows_track_pending_window(struct table* windows, uint32_t wid);
void windows_untrack_pending_window(struct table* windows, uint32_t wid);
void windows_mark_closing(uint32_t wid);
void windows_clear_closing(uint32_t wid);

void windows_add_existing_windows(struct table* windows);
uint32_t windows_active_window_id(int cid);
void windows_cleanup_orphaned_borders(struct table* windows);
void windows_draw_borders_on_current_spaces(struct table* windows);
void windows_determine_and_focus_active_window(struct table* windows);
void windows_recreate_all_borders(struct table* windows);

void windows_resolve_pin(struct border* border);
void windows_forget_pin(uint32_t wid);

void windows_cancel_focus_retry(void);
