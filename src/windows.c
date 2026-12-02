#include "windows.h"
#include "hashtable.h"
#include "border.h"
#include "misc/ax.h"
#include "misc/mission_control.h"
#include <QuartzCore/QuartzCore.h>
#include <CoreFoundation/CoreFoundation.h>
#ifdef ADAPTIVE_COLOR_ENABLED
#include "adaptive_lifecycle.h"
#include "edge_sampler.h"
#include <time.h>
#endif
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <libproc.h>

extern pid_t g_pid;
extern struct settings g_settings;
extern struct table g_windows;

static int windows_space_window_count(int cid, uint64_t sid);

#define ADAPTIVE_FOCUS_DEBOUNCE_MS UINT64_C(80)
#define ADAPTIVE_RESIZE_DEBOUNCE_MS UINT64_C(150)
#define ADAPTIVE_RETRY_DELAY_MS UINT64_C(250)
#define ADAPTIVE_MIN_CAPTURE_INTERVAL_MS UINT64_C(250)
#define ADAPTIVE_COLOR_CONFIRM_DELAY_MS UINT64_C(250)
#define ADAPTIVE_NS_PER_MS UINT64_C(1000000)

#ifdef ADAPTIVE_COLOR_ENABLED

static struct adaptive_pending_capture adaptive_pending;
static struct adaptive_pending_capture adaptive_in_flight_request;
static uint64_t adaptive_generation;
static uint64_t adaptive_serial;
static uint64_t adaptive_last_capture_start_ns;
static bool adaptive_capture_in_flight;
static bool adaptive_attempts_disabled;

static const struct adaptive_color_palette* windows_adaptive_palette(
    enum adaptive_color_mode mode) {
  switch (mode) {
    case ADAPTIVE_COLOR_MODE_ACTIVE:
      return &ADAPTIVE_COLOR_PALETTE_BLACK_WHITE;
    case ADAPTIVE_COLOR_MODE_FOCUS:
      return &ADAPTIVE_COLOR_PALETTE_FOCUS;
    case ADAPTIVE_COLOR_MODE_OFF:
      return NULL;
  }
  return NULL;
}

static uint64_t windows_adaptive_now_ns(void) {
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
  return (uint64_t)now.tv_sec * UINT64_C(1000000000)
         + (uint64_t)now.tv_nsec;
}

static uint64_t windows_adaptive_add_ms(uint64_t now, uint64_t delay_ms) {
  uint64_t delay = delay_ms * ADAPTIVE_NS_PER_MS;
  return now > UINT64_MAX - delay ? UINT64_MAX : now + delay;
}

static uint64_t windows_adaptive_next_generation(void) {
  adaptive_generation = adaptive_lifecycle_next_nonzero(adaptive_generation);
  return adaptive_generation;
}

static uint64_t windows_adaptive_next_serial(void) {
  adaptive_serial = adaptive_lifecycle_next_nonzero(adaptive_serial);
  return adaptive_serial;
}

static bool windows_adaptive_token_is_current(
    struct adaptive_capture_token token,
    struct border** current_border) {
  struct border* border = table_find(&g_windows, &token.wid);
  bool matches = border
                 && adaptive_capture_token_matches(
                     token,
                     border->target_wid,
                     border->adaptive_generation,
                     adaptive_color_mode_is_enabled(g_settings.adaptive_color),
                     border->focused,
                     border->is_destroyed);
  if (current_border) *current_border = matches ? border : NULL;
  return matches;
}

static void windows_adaptive_schedule_pump(uint64_t serial,
                                           uint64_t delay_ns);
static void windows_adaptive_schedule_border(struct border* border,
                                             uint64_t debounce_ms);

static void windows_adaptive_invalidate_border(struct border* border,
                                               bool clear_cache) {
  if (!border) return;
  border->adaptive_generation = windows_adaptive_next_generation();
  adaptive_pending_cancel_window(&adaptive_pending, border->target_wid);
  adaptive_color_switch_confirmation_reset(
      &border->adaptive_color_confirmation);
  if (clear_cache && border->adaptive_color_cache.valid_mask) {
    border->adaptive_color_cache.valid_mask = 0;
    border->needs_redraw = true;
  }
}

static void windows_adaptive_clear_all(struct table* windows) {
  adaptive_pending.valid = false;
  (void)windows_adaptive_next_serial();
  if (!windows || !windows->buckets) return;
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct border* border = bucket->value;
      if (border) {
        windows_adaptive_invalidate_border(border, true);
        if (border->focused) border_update(border, true);
      }
      bucket = bucket->next;
    }
  }
}

static void windows_adaptive_disable_attempts(const char* reason) {
  adaptive_attempts_disabled = true;
  fprintf(stderr,
          "[?] Borders: Adaptive color disabled until restart: %s. "
          "Grant Screen Recording permission to the terminal running borders, "
          "then restart borders.\n",
          reason);
  windows_adaptive_clear_all(&g_windows);
}

static bool windows_adaptive_is_transient(enum edge_sampler_status status) {
  return status == EDGE_SAMPLER_WINDOW_NOT_FOUND
         || status == EDGE_SAMPLER_CONTENT_UNAVAILABLE
         || status == EDGE_SAMPLER_CAPTURE_FAILED;
}

