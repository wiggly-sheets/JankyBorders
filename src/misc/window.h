#pragma once
#include "extern.h"
#include "helpers.h"
#include "space.h"

#define WINDOW_TAG_DOCUMENT      (1ULL << 0)
#define WINDOW_TAG_FLOATING      (1ULL << 1)
#define WINDOW_TAG_ATTACHED      (1ULL << 7)
#define WINDOW_TAG_STICKY        (1ULL << 11)
#define WINDOW_TAG_IGNORES_CYCLE (1ULL << 18)
#define WINDOW_TAG_MODAL         (1ULL << 31)

static inline bool window_is_valid(uint32_t wid) {
  int cid = SLSMainConnectionID();
  int wid_cid = 0;
  return SLSGetWindowOwner(cid, wid, &wid_cid) == kCGErrorSuccess;
}

static inline bool window_suitable(CFTypeRef iterator) {
  uint64_t tags = SLSWindowIteratorGetTags(iterator);
  uint64_t attributes = SLSWindowIteratorGetAttributes(iterator);
  uint32_t parent_wid = SLSWindowIteratorGetParentID(iterator);
  if (parent_wid != 0
      || !((attributes & 0x2) || (tags & 0x400000000000000))
      || (tags & WINDOW_TAG_ATTACHED)) {
    return false;
  }

  // Some normal application windows (including Mail, iTerm, and Ghostty variants)
  // opt out of system window cycling and set WINDOW_TAG_IGNORES_CYCLE. Keep real
  // document windows, and use that tag only to reject transient floating/modal
  // UI (e.g., IDE tooltips and quick-add overlays).
  if (tags & WINDOW_TAG_DOCUMENT) {
    return true;
  }

  return (tags & WINDOW_TAG_FLOATING)
         && (tags & WINDOW_TAG_MODAL)
         && !(tags & WINDOW_TAG_IGNORES_CYCLE);
}

typedef bool sls_window_scan_callback(int cid, CFTypeRef iterator, void* ctx);

// The caller keeps ownership of spaces. Returns the listed window count,
// or -1 when SkyLight returned no window list. Callback false stops.
static inline int sls_foreach_window(int cid,
                                    uint32_t owner,
                                    CFArrayRef spaces,
                                    sls_window_scan_callback* callback,
                                    void* ctx) {
  if (!callback) return -1;
  uint64_t set_tags = 1;
  uint64_t clear_tags = 0;
  CFArrayRef window_list = SLSCopyWindowsWithOptionsAndTags(cid,
                                                            owner,
                                                            spaces,
                                                            0x2,
                                                            &set_tags,
                                                            &clear_tags);
  if (!window_list) return -1;
  int listed = (int)CFArrayGetCount(window_list);
  if (listed == 0) {
    CFRelease(window_list);
    return 0;
  }
  CFTypeRef query = SLSWindowQueryWindows(cid, window_list, 0x0);
  CFRelease(window_list);
  if (!query) return listed;
  CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
  CFRelease(query);
  if (!iterator) return listed;
  while (SLSWindowIteratorAdvance(iterator)) {
    if (!callback(cid, iterator, ctx)) break;
  }
  CFRelease(iterator);
  return listed;
}

static bool get_front_window_scan_callback(int cid,
                                           CFTypeRef iterator,
                                           void* ctx) {
  (void)cid;
  if (!window_suitable(iterator)) return true;
  *(uint32_t*)ctx = SLSWindowIteratorGetWindowID(iterator);
  return false;
}

static inline uint64_t window_tags(int cid, uint32_t wid) {
  uint64_t tags = 0;
  CFArrayRef window_ref = cfarray_of_cfnumbers(&wid,
                                               sizeof(uint32_t),
                                               1,
                                               kCFNumberSInt32Type);
  CFTypeRef query = SLSWindowQueryWindows(cid, window_ref, 0x0);
  if (query) {
    CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
    if (iterator
        && SLSWindowIteratorGetCount(iterator) > 0
        && SLSWindowIteratorAdvance(iterator)     ) {
      tags = SLSWindowIteratorGetTags(iterator);
    }
    if (iterator) CFRelease(iterator);
    CFRelease(query);
  }
  CFRelease(window_ref);
  return tags;
}

