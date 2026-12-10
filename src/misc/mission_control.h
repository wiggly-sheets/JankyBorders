#pragma once

#include "../windows.h"
#include <libproc.h>
#include <CoreGraphics/CoreGraphics.h>

#define MISSION_CONTROL_OWNER          "WindowManager"
#define MISSION_CONTROL_MAX_BACKDROPS  16
#define MISSION_CONTROL_DEFAULT_BACKDROP_LEVEL 19
#define MISSION_CONTROL_EVENT_BURST_COUNT 3
#define MISSION_CONTROL_EVENT_BURST_SECONDS 0.5

extern bool g_mission_control_active;
extern struct table g_windows;

static uint32_t g_mc_backdrops[MISSION_CONTROL_MAX_BACKDROPS];
static int g_mc_backdrop_count = 0;
// Level 19 is the level used by the original upstream implementation, but it
// is not stable across macOS 27 builds. Learn it from the first credible
// WindowManager window that covers an entire active display, then require that
// level for any additional untracked backdrops.
static int g_mc_backdrop_level = MISSION_CONTROL_DEFAULT_BACKDROP_LEVEL;
static bool g_mc_backdrop_level_learned = false;
static uint32_t g_mc_level_candidates[MISSION_CONTROL_EVENT_BURST_COUNT];
static int g_mc_level_candidate_count = 0;
static CFAbsoluteTime g_mc_level_candidate_time = 0;
static CFAbsoluteTime g_mc_last_space_change = 0;

static int mission_control_find_backdrop(uint32_t wid);

// Resolves a window's owner process name. When debug_label is non-NULL, each
// failure stage logs one line under that label; the tiny-bounds recognizer
// passes NULL and stays silent, as before.
static bool mc_owner_proc_name(int cid, uint32_t wid, const char *debug_label,
                               char *name, size_t size) {
  int wid_cid = 0;
  if (SLSGetWindowOwner(cid, wid, &wid_cid) != kCGErrorSuccess || !wid_cid) {
    if (debug_label) debug("%s %u: no owner connection\n", debug_label, wid);
    return false;
  }
  pid_t pid = 0;
  if (SLSConnectionGetPID(wid_cid, &pid) != kCGErrorSuccess || !pid) {
    if (debug_label) debug("%s %u: no owner pid\n", debug_label, wid);
    return false;
  }
  if (proc_name(pid, name, size) <= 0) {
    if (debug_label) {
      debug("%s %u: unresolved owner pid %d\n", debug_label, wid, pid);
    }
    return false;
  }
  return true;
}

static bool mission_control_is_backdrop(int cid, uint32_t wid) {
  char name[PROC_PIDPATHINFO_MAXSIZE] = {0};
  if (!mc_owner_proc_name(cid, wid, "MC candidate", name, sizeof(name))) {
    return false;
  }

  CGRect bounds = CGRectNull;
  SLSGetWindowBounds(cid, wid, &bounds);
  bool covers_display = mission_control_covers_display(bounds);

  int level = window_level(cid, wid);
  debug("MC candidate %u: owner=%s level=%d bounds=%.0f,%.0f %.0fx%.0f covers=%d\n",
        wid,
        name,
        level,
        bounds.origin.x,
        bounds.origin.y,
        bounds.size.width,
        bounds.size.height,
        covers_display);
  if (strcmp(name, MISSION_CONTROL_OWNER) != 0 || !covers_display) return false;
  int tracked_backdrop = mission_control_find_backdrop(wid);
  if (tracked_backdrop >= 0 || !g_mc_backdrop_level_learned) {
    g_mc_backdrop_level = level;
    g_mc_backdrop_level_learned = true;
  }
  if (level != g_mc_backdrop_level) return false;

  return true;
}

static int mission_control_find_backdrop(uint32_t wid) {
  for (int i = 0; i < g_mc_backdrop_count; ++i) {
    if (g_mc_backdrops[i] == wid) return i;
  }
  return -1;
}

static bool mission_control_window_manager_with_tiny_bounds(int cid,
                                                             uint32_t wid) {
  char name[PROC_PIDPATHINFO_MAXSIZE] = {0};
  if (!mc_owner_proc_name(cid, wid, NULL, name, sizeof(name))
      || strcmp(name, MISSION_CONTROL_OWNER) != 0) {
    return false;
  }
  CGRect bounds = CGRectNull;
  if (SLSGetWindowBounds(cid, wid, &bounds) != kCGErrorSuccess) return false;
  return bounds.size.width <= 1.0 && bounds.size.height <= 1.0;
}