static void windows_adaptive_capture_complete(
    const struct edge_sampler_result* result,
    void* context) {
  (void)context;
  struct adaptive_pending_capture finished = adaptive_in_flight_request;
  adaptive_capture_in_flight = false;
  memset(&adaptive_in_flight_request, 0, sizeof(adaptive_in_flight_request));

  if (!result
      || result->wid != finished.token.wid
      || result->generation != finished.token.generation) {
    if (adaptive_pending.valid) {
      windows_adaptive_schedule_pump(adaptive_pending.serial, 0);
    }
    return;
  }

  struct border* border = NULL;
  bool current = windows_adaptive_token_is_current(finished.token, &border);
  if (current && result->status == EDGE_SAMPLER_CAPTURE_PERMISSION_DENIED) {
    windows_adaptive_disable_attempts("screen capture permission is not granted");
  } else if (current && result->status == EDGE_SAMPLER_UNSUPPORTED) {
    windows_adaptive_disable_attempts("ScreenCaptureKit is unavailable");
  } else if (current
             && result->status == EDGE_SAMPLER_OK
             && result->has_analysis
             && result->analysis_status == ADAPTIVE_COLOR_OK) {
    uint8_t next_mask = result->analysis.cache_mask
                        & (uint8_t)((1u << ADAPTIVE_COLOR_SIDE_COUNT) - 1u);
    bool commit_result = true;
    if (g_settings.adaptive_color == ADAPTIVE_COLOR_MODE_FOCUS) {
      struct adaptive_color_cache proposed = { .valid_mask = next_mask };
      memcpy(proposed.colors,
             result->analysis.colors,
             sizeof(proposed.colors));
      uint32_t current_color = 0;
      uint32_t proposed_color = 0;
      bool current_valid = adaptive_color_uniform_cache_color(
          &ADAPTIVE_COLOR_PALETTE_FOCUS,
          &border->adaptive_color_cache,
          &current_color);
      bool proposed_valid = adaptive_color_uniform_cache_color(
          &ADAPTIVE_COLOR_PALETTE_FOCUS,
          &proposed,
          &proposed_color);
      if (proposed_valid) {
        commit_result = adaptive_color_switch_confirmation_accept(
            &border->adaptive_color_confirmation,
            current_valid,
            current_color,
            proposed_color);
      } else {
        adaptive_color_switch_confirmation_reset(
            &border->adaptive_color_confirmation);
      }
    }

    if (!commit_result) {
      windows_adaptive_schedule_border(border,
                                       ADAPTIVE_COLOR_CONFIRM_DELAY_MS);
    } else {
      bool changed = next_mask != border->adaptive_color_cache.valid_mask;
      for (size_t side = 0; side < ADAPTIVE_COLOR_SIDE_COUNT; ++side) {
        uint8_t side_mask = ADAPTIVE_COLOR_SIDE_MASK(side);
        if ((next_mask & side_mask)
            && (!(border->adaptive_color_cache.valid_mask & side_mask)
                || border->adaptive_color_cache.colors[side]
                   != result->analysis.colors[side])) {
          changed = true;
        }
        if (next_mask & side_mask) {
          border->adaptive_color_cache.colors[side]
              = result->analysis.colors[side];
        }
      }
      border->adaptive_color_cache.valid_mask = next_mask;
      debug("Adaptive colors: %08x %08x %08x %08x mask=%u\n",
            border->adaptive_color_cache.colors[ADAPTIVE_COLOR_SIDE_TOP],
            border->adaptive_color_cache.colors[ADAPTIVE_COLOR_SIDE_RIGHT],
            border->adaptive_color_cache.colors[ADAPTIVE_COLOR_SIDE_BOTTOM],
            border->adaptive_color_cache.colors[ADAPTIVE_COLOR_SIDE_LEFT],
            next_mask);
      if (changed) {
        border->needs_redraw = true;
        border_update(border, true);
      }
    }
  } else if (current
             && windows_adaptive_is_transient(result->status)
             && finished.retry_count == 0
             && !adaptive_pending.valid) {
    uint64_t serial = windows_adaptive_next_serial();
    adaptive_pending_replace(
        &adaptive_pending,
        finished.token,
        serial,
        windows_adaptive_add_ms(windows_adaptive_now_ns(),
                                ADAPTIVE_RETRY_DELAY_MS),
        1);
    windows_adaptive_schedule_pump(serial,
                                   ADAPTIVE_RETRY_DELAY_MS
                                   * ADAPTIVE_NS_PER_MS);
  } else if (current
             && (windows_adaptive_is_transient(result->status)
                 || result->status == EDGE_SAMPLER_INVALID_IMAGE
                 || result->status == EDGE_SAMPLER_ANALYSIS_FAILED)) {
    adaptive_color_switch_confirmation_reset(
        &border->adaptive_color_confirmation);
    if (g_settings.adaptive_color != ADAPTIVE_COLOR_MODE_FOCUS
        && border->adaptive_color_cache.valid_mask) {
      border->adaptive_color_cache.valid_mask = 0;
      border->needs_redraw = true;
      border_update(border, true);
    }
  }

  if (adaptive_pending.valid) {
    windows_adaptive_schedule_pump(adaptive_pending.serial, 0);
  }
}

static void windows_adaptive_capture_pump(uint64_t serial) {
  if (!adaptive_pending.valid || adaptive_pending.serial != serial) return;
  if (!adaptive_color_mode_is_enabled(g_settings.adaptive_color)
      || adaptive_attempts_disabled) {
    adaptive_pending.valid = false;
    return;
  }
  if (adaptive_capture_in_flight) return;

  uint64_t now = windows_adaptive_now_ns();
  uint64_t earliest = adaptive_pending.ready_at_ns;
  if (adaptive_last_capture_start_ns) {
    uint64_t interval_end = windows_adaptive_add_ms(
        adaptive_last_capture_start_ns,
        ADAPTIVE_MIN_CAPTURE_INTERVAL_MS);
    if (interval_end > earliest) earliest = interval_end;
  }
  if (now < earliest) {
    windows_adaptive_schedule_pump(serial, earliest - now);
    return;
  }

  struct adaptive_pending_capture request = adaptive_pending;
  adaptive_pending.valid = false;
  struct border* border = NULL;
  if (!windows_adaptive_token_is_current(request.token, &border)) return;

  uint32_t fallback[ADAPTIVE_COLOR_SIDE_COUNT];
  struct settings* settings = border_get_settings(border);
  border_adaptive_fallback_colors(border,
                                  settings,
                                  &settings->active_window.layers[0],
                                  fallback);
  const struct adaptive_color_palette* palette = windows_adaptive_palette(
      g_settings.adaptive_color);
  if (!palette) return;
  debug("Adaptive capture mode=%d wid=%u\n",
        (int)g_settings.adaptive_color,
        request.token.wid);
  adaptive_capture_in_flight = true;
  adaptive_in_flight_request = request;
  adaptive_last_capture_start_ns = now;
  edge_sampler_capture(request.token.wid,
                       request.token.generation,
                       palette,
                       &border->adaptive_color_cache,
                       fallback,
                       windows_adaptive_capture_complete,
                       NULL);
}

