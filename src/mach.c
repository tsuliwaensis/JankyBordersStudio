// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#include <bootstrap.h>
#include <CoreFoundation/CoreFoundation.h>
#include "mach.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

mach_port_t mach_get_bs_port(char* bs_name) {
  mach_port_name_t task = mach_task_self();

  mach_port_t bs_port = 0;
  if (task_get_special_port(task,
                            TASK_BOOTSTRAP_PORT,
                            &bs_port            ) != KERN_SUCCESS) {
    return 0;
  }

  mach_port_t port = 0;
  kern_return_t result = bootstrap_look_up(bs_port, bs_name, &port);
  mach_port_deallocate(task, bs_port);
  return result == KERN_SUCCESS ? port : MACH_PORT_NULL;
}

bool mach_send_message(mach_port_t port, void* message, uint32_t len) {
  if (!message || !port) return false;

  struct mach_message msg = { 0 };
  msg.header.msgh_remote_port = port;
  msg.header.msgh_bits = MACH_MSGH_BITS_SET(MACH_MSG_TYPE_COPY_SEND
                                            & MACH_MSGH_BITS_REMOTE_MASK,
                                            0,
                                            0,
                                            MACH_MSGH_BITS_COMPLEX       );

  msg.header.msgh_size = sizeof(struct mach_message);

  msg.msgh_descriptor_count = 1;
  msg.descriptor.address = message;
  msg.descriptor.size = len;
  msg.descriptor.copy = MACH_MSG_VIRTUAL_COPY;
  msg.descriptor.deallocate = false;
  msg.descriptor.type = MACH_MSG_OOL_DESCRIPTOR;

  return mach_msg(&msg.header,
           MACH_SEND_MSG | MACH_SEND_TIMEOUT,
           sizeof(struct mach_message),
           0,
           MACH_PORT_NULL,
           1000,
           MACH_PORT_NULL             ) == MACH_MSG_SUCCESS;
}

void mach_message_callback(CFMachPortRef port, void* data, CFIndex size, void* context) {
  if (!mach_message_has_header(data, size)) return;
  struct mach_server* mach_server = context;
  struct mach_message* message = data;
  if (mach_message_has_payload(message, size)) {
    mach_server->handler(message->descriptor.address, message->descriptor.size);
  }
  mach_msg_destroy(&message->header);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static bool mach_register_port(mach_port_t port, char* name) {
  mach_port_name_t task = mach_task_self();
  mach_port_t bs_port = 0;

  if (task_get_special_port(task,
                            TASK_BOOTSTRAP_PORT,
                            &bs_port) != KERN_SUCCESS) {
    return false;
  }

  kern_return_t result = bootstrap_register(bs_port, name, port);
  mach_port_deallocate(task, bs_port);
  return result == KERN_SUCCESS;
}
#pragma clang diagnostic pop

bool mach_listen(char* name, mach_port_msgcount_t queue_limit, CFMachPortCallBack callback, void* info) {
  ipc_space_t task = mach_task_self();
  mach_port_t port;
  mach_port_options_t options = {
    .flags = MPO_QLIMIT | MPO_INSERT_SEND_RIGHT,
    .mpl = { .mpl_qlimit = queue_limit }
  };
  if (mach_port_construct(task, &options, 0, &port) != KERN_SUCCESS) return false;

  CFMachPortContext context = { .info = info };
  CFRunLoopSourceRef source = NULL;
  CFMachPortRef listener = CFMachPortCreateWithPort(NULL, port, callback, &context, NULL);
  if (!listener) goto fail;
  source = CFMachPortCreateRunLoopSource(NULL, listener, 0);
  if (!source || !mach_register_port(port, name)) goto fail;

  CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopDefaultMode);
  CFRelease(source);
  CFRelease(listener);
  mach_port_deallocate(task, port); // The service keeps its receive right for its lifetime.
  return true;

fail:
  if (source) CFRelease(source);
  if (listener) {
    CFMachPortInvalidate(listener);
    CFRelease(listener);
  }
  mach_port_destruct(task, port, -1, 0);
  return false;
}

bool mach_server_begin(struct mach_server* server, mach_handler handler) {
  server->handler = handler;
  return mach_listen(BS_NAME, MACH_PORT_QLIMIT_LARGE, mach_message_callback, server);
}

// Bounded command codec adapted from qeesung/JankyBorders.
bool mach_encode_arguments(int count,
                           char** arguments,
                           void** payload,
                           uint32_t* payload_size) {
  if (!payload || !payload_size) return false;
  *payload = NULL;
  *payload_size = 0;
  if (count <= 0 || !arguments) return false;

  size_t size = 1;
  for (int i = 0; i < count; ++i) {
    if (!arguments[i] || arguments[i][0] == '\0') return false;
    size_t argument_length = strlen(arguments[i]);
    if (argument_length == SIZE_MAX) return false;
    size_t argument_size = argument_length + 1;
    if (argument_size > MACH_MESSAGE_MAX_PAYLOAD - size) return false;
    size += argument_size;
  }

  char* encoded = calloc(size, 1);
  if (!encoded) return false;

  char* cursor = encoded;
  for (int i = 0; i < count; ++i) {
    size_t argument_size = strlen(arguments[i]) + 1;
    memcpy(cursor, arguments[i], argument_size);
    cursor += argument_size;
  }

  *payload = encoded;
  *payload_size = (uint32_t)size;
  return true;
}

bool mach_decode_arguments(void* payload,
                           uint32_t payload_size,
                           char*** arguments,
                           int* count) {
  if (!arguments || !count) return false;
  *arguments = NULL;
  *count = 0;
  if (!payload || payload_size < 3
      || payload_size > MACH_MESSAGE_MAX_PAYLOAD) {
    return false;
  }

  char* cursor = payload;
  char* end = cursor + payload_size;
  size_t argument_count = 0;
  bool found_end = false;

  while (cursor < end) {
    char* terminator = memchr(cursor, '\0', (size_t)(end - cursor));
    if (!terminator) return false;
    if (terminator == cursor) {
      size_t trailing_size = (size_t)(end - (terminator + 1));
      // Releases before the bounded codec over-allocated one trailing byte per
      // argument. Accept exactly that legacy shape, but no arbitrary suffix.
      found_end = argument_count > 0
                  && (trailing_size == 0
                      || trailing_size == argument_count);
      if (!found_end) return false;
      for (char* byte = terminator + 1; byte < end; ++byte)
        if (*byte != '\0') return false;
      break;
    }
    if (argument_count == INT_MAX) return false;
    ++argument_count;
    cursor = terminator + 1;
  }

  if (!found_end) return false;
  char** decoded = calloc(argument_count, sizeof(char*));
  if (!decoded) return false;

  cursor = payload;
  for (size_t i = 0; i < argument_count; ++i) {
    decoded[i] = cursor;
    cursor += strlen(cursor) + 1;
  }

  *arguments = decoded;
  *count = (int)argument_count;
  return true;
}
