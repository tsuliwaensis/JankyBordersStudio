// SPDX-License-Identifier: GPL-3.0-only
//
// Based on JankyBorders by Felix Kratz and upstream contributors.
// Modified by RHPT, November 2026 (JankyBorders Studio fork).
//
// This file is part of JankyBorders Studio and is licensed under the
// GNU General Public License v3.0. See LICENSE for details.

#pragma once
#include "extern.h"
#include "sys/stat.h"
#include "ApplicationServices/ApplicationServices.h"
#include <libgen.h>
#include <mach-o/dyld.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static inline OSStatus get_focus_process_psn(ProcessSerialNumber* psn) {
  memset(psn, 0, sizeof(*psn));
  OSStatus err = _SLPSGetFrontProcess(psn);
  if (err == noErr && (psn->highLongOfPSN != 0 || psn->lowLongOfPSN != 0)) {
    return noErr;
  }
  return err ? err : -1;
}

#define DELAY_ASYNC_EXEC_ON_MAIN_THREAD(delay, code) {\
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay) * NSEC_PER_USEC),\
                 dispatch_get_main_queue(), ^{\
    code\
  });\
}

static inline void debug(const char* message, ...) {
#ifdef DEBUG
  va_list va;
  va_start(va, message);
  vprintf(message, va);
  va_end(va);
#endif
}

static inline void error(const char* message, ...) {
  va_list va;
  va_start(va, message);
  vfprintf(stderr, message, va);
  va_end(va);
  exit(EXIT_FAILURE);
}

static inline bool file_exists(const char* filename) {
  struct stat buffer;
  if (stat(filename, &buffer) != 0) return false;
  if (buffer.st_mode & S_IFDIR) return false;
  return true;
}

static inline bool file_setx(const char* filename) {
  struct stat buffer;
  if (stat(filename, &buffer) != 0) return false;
  bool is_executable = buffer.st_mode & S_IXUSR;
  if (!is_executable && chmod(filename, S_IXUSR | buffer.st_mode) != 0) {
    return false;
  }
  return true;
}

static inline void execute_config_file(const char* name, const char* filename) {
  char *home = getenv("HOME");
  if (!home) return;

  uint64_t len_check = (uint64_t)strlen(home) + strlen(name) + strlen(filename) + 256;
  size_t size = (size_t)len_check;
  char path[size];
  snprintf(path, size, "%s/.config/%s/%s", home, name, filename);
  if (!file_exists(path)) {
    snprintf(path, size, "%s/.%s", home, filename);
    if (!file_exists(path)) {
      debug("No config file found...\n");
      return;
    };
  }

  if (!file_setx(path)) {
    printf("[!] Failed to make config at '%s' executable...\n", path);
    return;
  }

  signal(SIGCHLD, SIG_IGN);
  signal(SIGPIPE, SIG_IGN);

  int pid = fork();
  if (pid !=  0) return;

  alarm(60);
  char exec_buf[PATH_MAX];
  uint32_t exec_buf_size = sizeof(exec_buf);
  if (_NSGetExecutablePath(exec_buf, &exec_buf_size) == 0) {
    char resolved_buf[PATH_MAX];
    const char* target_exec = realpath(exec_buf, resolved_buf) ? resolved_buf : exec_buf;
    char dir_buf[PATH_MAX];
    snprintf(dir_buf, sizeof(dir_buf), "%s", target_exec);
    char* bin_dir = dirname(dir_buf);
    if (bin_dir) {
      const char* old_path = getenv("PATH");
      if (old_path && *old_path) {
        size_t new_len = strlen(bin_dir) + 1 + strlen(old_path) + 1;
        char* new_path = malloc(new_len);
        if (new_path) {
          snprintf(new_path, new_len, "%s:%s", bin_dir, old_path);
          setenv("PATH", new_path, 1);
          free(new_path);
        }
      } else {
        setenv("PATH", bin_dir, 1);
      }
    }
  }
  execl(path, path, (char*)NULL);
  execl("/bin/sh", "sh", path, (char*)NULL);
  exit(EXIT_FAILURE);
}

static inline CFArrayRef cfarray_of_cfnumbers(const void* values, size_t size, CFIndex count, CFNumberType type) {
  if (count < 0 || (count && (!values || !size || (size_t)count > SIZE_MAX / size))) return NULL;
  if (count == 0) return CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);

  CFNumberRef local[16];
  CFNumberRef* numbers = count <= 16 ? local : calloc((size_t)count, sizeof(*numbers));
  if (!numbers) return NULL;

  CFIndex used = 0;
  for (; used < count; ++used) {
    numbers[used] = CFNumberCreate(NULL, type, (const char*)values + size * (size_t)used);
    if (!numbers[used]) break;
  }
  CFArrayRef array = NULL;
  if (used == count) {
    array = CFArrayCreate(NULL, (const void**)numbers, count, &kCFTypeArrayCallBacks);
  }
  for (CFIndex i = 0; i < used; ++i) CFRelease(numbers[i]);
  if (numbers != local) free(numbers);
  return array;
}