static void windows_adaptive_schedule_pump(uint64_t serial,
                                           uint64_t delay_ns) {
  int64_t dispatch_delay = delay_ns > (uint64_t)INT64_MAX
                           ? INT64_MAX
                           : (int64_t)delay_ns;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, dispatch_delay),
                 dispatch_get_main_queue(), ^{
    windows_adaptive_capture_pump(serial);
  });
}

static void windows_adaptive_schedule_border(struct border* border,
                                             uint64_t debounce_ms) {
  if (!border
      || !adaptive_color_mode_is_enabled(g_settings.adaptive_color)
      || adaptive_attempts_disabled
      || !border->focused
      || border->is_destroyed) return;

  struct adaptive_capture_token token = {
    .wid = border->target_wid,
    .generation = windows_adaptive_next_generation(),
  };
  border->adaptive_generation = token.generation;
  uint64_t serial = windows_adaptive_next_serial();
  adaptive_pending_replace(
      &adaptive_pending,
      token,
      serial,
      windows_adaptive_add_ms(windows_adaptive_now_ns(), debounce_ms),
      0);
  windows_adaptive_schedule_pump(serial, debounce_ms * ADAPTIVE_NS_PER_MS);
}
#else
static void windows_adaptive_schedule_border(struct border* border,
                                             uint64_t debounce_ms) {
  (void)border;
  (void)debounce_ms;
}
#endif

// Loaded via dlsym in main.c
extern CFArrayRef (*JBSLSWindowIteratorGetCornerRadii)(CFTypeRef);

// macOS 27 composites Mission Control in WindowManager, which creates one
// full-display backdrop window per active display. WindowServer no longer hides
// third party overlays while Mission Control is open, so borders have to detect
// the backdrop themselves.
bool g_mission_control_active = false;

static bool windows_border_shimmer_enabled(struct border* border);

static char* window_copy_string(CFStringRef value) {
  if (!value || CFGetTypeID(value) != CFStringGetTypeID()) return NULL;
  CFIndex length = CFStringGetLength(value);
  CFIndex max_size = CFStringGetMaximumSizeForEncoding(length,
                                                       kCFStringEncodingUTF8);
  char* buffer = malloc(max_size + 1);
  if (!buffer) return NULL;
  if (!CFStringGetCString(value, buffer, max_size + 1, kCFStringEncodingUTF8)) {
    free(buffer);
    return NULL;
  }
  return buffer;
}

static char* window_copy_title(uint32_t wid, pid_t pid) {
  if (!ax_check_trust(true)) return NULL;
  AXUIElementRef app = AXUIElementCreateApplication(pid);
  if (!app) return NULL;

  CFArrayRef window_list = NULL;
  char* title = NULL;
  AXError error = AXUIElementCopyAttributeValue(app,
                                                kAXWindowsAttribute,
                                                (CFTypeRef*)&window_list);
  if (error == kAXErrorSuccess && window_list) {
    CFIndex count = CFArrayGetCount(window_list);
    for (CFIndex i = 0; i < count; ++i) {
      AXUIElementRef window = CFArrayGetValueAtIndex(window_list, i);
      if (!window) continue;

      uint32_t window_id = 0;
      _AXUIElementGetWindow(window, &window_id);
      if (window_id != wid) continue;

      CFStringRef title_ref = NULL;
      if (AXUIElementCopyAttributeValue(window,
                                        kAXTitleAttribute,
                                        (CFTypeRef*)&title_ref)
          == kAXErrorSuccess) {
        title = window_copy_string(title_ref);
      }
      if (title_ref) CFRelease(title_ref);
      break;
    }
  }

  if (window_list) CFRelease(window_list);
  CFRelease(app);
  return title;
}

static void app_name_lower(const char* name, char* out, size_t size) {
  size_t i = 0;
  for (; name && name[i] && i + 1 < size; ++i) {
    out[i] = (char)tolower((unsigned char)name[i]);
  }
  out[i] = '\0';
}

// A filter may name the app by its bundle display name ("Affinity Photo 2")
// while the window owner process is "AffinityPhoto2".
static void app_bundle_name_lower(pid_t pid, char* out, size_t size) {
  out[0] = '\0';
  char path[PROC_PIDPATHINFO_MAXSIZE];
  if (proc_pidpath(pid, path, sizeof(path)) <= 0) return;
  char* app = strstr(path, ".app");
  if (!app) return;
  app[4] = '\0';
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(
      NULL, (const UInt8*)path, strlen(path), true);
  if (!url) return;
  CFBundleRef bundle = CFBundleCreate(NULL, url);
  CFRelease(url);
  if (!bundle) return;
  CFStringRef name = CFBundleGetValueForInfoDictionaryKey(
      bundle, CFSTR("CFBundleDisplayName"));
  if (!name) {
    name = CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("CFBundleName"));
  }
  if (name) {
    CFStringGetCString(name, out, (CFIndex)size, kCFStringEncodingUTF8);
  }
  CFRelease(bundle);
  for (char* c = out; *c; ++c) *c = (char)tolower((unsigned char)*c);
}

static struct app_rule* app_rule_find(struct table* list,
                                      const char* app_name,
                                      pid_t pid) {
  char lower[PROC_PIDPATHINFO_MAXSIZE];
  app_name_lower(app_name, lower, sizeof(lower));
  struct app_rule* rule = table_find(list, lower);
  if (rule) return rule;
  char display[512];
  app_bundle_name_lower(pid, display, sizeof(display));
  return display[0] ? table_find(list, display) : NULL;
}