// Mission Control audition poll (mission_control_backdrop_on_screen):
// deliberately loose — any surface at least half the largest display in
// both dimensions counts as "Mission Control is up". Identifying the
// actual backdrop is stricter: mission_control_covers_display().
static bool mission_control_display_covered(CGRect bounds) {
  uint32_t count = 0;
  if (CGGetActiveDisplayList(0, NULL, &count) != kCGErrorSuccess || count == 0) {
    return false;
  }
  CGDirectDisplayID displays[16];
  if (count > 16) count = 16;
  if (CGGetActiveDisplayList(count, displays, &count) != kCGErrorSuccess) {
    return false;
  }

  CGSize largest = CGSizeZero;
  for (uint32_t i = 0; i < count; ++i) {
    CGRect display = CGDisplayBounds(displays[i]);
    if (display.size.width > largest.width) largest.width = display.size.width;
    if (display.size.height > largest.height) largest.height = display.size.height;
  }
  return largest.width > 0 && largest.height > 0
      && bounds.size.width >= largest.width * 0.5
      && bounds.size.height >= largest.height * 0.5;
}

// Polls the window server instead of trusting SkyLight's create, destroy, and
// level events. On macOS 27 those events are not reliable for WindowManager's
// Mission Control surfaces. A full-screen layer-19 WindowManager window is the
// same signal MenuTitle uses, and it only appears while Mission Control is up.
static bool mission_control_backdrop_on_screen(void) {
  CFArrayRef windows = CGWindowListCopyWindowInfo(
      kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
      kCGNullWindowID);
  if (!windows) return false;

  bool found = false;
  CFIndex count = CFArrayGetCount(windows);
  for (CFIndex i = 0; i < count && !found; ++i) {
    CFDictionaryRef window =
        (CFDictionaryRef)CFArrayGetValueAtIndex(windows, i);
    CFNumberRef layer_ref =
        (CFNumberRef)CFDictionaryGetValue(window, kCGWindowLayer);
    CFStringRef owner_ref =
        (CFStringRef)CFDictionaryGetValue(window, kCGWindowOwnerName);
    CFDictionaryRef bounds_ref =
        (CFDictionaryRef)CFDictionaryGetValue(window, kCGWindowBounds);
    if (!layer_ref || !owner_ref || !bounds_ref) continue;

    int layer = 0;
    if (!CFNumberGetValue(layer_ref, kCFNumberIntType, &layer)) continue;
    if (layer != MISSION_CONTROL_DEFAULT_BACKDROP_LEVEL
        && (!g_mc_backdrop_level_learned || layer != g_mc_backdrop_level)) {
      continue;
    }
    if (CFStringCompare(owner_ref, CFSTR(MISSION_CONTROL_OWNER), 0)
        != kCFCompareEqualTo) {
      continue;
    }

    CGRect bounds = CGRectZero;
    if (!CGRectMakeWithDictionaryRepresentation(bounds_ref, &bounds)) continue;
    if (mission_control_display_covered(bounds)) found = true;
  }

  CFRelease(windows);
  return found;
}

static void mission_control_enter() {
  if (g_mission_control_active) return;
  g_mission_control_active = true;
  debug("Mission Control Enter\n");
  windows_hide_all_borders(&g_windows);
}

static void mission_control_track_backdrop(uint32_t wid) {
  if (mission_control_find_backdrop(wid) >= 0
      || g_mc_backdrop_count >= MISSION_CONTROL_MAX_BACKDROPS) {
    return;
  }
  g_mc_backdrops[g_mc_backdrop_count++] = wid;
}

void windows_mission_control_window_created(int cid, uint32_t wid) {
  if (!mission_control_is_backdrop(cid, wid)) return;

  mission_control_track_backdrop(wid);
  debug("Mission Control Enter (backdrop %d)\n", wid);
  mission_control_enter();
}

