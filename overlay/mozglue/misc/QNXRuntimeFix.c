/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

/*
 * Runtime fix for bb10-cxx20 (Clang 19.1.7) on BlackBerry 10 / QNX Neutrino.
 *
 * libclang_rt.builtins-armv7.a in bb10-cxx20 is compiled for bare-metal
 * armv7-none-eabi, where __clear_cache() jumps unconditionally to abort().
 * Linking this strong definition before libclang_rt overrides it with QNX
 * Neutrino's msync(MS_INVALIDATE_ICACHE) followed by an ARMv7 ISB barrier.
 */

#include <stddef.h>
#include <stdint.h>
#include <sys/mman.h>

void __clear_cache(void* start, void* end) {
  uintptr_t s = (uintptr_t)start;
  uintptr_t e = (uintptr_t)end;
  if (e > s) {
    const uintptr_t kPageMask = (uintptr_t)4096 - 1;
    uintptr_t aligned_start = s & ~kPageMask;
    uintptr_t aligned_end = (e + kPageMask) & ~kPageMask;
    msync((void*)aligned_start, aligned_end - aligned_start,
          MS_SYNC | MS_INVALIDATE_ICACHE);
  }
  __asm__ __volatile__("isb" ::: "memory");
}