static bool app_allowed(struct settings* settings,
                        char* app_name,
                        uint32_t wid,
                        pid_t pid) {
  char* title = NULL;
  // Title rules are inert without accessibility permission: dropping every
  // border because the title cannot be read would be worse than not filtering.
  bool title_access = ax_check_trust(true);

  if (settings->whitelist_enabled) {
    struct app_rule* rule = app_rule_find(&settings->whitelist, app_name, pid);
    if (!rule) return false;
    if (!rule->match_all_windows && title_access) {
      title = window_copy_title(wid, pid);
      if (!app_rule_matches(rule, title)) {
        free(title);
        return false;
      }
    }
  }

  if (settings->blacklist_enabled) {
    struct app_rule* rule = app_rule_find(&settings->blacklist, app_name, pid);
    if (rule) {
      if (rule->match_all_windows) {
        free(title);
        return false;
      }
      if (title_access) {
        if (!title) title = window_copy_title(wid, pid);
        if (app_rule_matches(rule, title)) {
          free(title);
          return false;
        }
      }
    }
  }

  free(title);
  return true;
}

static uint32_t windows_active_window_id(int cid) {
  static bool warned = false;
  // A launch agent has no Accessibility grant until the user adds it, and
  // ax_get_front_window() exits on that. Fall back instead of dying.
  if (g_settings.ax_focus && ax_check_trust(true)) return ax_get_front_window(cid);
  if (g_settings.ax_focus && !warned) {
    warned = true;
    fprintf(stderr, "[!] Borders: ax_focus needs Accessibility permission; "
                    "using the window server front window.\n");
  }
  return get_front_window(cid);
}

static void windows_remove_all_except(struct table* windows, uint32_t wid) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket** bucket = &windows->buckets[i];
    while (*bucket) {
      struct bucket* current = *bucket;
      struct border* border = current->value;
      if (border && border->target_wid != wid) {
        *bucket = current->next;
        free(current->key);
        free(current);
        --windows->count;
        border_destroy(border);
      } else {
        bucket = &current->next;
      }
    }
  }
  windows_update_notifications(windows);
}

bool windows_window_create(struct table* windows, uint32_t wid, uint64_t sid) {
  bool window_created = false;
  int cid = SLSMainConnectionID();
  int wid_cid = 0;
  SLSGetWindowOwner(cid, wid, &wid_cid);

  pid_t pid = 0;
  SLSConnectionGetPID(wid_cid, &pid);
  static char pid_name_buffer[PROC_PIDPATHINFO_MAXSIZE];
  proc_name(pid, pid_name_buffer, sizeof(pid_name_buffer));

  if (!g_settings.enabled
      || pid == g_pid
      || g_settings.border_style == BORDER_STYLE_NONE
      || !app_allowed(&g_settings, pid_name_buffer, wid, pid)) return false;
  if (g_settings.active_only && wid != windows_active_window_id(cid)) return false;

  CFArrayRef target_ref = cfarray_of_cfnumbers(&wid,
                                               sizeof(uint32_t),
                                               1,
                                               kCFNumberSInt32Type);

  if (!target_ref) return false;

  CFTypeRef query = SLSWindowQueryWindows(cid, target_ref, 0x0);
  if (query) {
    CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
    if (iterator && SLSWindowIteratorGetCount(iterator) > 0) {
      if (SLSWindowIteratorAdvance(iterator)) {
        if (window_suitable(iterator)) {
          struct border* border = table_find(windows, &wid);
          if (!border) {
            border = border_create();
            table_add(windows, &wid, border);
            window_created = true;
          }

          double detected_radius = BORDER_DEFAULT_RADIUS;

          // Determine window corner radius
          if (JBSLSWindowIteratorGetCornerRadii) {
            CFArrayRef radii_ref = JBSLSWindowIteratorGetCornerRadii(iterator);
            if (radii_ref && CFArrayGetCount(radii_ref) > 0) {
              CFNumberRef value = CFArrayGetValueAtIndex(radii_ref, 0);
              if (!CFNumberGetValue(value,
                                    kCFNumberFloat64Type,
                                    &detected_radius)) {
                detected_radius = BORDER_DEFAULT_RADIUS;
              }
            }
            if (radii_ref) CFRelease(radii_ref);
          }
          border_set_detected_radius(border, detected_radius);
          border->target_wid = wid;
          border->sid = sid;
          // Decide before the first draw so a one-window Space never flashes a border.
          border->hidden_single_window = g_settings.hide_single_window
            && windows_space_has_single_window_for_sid(sid);
          if (g_settings.active_only) border->focused = true;
          else border->focused = (wid == windows_active_window_id(cid));
          border_invalidate_props(border);
          if (!border->hidden_single_window) border_update(border, false);
          if (settings_continuous_animation_enabled(border_get_settings(border))) animation_start_ticker();
          windows_update_notifications(windows);
        }
      }
    }
    if (iterator) CFRelease(iterator);
    CFRelease(query);
  }
  CFRelease(target_ref);

  if (window_created) {
    windows_adaptive_schedule_border(table_find(windows, &wid), 0);
  }

  return window_created;
}

static void windows_remove_all(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        border_destroy(border);
      }
      bucket = bucket->next;
    }
  }
  table_clear(windows);
  windows_update_notifications(windows);
}

void windows_recreate_all_borders(struct table* windows) {
  windows_remove_all(windows);
  windows_add_existing_windows(windows);
}

void windows_note_space_change(void) {
  windows_mission_control_note_space_change();
}

void windows_update_all(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border) {
          border_invalidate_props(border);
          border->needs_redraw = true;
          border_update(border, false);
        }
      }
      bucket = bucket->next;
    }
  }
}

// Reorder borders back in without forcing a content redraw. Used after
// Mission Control, where borders were only ordered out.
void windows_update_visibility(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border) border_update(border, false);
      }
      bucket = bucket->next;
    }
  }
}

void windows_update_active(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border && border->focused) {
          border->needs_redraw = true;
          border_update(border, false);
        }
      }
      bucket = bucket->next;
    }
  }
}

void windows_update_inactive(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border && !border->focused) {
          border->needs_redraw = true;
          border_update(border, false);
        }
      }
      bucket = bucket->next;
    }
  }
}

