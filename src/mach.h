// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>
#include <stdbool.h>

#ifdef JB_TEST_NAMESPACE
#define BS_NAME JB_TEST_NAMESPACE ".borders"
#define YABAI_PORT_NAME JB_TEST_NAMESPACE ".jbevent"
#define STUDIO_PORT_NAME CFSTR(JB_TEST_NAMESPACE ".engine-status")
#else
#define BS_NAME "git.felix.borders"
#define YABAI_PORT_NAME "git.felix.jbevent"
#define STUDIO_PORT_NAME CFSTR("com.rhpt.JankyBordersStudio.engine-status")
#endif

struct mach_message {
  mach_msg_header_t header;
  mach_msg_size_t msgh_descriptor_count;
  mach_msg_ool_descriptor_t descriptor;
};

// PR-219: even mach_msg_destroy needs a complete header. Check the signed
// callback size before accessing any message fields or attempting cleanup.
static inline bool mach_message_has_header(const void* data, CFIndex size) {
  return data && size >= (CFIndex)sizeof(mach_msg_header_t);
}

// Both command and animation messages carry exactly one out-of-line buffer.
static inline bool mach_message_has_payload(const struct mach_message* message, CFIndex size) {
  return message && size == sizeof(*message)
      && message->header.msgh_size == sizeof(*message)
      && (message->header.msgh_bits & MACH_MSGH_BITS_COMPLEX)
      && message->msgh_descriptor_count == 1
      && message->descriptor.type == MACH_MSG_OOL_DESCRIPTOR
      && message->descriptor.address && message->descriptor.size;
}

#define MACH_HANDLER(name) void name(void* message, uint32_t len)
typedef MACH_HANDLER(mach_handler);

struct mach_server {
  mach_handler* handler;
};

mach_port_t mach_get_bs_port(char* bs_name);
bool mach_listen(char* name, mach_port_msgcount_t queue_limit, CFMachPortCallBack callback, void* info);
bool mach_server_begin(struct mach_server* mach_server, mach_handler handler);
bool mach_send_message(mach_port_t port, void* message, uint32_t len);

#define MACH_MESSAGE_MAX_PAYLOAD (1024U * 1024U)
bool mach_encode_arguments(int count,
                           char** arguments,
                           void** payload,
                           uint32_t* payload_size);
bool mach_decode_arguments(void* payload,
                           uint32_t payload_size,
                           char*** arguments,
                           int* count);