// On some macOS 27 builds WindowManager's Mission Control surfaces have zero
// bounds and never emit usable create events. They instead appear as four
// distinct level-change events in one short burst. Treat only that exact,
// owner-verified signature as a fallback; normal WindowManager UI does not
// satisfy both the geometry and burst constraints.
void windows_mission_control_window_observed(int cid, uint32_t wid) {
  windows_mission_control_window_created(cid, wid);
  if (g_mission_control_active
      || !mission_control_window_manager_with_tiny_bounds(cid, wid)) {
    return;
  }

  CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
  // A space switch also creates transient tiny WindowManager surfaces. Do
  // not read that burst as Mission Control; the poll still catches a real
  // backdrop if one appears.
  if (now - g_mc_last_space_change <= MISSION_CONTROL_EVENT_BURST_SECONDS) {
    return;
  }
  if (now - g_mc_level_candidate_time > MISSION_CONTROL_EVENT_BURST_SECONDS) {
    g_mc_level_candidate_count = 0;
  }
  g_mc_level_candidate_time = now;

  for (int i = 0; i < g_mc_level_candidate_count; ++i) {
    if (g_mc_level_candidates[i] == wid) return;
  }
  if (g_mc_level_candidate_count >= MISSION_CONTROL_EVENT_BURST_COUNT) return;
  g_mc_level_candidates[g_mc_level_candidate_count++] = wid;
  if (g_mc_level_candidate_count < MISSION_CONTROL_EVENT_BURST_COUNT) return;

  for (int i = 0; i < g_mc_level_candidate_count; ++i) {
    mission_control_track_backdrop(g_mc_level_candidates[i]);
  }
  g_mc_level_candidate_count = 0;
  debug("Mission Control Enter (WindowManager event burst)\n");
  mission_control_enter();
}

void windows_mission_control_window_destroyed(int cid, uint32_t wid) {
  if (mission_control_find_backdrop(wid) < 0) return;

  // SkyLight also emits destroy while a backdrop moves between spaces. Only
  // remove it after verifying that the underlying window really no longer
  // exists.
  windows_mission_control_prune(cid);
  // WindowManager often keeps a stale owner record briefly after emitting the
  // destroy event. Recheck promptly instead of waiting for a focus change or
  // the one-second watchdog.
  for (uint64_t delay_ms = 50; delay_ms <= 500; delay_ms += 100) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                                 (int64_t)delay_ms * NSEC_PER_MSEC),
                   dispatch_get_main_queue(), ^{
      windows_mission_control_prune(cid);
    });
  }
}

static void mission_control_refresh_borders(void) {
  windows_draw_borders_on_current_spaces(&g_windows);
  windows_determine_and_focus_active_window(&g_windows);
  // A border hidden here may already have been the focused one, so the focus
  // path above would leave it ordered out. Reorder without forcing a redraw,
  // or the retries flash the border on every pass.
  windows_update_visibility(&g_windows);
}

static void mission_control_exit() {
  g_mission_control_active = false;
  debug("Mission Control Exit\n");
  // Windows are often not ordered back in yet when the exit is detected, and
  // no later event may arrive. Retry the refresh so the focused border appears
  // without requiring a window switch.
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 50ull * NSEC_PER_MSEC),
                 dispatch_get_main_queue(), ^{
    mission_control_refresh_borders();
  });
  for (uint64_t delay_ms = 150; delay_ms <= 650; delay_ms += 150) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                                 (int64_t)delay_ms * NSEC_PER_MSEC),
                   dispatch_get_main_queue(), ^{
      if (!g_mission_control_active) mission_control_refresh_borders();
    });
  }
}

void windows_mission_control_note_space_change(void) {
  g_mc_last_space_change = CFAbsoluteTimeGetCurrent();
  g_mc_level_candidate_count = 0;
}

void windows_mission_control_poll(void) {
  if (mission_control_backdrop_on_screen()) {
    if (!g_mission_control_active) {
      g_mc_backdrop_count = 0;
      mission_control_enter();
    }
    return;
  }
  if (g_mission_control_active) {
    g_mc_backdrop_count = 0;
    mission_control_exit();
  }
}

void windows_mission_control_prune(int cid) {
  if (!g_mission_control_active || !g_mc_backdrop_count) return;

  int kept = 0;
  for (int i = 0; i < g_mc_backdrop_count; ++i) {
    uint32_t wid = g_mc_backdrops[i];
    int wid_cid = 0;
    if (SLSGetWindowOwner(cid, wid, &wid_cid) == kCGErrorSuccess && wid_cid) {
      g_mc_backdrops[kept++] = wid;
    }
  }
  g_mc_backdrop_count = kept;
  if (g_mc_backdrop_count) return;
  // Keep the borders hidden while the poll still sees the Mission Control
  // shield. WindowManager can drop a tracked window during the open animation.
  if (mission_control_backdrop_on_screen()) return;

  mission_control_exit();
}