void windows_window_update(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) {
    border_update(border, false);
    windows_adaptive_schedule_border(border, ADAPTIVE_RESIZE_DEBOUNCE_MS);
  }
}

static void windows_cancel_border_animation(struct border* border) {
  border->animating = false;
  border->anim_mode = 0;
  border->anim_duration = 0.0f;
  border->anim_origin_override = false;
  border->anim_alpha = 1.0f;
}

static float windows_border_frame_offset(const struct settings* settings) {
  return settings->border_position == BORDER_POSITION_INSIDE
         ? 0.0f
         : -border_max_extent(settings) - BORDER_PADDING;
}

static bool windows_border_shimmer_enabled(struct border* border) {
  struct settings* settings = border_get_settings(border);
  return border->focused
         ? settings->shimmer_color_count >= 2
         : settings->inactive_shimmer_color_count >= 2;
}

// One timer drives every fading border at display refresh, instead of one
// 120 Hz dispatch source per border.
static dispatch_source_t g_fade_ticker;
static struct table* g_fade_windows;

static void windows_fade_tick(void) {
  bool active = false;
  struct table* windows = g_fade_windows;
  if (!windows) return;
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct border* border = bucket->value;
      if (border && border->fade_timer) {
        border_update(border, false);
        if (border->fade_timer) active = true;
      }
      bucket = bucket->next;
    }
  }

  if (!active && g_fade_ticker) {
    dispatch_source_cancel(g_fade_ticker);
    dispatch_release(g_fade_ticker);
    g_fade_ticker = NULL;
  }
}

static void windows_fade_start(struct table* windows, struct border* border) {
  if (border->fade_timer) return;
  g_fade_windows = windows;
  if (!g_fade_ticker) {
    g_fade_ticker = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,
                                           0,
                                           0,
                                           dispatch_get_main_queue());
    if (!g_fade_ticker) return;
    dispatch_source_set_timer(g_fade_ticker,
                              dispatch_time(DISPATCH_TIME_NOW, 0),
                              NSEC_PER_SEC / 60,
                              NSEC_PER_MSEC);
    dispatch_source_set_event_handler(g_fade_ticker, ^{
      windows_fade_tick();
    });
    dispatch_resume(g_fade_ticker);
  }
  border->fade_timer = g_fade_ticker;
}

static bool windows_window_focus_with_mouse_state(struct table* windows,
                                                  uint32_t wid,
                                                  bool mouse_down) {
  struct border* old_focus = NULL;
  struct border* new_focus = NULL;

  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border->focused) old_focus = border;
        if (border->target_wid == wid && !border->focused) new_focus = border;
      }
      bucket = bucket->next;
    }
  }

  struct settings* new_settings = new_focus
                                  ? border_get_settings(new_focus)
                                  : NULL;
  struct settings* old_settings = old_focus ? border_get_settings(old_focus) : NULL;
  if (new_settings
      && (new_settings->animation != 0
          || (old_settings && old_settings->inactive_animation != 0))
      && old_focus
      && !mouse_down) {
    CFTimeInterval now = CACurrentMediaTime();
    for (int i = 0; i < windows->capacity; ++i) {
      struct bucket* bucket = windows->buckets[i];
      while (bucket) {
        struct border* border = bucket->value;
        if (border && border->focused && border != new_focus) {
          windows_cancel_border_animation(border);
          border->focused = false;
          border->needs_redraw = true;
          if (new_settings->fade_duration > 0.0f) {
            border->anim_start = now;
            windows_fade_start(windows, border);
          }
          if (old_settings->inactive_animation) {
            border->animating = true;
            border->anim_mode = old_settings->inactive_animation;
            border->anim_start = now;
            border->anim_duration = old_settings->animation_duration;
            border->anim_alpha = 1.0f;
          } else {
            border_update(border, false);
          }
        }
        bucket = bucket->next;
      }
    }

    windows_cancel_border_animation(new_focus);
    new_focus->focused = true;
    new_focus->animating = new_settings->animation != 0;
    new_focus->anim_mode = new_settings->animation;
    new_focus->anim_start = now;
    new_focus->anim_duration = new_settings->animation_duration;
    new_focus->anim_alpha = new_focus->animating ? 0.0f : 1.0f;
    if (new_settings->fade_duration > 0.0f) windows_fade_start(windows, new_focus);

    if (new_settings->animation & ANIM_SLIDE) {
      CGRect old_bounds, new_bounds;
      CGError old_bounds_error = SLSGetWindowBounds(old_focus->cid,
                                                    old_focus->target_wid,
                                                    &old_bounds);
      CGError new_bounds_error = SLSGetWindowBounds(new_focus->cid,
                                                    new_focus->target_wid,
                                                    &new_bounds);
      if (old_bounds_error == kCGErrorSuccess
          && new_bounds_error == kCGErrorSuccess) {
        float old_offset = windows_border_frame_offset(old_settings);
        float new_offset = windows_border_frame_offset(new_settings);
        old_bounds = CGRectInset(old_bounds, old_offset, old_offset);
        new_bounds = CGRectInset(new_bounds, new_offset, new_offset);
        new_focus->anim_start_origin = old_bounds.origin;
        new_focus->anim_end_origin = new_bounds.origin;
        new_focus->anim_current_origin = new_focus->anim_start_origin;
        new_focus->anim_origin_override = true;
      }
    }

    new_focus->needs_redraw = true;
    if (!new_focus->animating) border_update(new_focus, false);
    animation_start_ticker();
    return true;
  }

  bool found_window = false;
  bool shimmer_enabled = false;
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value) {
        struct border* border = bucket->value;
        if (border->focused && border->target_wid != wid) {
          windows_cancel_border_animation(border);
          border->focused = false;
          border->needs_redraw = true;
          border_invalidate_props(border);
          struct settings* s = border_get_settings(border);
          if (s->fade_duration > 0.0f) {
            CFTimeInterval now = CACurrentMediaTime();
            border->anim_start = now;
            windows_fade_start(windows, border);
          }
          border_update(border, false);
        }

        if (!border->focused && border->target_wid == wid) {
          windows_cancel_border_animation(border);
          border->focused = true;
          border->needs_redraw = true;
          border_invalidate_props(border);
          struct settings* s = border_get_settings(border);
          if (s->fade_duration > 0.0f) {
            CFTimeInterval now = CACurrentMediaTime();
            border->anim_start = now;
            windows_fade_start(windows, border);
          }
          // Focus gain can drop the host to NONE: destroy the inactive
          // companion synchronously so no dim lingers through debounce.
          border_update(border, false);
        }

        if (border->target_wid == wid) found_window = true;
        if (settings_continuous_animation_enabled(border_get_settings(border))) shimmer_enabled = true;
      }
      bucket = bucket->next;
    }
  }

  if (shimmer_enabled) animation_start_ticker();

  if (found_window && new_focus) {
    windows_adaptive_schedule_border(new_focus, ADAPTIVE_FOCUS_DEBOUNCE_MS);
  }

  return found_window;
}