static inline uint32_t get_front_window(int cid) {
  uint32_t wid = 0;
  uint64_t active_sid = get_active_space_id(cid);
  debug("Active space id: %d\n", active_sid);

  ProcessSerialNumber psn;
  _SLPSGetFrontProcess(&psn);
  int target_cid;
  SLSGetConnectionIDForPSN(cid, &psn, &target_cid);

  CFArrayRef space_list_ref = cfarray_of_cfnumbers(&active_sid,
                                                   sizeof(uint64_t),
                                                   1,
                                                   kCFNumberSInt64Type);

  int listed = sls_foreach_window(cid,
                                  target_cid,
                                  space_list_ref,
                                  get_front_window_scan_callback,
                                  &wid);
  if (listed == 0) debug("Empty window list\n");
  CFRelease(space_list_ref);
  return wid;
}

static inline uint64_t window_space_id(int cid, uint32_t wid) {
  uint64_t sid = 0;

  CFArrayRef window_list_ref = cfarray_of_cfnumbers(&wid,
                                                    sizeof(uint32_t),
                                                    1,
                                                    kCFNumberSInt32Type);

  CFArrayRef space_list_ref = SLSCopySpacesForWindows(cid,
                                                      0x7,
                                                      window_list_ref);


  if (space_list_ref) {
    int count = CFArrayGetCount(space_list_ref);
    if (count > 0) {
      CFNumberRef id_ref = (CFNumberRef)CFArrayGetValueAtIndex(space_list_ref,
                                                               0             );
      CFNumberGetValue(id_ref, CFNumberGetType(id_ref), &sid);
    }
    CFRelease(space_list_ref);
  }
  CFRelease(window_list_ref);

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

static inline int window_level(int cid, uint32_t wid) {
  CFArrayRef target_ref = cfarray_of_cfnumbers(&wid,
                                               sizeof(uint32_t),
                                               1,
                                               kCFNumberSInt32Type );

  CFTypeRef query = SLSWindowQueryWindows(cid, target_ref, 0x0);
  CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
  int level = 0;
  if (iterator && SLSWindowIteratorAdvance(iterator)) {
    level = SLSWindowIteratorGetLevel(iterator);
  }
  if (iterator) CFRelease(iterator);

  CFRelease(query);
  CFRelease(target_ref);

  return level;
}

static inline void window_send_to_space(int cid, uint32_t wid, uint64_t sid) {
  if (!wid || !sid) return;
  CFArrayRef window_list = cfarray_of_cfnumbers(&wid,
                                                sizeof(uint32_t),
                                                1,
                                                kCFNumberSInt32Type);
  if (window_list) {
    SLSMoveWindowsToManagedSpace(cid, window_list, sid);
    CFRelease(window_list);
  }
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
  uint32_t id;
  CFTypeRef frame_region = NULL;
  uint64_t set_tags = (1ULL << 1) | (1ULL << 9);
  uint64_t clear_tags = 0;

  CGSNewRegionWithRect(&frame, &frame_region);
  assert(frame_region != NULL);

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
                                          &id,
                                          NULL                    );
    SLSSetWindowAlpha(cid, id, 0.f);
    CFRelease(empty_region);
  } else {
    SLSNewWindow(cid,
                 kCGBackingStoreBuffered,
                 -9999,
                 -9999,
                 frame_region,
                 &id                     );
  }
  CFRelease(frame_region);

  uint32_t wid = id;
  assert(wid != 0);

  SLSSetWindowResolution(cid, wid, hidpi ? 2.0f : 1.0f);
  SLSSetWindowTags(cid, wid, &set_tags, 64);
  SLSClearWindowTags(cid, wid, &clear_tags, 64);
  SLSSetWindowOpacity(cid, wid, 0);
  window_disable_shadow(wid);

  return wid;
}
