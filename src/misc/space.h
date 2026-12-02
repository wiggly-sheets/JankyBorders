#pragma once
#include "helpers.h"
#include <time.h>

static inline uint64_t get_active_space_id(int cid) {
  uint32_t count;
  CGGetActiveDisplayList(0, NULL, &count);

  CFStringRef uuid_ref;
  if (count == 1) {
    uint32_t did = 0;
    uint32_t count = 0;
    CGGetActiveDisplayList(1, &did, &count);
    if (count == 1) {
      CFUUIDRef uuid = CGDisplayCreateUUIDFromDisplayID(did);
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

// One display-list fetch serves every border update in a short window,
// instead of one fetch per border.
static inline bool is_space_visible(int cid, uint64_t sid) {
  enum { SPACE_CACHE_MAX = 16, SPACE_CACHE_MS = 5 };
  static struct {
    uint64_t fetched;
    int count;
    uint64_t spaces[SPACE_CACHE_MAX];
  } cache;

  uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
  if (!cache.fetched || now - cache.fetched > SPACE_CACHE_MS * NSEC_PER_MSEC) {
    cache.fetched = now;
    cache.count = 0;
    CFArrayRef displays = SLSCopyManagedDisplays(cid);
    if (displays) {
      int count = (int)CFArrayGetCount(displays);
      if (count > SPACE_CACHE_MAX) count = SPACE_CACHE_MAX;
      for (int i = 0; i < count; i++) {
        cache.spaces[i] = SLSManagedDisplayGetCurrentSpace(
            cid, (CFStringRef)CFArrayGetValueAtIndex(displays, i));
      }
      cache.count = count;
      CFRelease(displays);
    }
  }

  for (int i = 0; i < cache.count; i++) {
    if (cache.spaces[i] == sid) return true;
  }
  return false;
}