void windows_window_refresh(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) {
    border_invalidate_props(border);
    border_update(border, false);
  }
}

static bool windows_window_focus(struct table* windows, uint32_t wid) {
  bool mouse_down = CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState,
                                             kCGMouseButtonLeft);
  return windows_window_focus_with_mouse_state(windows, wid, mouse_down);
}

void windows_window_move(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) border_move(border);
}

void windows_window_hide(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) border_hide(border);
}

void windows_window_unhide(struct table* windows, uint32_t wid) {
  struct border* border = table_find(windows, &wid);
  if (border) {
    border_unhide(border);
    windows_adaptive_schedule_border(border, 0);
  }
}

bool windows_window_destroy(struct table* windows, uint32_t wid, uint32_t sid) {
  struct border* border = table_find(windows, &wid);
  if (border && (border->sid == sid || border->sticky || sid == 0)) {
    table_remove(windows, &wid);
    border_destroy(border);
    windows_update_notifications(windows);
    return true;
  }
  return false;
}

void windows_update_notifications(struct table* windows) {
  size_t window_count = 0;

  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket *bucket = windows->buckets[i];
    while (bucket) {
      if (bucket->value && window_count < INT_MAX) {
        ++window_count;
      } else if (bucket->value) {
        fprintf(stderr,
                "[!] Borders: Too many windows to register notifications\n");
        return;
      }
      bucket = bucket->next;
    }
  }

  uint32_t* window_list = NULL;
  size_t notification_count = 0;
  if (window_count > 0) {
    window_list = malloc(window_count * sizeof(uint32_t));
    if (!window_list) {
      fprintf(stderr,
              "[!] Borders: Failed to allocate window notification list\n");
      return;
    }

    for (int i = 0; i < windows->capacity; ++i) {
      struct bucket *bucket = windows->buckets[i];
      while (bucket) {
        if (bucket->value) {
          if (notification_count == window_count) {
            free(window_list);
            fprintf(stderr,
                    "[!] Borders: Window list changed while registering"
                    " notifications\n");
            return;
          }
          window_list[notification_count++] = *(uint32_t *)bucket->key;
        }
        bucket = bucket->next;
      }
    }
  }

  int cid = SLSMainConnectionID();
  SLSRequestNotificationsForWindows(cid,
                                    window_list,
                                    (int)notification_count);
  free(window_list);
}

void windows_determine_and_focus_active_window(struct table* windows) {
  int cid = SLSMainConnectionID();
  uint32_t front_wid = windows_active_window_id(cid);

  debug("Front window: %d\n", front_wid);
  if (!windows_window_focus(windows, front_wid)) {
    debug("Taking slow window focus path: %d\n", front_wid);
    if (front_wid && windows_window_create(windows,
                                           front_wid,
                                           window_space_id(cid, front_wid))) {
      windows_window_focus(windows, front_wid);
    }
  }
  if (g_settings.active_only) windows_remove_all_except(windows, front_wid);
}

void windows_hide_all_borders(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct border* border = bucket->value;
      if (border) border_hide(border);
      bucket = bucket->next;
    }
  }
}

#ifdef DEBUG

// Empty when the window has no resolvable owning process.
static void debug_window_owner_name(int cid, uint32_t wid, char* out) {
  out[0] = '\0';
  int wid_cid = 0;
  if (SLSGetWindowOwner(cid, wid, &wid_cid) != kCGErrorSuccess || !wid_cid) return;
  pid_t pid = 0;
  if (SLSConnectionGetPID(wid_cid, &pid) != kCGErrorSuccess || !pid) return;
  proc_name(pid, out, PROC_PIDPATHINFO_MAXSIZE);
}

// Diagnostic only, no filtering. The seeded level 19 came from the upstream fix
// and has never matched a window on this macOS 27 build, so the old 13..20 sweep
// could not distinguish "backdrop is elsewhere" from "the query returned
// nothing". Print everything and let the owner name, the level and the MATCH
// marker say where the backdrop actually is.
static void debug_dump_near_level(int cid, CFArrayRef spaces, const char* label) {
  uint64_t set_tags = 1;
  uint64_t clear_tags = 0;
  CFArrayRef window_list = SLSCopyWindowsWithOptionsAndTags(cid,
                                                             0,
                                                             spaces,
                                                             0x2,
                                                             &set_tags,
                                                             &clear_tags );
  if (!window_list) {
    printf(" [%s END list=NULL query=NULL iter=0 wm=0]", label);
    return;
  }

  long listed = (long)CFArrayGetCount(window_list);
  CFTypeRef query = listed > 0 ? SLSWindowQueryWindows(cid, window_list, 0x0)
                               : NULL;
  CFTypeRef iterator = query ? SLSWindowQueryResultCopyWindows(query) : NULL;
  long iterated = 0;
  int wm_count = 0;

  while (iterator && SLSWindowIteratorAdvance(iterator)) {
    int level = SLSWindowIteratorGetLevel(iterator);
    uint32_t wid = SLSWindowIteratorGetWindowID(iterator);
    char owner[PROC_PIDPATHINFO_MAXSIZE];
    debug_window_owner_name(cid, wid, owner);
    // Flag WindowManager's windows whatever their level: if the backdrop sits at
    // 3 or 27 this is the only thing in the log that points at it.
    bool is_wm = *owner && (strcmp(owner, MISSION_CONTROL_OWNER) == 0
                            || (strcasestr(owner, "Window")
                                && strcasestr(owner, "Manager")      ));
    if (is_wm) ++wm_count;
    CGRect bounds = CGRectNull;
    SLSGetWindowBounds(cid, wid, &bounds);
    if (is_wm) {
      printf(" [%s %u lvl=%d %s %.0f,%.0f %.0fx%.0f WM]",
             label,
             wid,
             level,
             owner,
             bounds.origin.x,
             bounds.origin.y,
             bounds.size.width,
             bounds.size.height);
    }
    ++iterated;
  }

  // Every stage reports its count, so an empty result names the call that broke
  // instead of looking like "no windows in range". wm=0 with a healthy list
  // means the backdrop is not owned by WindowManager either.
  if (query) {
    printf(" [%s END list=%ld query=%d iter=%ld wm=%d]",
           label,
           listed,
           SLSWindowIteratorGetCount(iterator),
           iterated,
           wm_count);
  } else {
    printf(" [%s END list=%ld query=NULL iter=%ld wm=%d]",
           label,
           listed,
           iterated,
           wm_count);
  }

  if (iterator) CFRelease(iterator);
  if (query) CFRelease(query);
  CFRelease(window_list);

  // Third pass removed: SLSCopyWindowsWithOptionsAndTags with empty spaces
  // array crashes SkyLight internally. The space-filtered query above is
  // the only safe sweep.
}

void windows_debug_dump_mission_control_candidates(int cid) {
  CFArrayRef displays = SLSCopyManagedDisplays(cid);
  if (!displays) {
    printf(" [mc-scan END displays=NULL]\n");
    return;
  }

  uint32_t count = CFArrayGetCount(displays);
  uint64_t spaces[count];
  for (uint32_t i = 0; i < count; ++i) {
    spaces[i] = SLSManagedDisplayGetCurrentSpace(
        cid, CFArrayGetValueAtIndex(displays, i));
  }
  CFRelease(displays);

  CFArrayRef space_list = cfarray_of_cfnumbers(spaces,
                                                sizeof(uint64_t),
                                                count,
                                                kCFNumberSInt64Type);
  if (space_list) {
    debug_dump_near_level(cid, space_list, "mc-scan");
    printf("\n");
    CFRelease(space_list);
  }
}

#endif

void windows_draw_borders_on_current_spaces(struct table* windows) {
  debug("Space Change: Consistency check\n");
  if (g_mission_control_active && g_settings.hide_on_mc) return;
  int cid = SLSMainConnectionID();
  // Settle the single-window rule before borders are updated, so switching to a
  // one-window Space hides them instead of drawing them once first.
  windows_apply_single_window_rule(windows);
  if (g_settings.active_only) {
    windows_determine_and_focus_active_window(windows);
    windows_apply_single_window_rule(windows);
    return;
  }

  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct border* border = bucket->value;
      if (border
          && !border->sticky
          && !is_space_visible(cid, border->sid)) {
        border_hide(border);
      }
      bucket = bucket->next;
    }
  }

  CFArrayRef displays = SLSCopyManagedDisplays(cid);
  uint32_t space_count = CFArrayGetCount(displays);
  uint64_t space_list[space_count];

  for (int i = 0; i < space_count; i++) {
    space_list[i] = SLSManagedDisplayGetCurrentSpace(cid,
                                          CFArrayGetValueAtIndex(displays, i));
  }

  CFRelease(displays);

  CFArrayRef space_list_ref = cfarray_of_cfnumbers(space_list,
                                                   sizeof(uint64_t),
                                                   space_count,
                                                   kCFNumberSInt64Type);

  uint64_t set_tags = 1;
  uint64_t clear_tags = 0;
  CFArrayRef window_list = SLSCopyWindowsWithOptionsAndTags(cid,
                                                            0,
                                                            space_list_ref,
                                                            0x2,
                                                            &set_tags,
                                                            &clear_tags    );

  if (window_list) {
    CFTypeRef query = SLSWindowQueryWindows(cid, window_list, 0x0);
    if (query) {
      CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
      if (iterator) {
        while(SLSWindowIteratorAdvance(iterator)) {
          if (window_suitable(iterator)) {
            uint32_t wid = SLSWindowIteratorGetWindowID(iterator);
            struct border* border = table_find(windows, &wid);
            if (border) {
              border_invalidate_props(border);
              border_update(border, false);
            }
            else {
              debug("Creating Missing Window: %d\n", wid);
              windows_window_create(windows, wid, window_space_id(cid, wid));
            }
          }
        }
        CFRelease(iterator);
      }
      CFRelease(query);
    }
    CFRelease(window_list);
  }
  CFRelease(space_list_ref);

  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct border* border = bucket->value;
      if (border && border->focused) {
        windows_adaptive_schedule_border(border, 0);
      }
      bucket = bucket->next;
    }
  }
  windows_apply_single_window_rule(windows);
}

void windows_cleanup_orphaned_borders(struct table* windows) {
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct bucket* next = bucket->next;
      struct border* border = bucket->value;
      if (border && !window_is_valid(border->target_wid)) {
        debug("Cleaning up orphaned border for window: %d\n",
              border->target_wid);
        table_remove(windows, &border->target_wid);
        border_destroy(border);
      }
      bucket = next;
    }
  }
}

// Active-only keeps a border for the focused window alone, so the border table
// cannot tell how many windows share its Space. Ask SkyLight instead.
static int windows_space_window_count(int cid, uint64_t sid) {
  CFArrayRef space_list = cfarray_of_cfnumbers(&sid,
                                               sizeof(sid),
                                               1,
                                               kCFNumberSInt64Type);
  if (!space_list) return 0;
  uint64_t set_tags = 1;
  uint64_t clear_tags = 0;
  CFArrayRef windows_ref = SLSCopyWindowsWithOptionsAndTags(cid,
                                                            0,
                                                            space_list,
                                                            0x2,
                                                            &set_tags,
                                                            &clear_tags);
  CFRelease(space_list);
  if (!windows_ref) return 0;
  CFTypeRef query = SLSWindowQueryWindows(cid, windows_ref, 0x0);
  CFRelease(windows_ref);
  if (!query) return 0;
  CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);
  CFRelease(query);
  if (!iterator) return 0;

  int count = 0;
  while (SLSWindowIteratorAdvance(iterator)) {
    if (!window_suitable(iterator)) continue;
    uint32_t wid = SLSWindowIteratorGetWindowID(iterator);
    if (window_tags(cid, wid) & WINDOW_TAG_STICKY) continue;
    ++count;
  }
  CFRelease(iterator);
  return count;
}

// Count straight from SkyLight so a border can be hidden before it exists in
// the border table. Used when a window changes Space.
bool windows_space_has_single_window_for_sid(uint64_t sid) {
  return windows_space_window_count(SLSMainConnectionID(), sid) <= 1;
}

static bool windows_space_has_single_window(struct table* windows,
                                             struct border* target) {
  if (g_settings.active_only) {
    return windows_space_window_count(SLSMainConnectionID(), target->sid) <= 1;
  }
  int count = 0;
  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct border* border = bucket->value;
      if (border && !border->sticky && border->sid == target->sid) {
        if (++count > 1) return false;
      }
      bucket = bucket->next;
    }
  }
  return count <= 1;
}

// Borders are only helpful when a Space has more than one window to compare.
void windows_apply_single_window_rule(struct table* windows) {
  if (!windows || !g_settings.hide_single_window) return;

  // A closing window stays in the Space window list for a moment, so the
  // immediate count can still include it. Recheck once after the close.
  static bool recheck_scheduled;
  if (!recheck_scheduled) {
    recheck_scheduled = true;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC),
                   dispatch_get_main_queue(), ^{
      recheck_scheduled = false;
      windows_apply_single_window_rule(&g_windows);
    });
  }

  for (int i = 0; i < windows->capacity; ++i) {
    struct bucket* bucket = windows->buckets[i];
    while (bucket) {
      struct border* border = bucket->value;
      if (border && !border->sticky) {
        bool hide = windows_space_has_single_window(windows, border);
        if (hide != border->hidden_single_window) {
          border->hidden_single_window = hide;
          if (hide) border_hide(border);
          else border_update(border, false);
        }
      }
      bucket = bucket->next;
    }
  }
}

void windows_add_existing_windows(struct table* windows) {
  int cid = SLSMainConnectionID();
  if (g_settings.active_only) {
    windows_determine_and_focus_active_window(windows);
    windows_apply_single_window_rule(windows);
    return;
  }
  uint64_t* space_list = NULL;
  int space_count = 0;

  CFArrayRef display_spaces_ref = SLSCopyManagedDisplaySpaces(cid);
  if (display_spaces_ref) {
    int display_spaces_count = CFArrayGetCount(display_spaces_ref);
    for (int i = 0; i < display_spaces_count; ++i) {
      CFDictionaryRef display_ref
                               = CFArrayGetValueAtIndex(display_spaces_ref, i);
      CFArrayRef spaces_ref = CFDictionaryGetValue(display_ref,
                                                   CFSTR("Spaces"));
      int spaces_count = CFArrayGetCount(spaces_ref);

      space_list = (uint64_t*)realloc(space_list,
                                      sizeof(uint64_t)*(space_count
                                                        + spaces_count));

      for (int j = 0; j < spaces_count; ++j) {
        CFDictionaryRef space_ref = CFArrayGetValueAtIndex(spaces_ref, j);
        CFNumberRef sid_ref = CFDictionaryGetValue(space_ref, CFSTR("id64"));
        CFNumberGetValue(sid_ref,
                         CFNumberGetType(sid_ref),
                         space_list + space_count + j);
      }
      space_count += spaces_count;
    }
    CFRelease(display_spaces_ref);
  }

  uint64_t set_tags = 1;
  uint64_t clear_tags = 0;

  CFArrayRef space_list_ref = cfarray_of_cfnumbers(space_list,
                                                   sizeof(uint64_t),
                                                   space_count,
                                                   kCFNumberSInt64Type);

  CFArrayRef window_list_ref = SLSCopyWindowsWithOptionsAndTags(cid,
                                                                0,
                                                                space_list_ref,
                                                                0x2,
                                                                &set_tags,
                                                                &clear_tags  );
  if (window_list_ref) {
    int count = CFArrayGetCount(window_list_ref);
    if (count > 0) {
      CFTypeRef query = SLSWindowQueryWindows(cid, window_list_ref, 0x0);
      CFTypeRef iterator = SLSWindowQueryResultCopyWindows(query);

      while (SLSWindowIteratorAdvance(iterator)) {
        if (window_suitable(iterator)) {
          uint32_t wid = SLSWindowIteratorGetWindowID(iterator);
          windows_window_create(windows, wid, window_space_id(cid, wid));
        }
      }

      windows_update_notifications(windows);
      CFRelease(query);
      CFRelease(iterator);
    }
    CFRelease(window_list_ref);
  }
  CFRelease(space_list_ref);
  free(space_list);
  windows_apply_single_window_rule(windows);
}

bool mission_control_covers_display(CGRect bounds) {
  uint32_t display_count = 0;
  if (CGGetActiveDisplayList(0, NULL, &display_count) != kCGErrorSuccess
      || !display_count) {
    return false;
  }
  uint32_t displays[display_count];
  if (CGGetActiveDisplayList(display_count,
                             displays,
                             &display_count    ) != kCGErrorSuccess) {
    return false;
  }
  for (uint32_t i = 0; i < display_count; ++i) {
    if (CGRectEqualToRect(bounds, CGDisplayBounds(displays[i]))) return true;
  }
  return false;
}

