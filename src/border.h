#pragma once
#include <pthread.h>
#include "misc/helpers.h"
#include "misc/window.h"
#include "misc/drawing.h"
#include "animation.h"
#include "hashtable.h"
#include "misc/app_rules.h"
#include "adaptive_color.h"

#define BORDER_ORDER_ABOVE 1
#define BORDER_ORDER_BELOW -1
#define BORDER_POSITION_OUTSIDE 0
#define BORDER_POSITION_INSIDE 1
#define BORDER_POSITION_AUTO 2

#define BORDER_INSET_LEFT   (1 << 0)
#define BORDER_INSET_RIGHT  (1 << 1)
#define BORDER_INSET_TOP    (1 << 2)
#define BORDER_INSET_BOTTOM (1 << 3)
#define BORDER_STYLE_ROUND  'r'
#define BORDER_STYLE_ROUND_UNIFORM 'u'
#define BORDER_STYLE_SQUARE 's'
#define BORDER_STYLE_NONE 'n'
#define BORDER_PADDING 8.0
#define BORDER_TSMN 3.27f
#define BORDER_DEFAULT_RADIUS 9
#define BACKGROUND_EVICTION_DELAY_SECONDS 10
#define SHIMMER_MAX_COLORS 16

#define ANIM_FADE   (1 << 0)
#define ANIM_RAMP   (1 << 1)
#define ANIM_SLIDE  (1 << 2)
#define ANIM_PULSE  (1 << 3)

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
#define BORDER_TSMW 52.f
#else
#define BORDER_TSMW 8.f
#endif

struct color_style {
  enum { COLOR_STYLE_GRADIENT, COLOR_STYLE_SOLID, COLOR_STYLE_MULTI } stype;
  bool glow;
  union {
    uint32_t color;
    struct gradient gradient;
    struct {
      uint32_t left;
      uint32_t top;
      uint32_t right;
      uint32_t bottom;
    } multi;
  };
};

struct border_appearance {
  uint32_t layer_count;
  struct color_style layers[2];
};

enum border_background_mode {
  BORDER_BACKGROUND_AUTO,
  BORDER_BACKGROUND_FORCE_BORDER,
  BORDER_BACKGROUND_FORCE_COMPANION,
};

enum border_window_state {
  BORDER_WINDOW_STATE_NONE,
  BORDER_WINDOW_STATE_STACK,
  BORDER_WINDOW_STATE_FLOATING,
  BORDER_WINDOW_STATE_BSP,
  BORDER_WINDOW_STATE_COUNT,
};

struct settings {
  bool enabled;
  uint32_t apply_to;

  struct border_appearance active_window;
  struct border_appearance inactive_window;
  struct color_style background;
  struct color_style active_background;
  struct color_style inactive_background;

  float border_width;
  float inner_border_width;
  float border_gap;
  float double_border_gap;
  float blur_radius;
  float active_blur_radius;
  float inactive_blur_radius;
  char border_style;
  bool hidpi;
  bool active_background_override;
  bool inactive_background_override;
  bool active_blur_override;
  bool inactive_blur_override;
  bool inactive_foreground;
  enum border_background_mode background_mode;
  bool force_cg;
  int border_order;
  int border_position;
  bool ax_focus;
  bool active_only;
  enum adaptive_color_mode adaptive_color;
  int animation;
  int inactive_animation;
  float animation_duration;
  enum animation_easing animation_easing;

  uint32_t shimmer_colors[SHIMMER_MAX_COLORS];
  uint32_t shimmer_color_count;
  uint32_t inactive_shimmer_colors[SHIMMER_MAX_COLORS];
  uint32_t inactive_shimmer_color_count;
  float shimmer_duration;
  float shimmer_fps;
  float fade_duration;
  uint32_t state_color[BORDER_WINDOW_STATE_COUNT];
  bool state_color_set[BORDER_WINDOW_STATE_COUNT];
  int window_state;

   bool blacklist_enabled;
   struct table blacklist;

   bool whitelist_enabled;
   struct table whitelist;

   bool owns_filter_tables;

   bool hide_on_mc;
   bool hide_single_window;
};

static inline bool settings_state_color_override(const struct settings* settings,
                                                 enum border_window_state state) {
  return state >= 0 && state < BORDER_WINDOW_STATE_COUNT
         && settings->state_color_set[state];
}

static inline uint32_t settings_state_color(const struct settings* settings,
                                            enum border_window_state state) {
  return state >= 0 && state < BORDER_WINDOW_STATE_COUNT
         ? settings->state_color[state]
         : 0;
}

static inline void settings_reset_filter_tables(struct settings* settings) {
  settings->blacklist = (struct table){};
  settings->whitelist = (struct table){};
  settings->owns_filter_tables = false;
}

static inline void settings_free_filter_values(struct table* table) {
  if (!table->buckets) return;
  for (int i = 0; i < table->capacity; ++i) {
    struct bucket* bucket = table->buckets[i];
    while (bucket) {
      app_rule_free((struct app_rule*)bucket->value);
      bucket = bucket->next;
    }
  }
}

static inline void settings_destroy(struct settings* settings) {
  if (!settings || !settings->owns_filter_tables) return;
  settings_free_filter_values(&settings->blacklist);
  settings_free_filter_values(&settings->whitelist);
  table_free(&settings->blacklist);
  table_free(&settings->whitelist);
  settings_reset_filter_tables(settings);
}

static inline void settings_init_filter_tables(struct settings* settings,
                                               int capacity,
                                               table_hash_func hash,
                                               table_compare_func cmp) {
  settings_destroy(settings);
  table_init(&settings->blacklist, capacity, hash, cmp);
  table_init(&settings->whitelist, capacity, hash, cmp);
  settings->owns_filter_tables = true;
}

static inline void settings_clone_filter_table(struct table* destination,
                                               const struct table* source) {
  *destination = (struct table){};
  if (!source->buckets || source->capacity <= 0) return;

  table_init(destination, source->capacity, source->hash, source->cmp);
  for (int i = 0; i < source->capacity; ++i) {
    struct bucket* bucket = source->buckets[i];
    while (bucket) {
      const char* key = bucket->key;
      struct app_rule* rule = app_rule_clone(bucket->value);
      _table_add(destination,
                 bucket->key,
                 (int)strlen(key) + 1,
                 rule);
      bucket = bucket->next;
    }
  }
}

static inline void settings_clone(struct settings* destination,
                                  const struct settings* source) {
  *destination = *source;
  settings_reset_filter_tables(destination);
  settings_clone_filter_table(&destination->blacklist, &source->blacklist);
  settings_clone_filter_table(&destination->whitelist, &source->whitelist);
  destination->owns_filter_tables = destination->blacklist.buckets
                                     || destination->whitelist.buckets;
}

static inline void settings_snapshot(struct settings* destination,
                                     const struct settings* source) {
  *destination = *source;
  destination->owns_filter_tables = false;
}

static inline void settings_move(struct settings* destination,
                                 struct settings* source) {
  if (destination == source) return;
  settings_destroy(destination);
  *destination = *source;
  settings_reset_filter_tables(source);
}

static inline void settings_replace(struct settings* destination,
                                    const struct settings* source) {
  if (destination == source) return;
  struct settings copy;
  settings_clone(&copy, source);
  settings_move(destination, &copy);
}

static inline void settings_take_filter_ownership(struct settings* settings) {
  if (settings->owns_filter_tables) return;
  struct settings copy;
  settings_clone(&copy, settings);
  *settings = copy;
}

static inline bool color_style_gradient_animated(const struct color_style* style) {
  return style->stype == COLOR_STYLE_GRADIENT
         && style->gradient.anim_mode != GRADIENT_ANIM_NONE;
}

static inline bool settings_shimmer_enabled(const struct settings* settings) {
  return settings->shimmer_color_count >= 2
         || settings->inactive_shimmer_color_count >= 2;
}

static inline bool settings_continuous_animation_enabled(const struct settings* settings) {
  if (settings_shimmer_enabled(settings)) return true;
  for (uint32_t i = 0; i < settings->active_window.layer_count; ++i) {
    if (color_style_gradient_animated(&settings->active_window.layers[i])) return true;
  }
  for (uint32_t i = 0; i < settings->inactive_window.layer_count; ++i) {
    if (color_style_gradient_animated(&settings->inactive_window.layers[i])) return true;
  }
  return false;
}

static inline float border_appearance_extent(const struct settings* settings,
                                             bool focused) {
  const struct border_appearance* appearance = focused
                                               ? &settings->active_window
                                               : &settings->inactive_window;
  if (appearance->layer_count < 2) return settings->border_width;
  return settings->border_width
         + settings->inner_border_width
         + settings->double_border_gap;
}

static inline float border_max_extent(const struct settings* settings) {
  return fmaxf(border_appearance_extent(settings, true),
               border_appearance_extent(settings, false));
}

static inline int border_effective_order(const struct settings* settings) {
  return settings->border_position == BORDER_POSITION_INSIDE
         ? BORDER_ORDER_ABOVE
         : settings->border_order;
}

static inline float border_layer_corner_radius(float base_radius,
                                               float center_offset) {
  return base_radius <= 0.0f ? 0.0f : base_radius + center_offset;
}

enum border_background_host {
  BORDER_BACKGROUND_NONE,
  BORDER_BACKGROUND_BORDER,
  BORDER_BACKGROUND_COMPANION,
};

static inline uint32_t border_background_color(const struct settings* settings,
                                               bool focused) {
  if (focused && settings->active_background_override) {
    return settings->active_background.color;
  }
  if (!focused && settings->inactive_background_override) {
    return settings->inactive_background.color;
  }
  return settings->background.color;
}

static inline float border_background_blur_radius(const struct settings* settings,
                                                  bool focused) {
  if (focused && settings->active_blur_override) {
    return settings->active_blur_radius;
  }
  if (!focused && settings->inactive_blur_override) {
    return settings->inactive_blur_radius;
  }
  return settings->blur_radius;
}

static inline bool border_background_visible(const struct settings* settings,
                                             bool focused) {
  return (border_background_color(settings, focused) & 0xff000000) != 0;
}

static inline enum border_background_host border_background_host(
    const struct settings* settings,
    bool focused) {
  // Blur without a visible fill leaves a transparent frosted surface:
  // an oversized halo with order=below or a target-sized box with
  // order=above. Gate on visibility so no such window exists.
  if (!border_background_visible(settings, focused)) {
    return BORDER_BACKGROUND_NONE;
  }
  if (!focused && settings->inactive_foreground) {
    return BORDER_BACKGROUND_COMPANION;
  }
  if (settings->background_mode == BORDER_BACKGROUND_FORCE_BORDER) {
    return BORDER_BACKGROUND_BORDER;
  }
  if (settings->background_mode == BORDER_BACKGROUND_FORCE_COMPANION) {
    return BORDER_BACKGROUND_COMPANION;
  }
  return border_effective_order(settings) == BORDER_ORDER_ABOVE
         ? BORDER_BACKGROUND_COMPANION
         : BORDER_BACKGROUND_BORDER;
}

// Defined in windows.c; declared here so the inline predicate can call it.
bool windows_space_has_single_window_for_sid(uint64_t sid);

static inline bool border_single_window_hidden(
    const struct settings* settings,
    uint64_t sid) {
  return settings->hide_single_window
         && windows_space_has_single_window_for_sid(sid);
}

static inline bool border_should_update_background_placement(
    bool has_background_window) {
  // Focus/reorder events can change the target stacking relation without
  // changing its frame. Re-apply placement so above/below blur stays attached.
  return has_background_window;
}

struct layer_border;

struct event_buffer {
  bool disable_coalescing;
  volatile bool is_coalescing;
  int64_t last_coalesce_attempt;
};

struct border {
  pthread_mutex_t mutex;
  int cid;

  bool focused;
  bool needs_redraw;
  bool too_small;
  bool sticky;
  bool hidden_single_window;
  unsigned auto_inset_edges;
  uint64_t adaptive_generation;
  struct adaptive_color_cache adaptive_color_cache;
  struct adaptive_color_switch_confirmation adaptive_color_confirmation;
  enum border_window_state window_state;
  uint64_t update_generation;

  // Level and sub level of the target window, refetched when stale_props is set
  bool stale_props;
  int level;
  int sub_level;

  bool tags_applied;
  bool applied_sticky;

  uint64_t sid;
  uint32_t wid;
  uint32_t target_wid;

  float radius;
  float inner_radius;

  CGPoint origin;
  CGRect frame;
  CGRect target_bounds;
  CGRect drawing_bounds;
  CGContextRef context;
  uint32_t border_blur_radius;

  uint32_t background_wid;
  CGContextRef background_context;
  CGRect background_frame;
  uint32_t background_color;
  uint32_t background_blur_radius;
  uint64_t background_eviction_token;

  struct nine_slice_cache nine_slice;

  bool use_layer;
  struct layer_border* layer;
  bool layer_failed;

  struct animation animation;
  struct event_buffer event_buffer;
  bool animating;
  int anim_mode;
  CFTimeInterval anim_start;
  float anim_duration;
  CGPoint anim_start_origin;
  CGPoint anim_end_origin;
  CGPoint anim_current_origin;
  bool anim_origin_override;
  float anim_alpha;
  float anim_stroke_width;
  CFTimeInterval shimmer_last_draw;
  CFTimeInterval gradient_last_draw;
  float focus_level;
  // Non-NULL while a fade runs; all fades share the timer in windows.c.
  dispatch_source_t fade_timer;

  bool is_proxy;
  bool is_destroyed;
  struct border* proxy;
  volatile uint32_t external_proxy_wid;

  bool has_override;
  struct settings setting_override;
};

static inline void border_set_detected_radius(struct border* border,
                                              double detected_radius) {
  if (detected_radius < 0) detected_radius = BORDER_DEFAULT_RADIUS;

  bool nearly_square = detected_radius <= 1;
  border->radius = nearly_square ? 0.0f : (float)detected_radius;
  border->inner_radius = nearly_square
                         ? BORDER_TSMN
                         : (float)detected_radius + 1.0f;
}

struct border* border_create();
void border_destroy(struct border* border);

void border_move(struct border* border);
void border_update(struct border* border, bool try_async);
void border_space_change_begin(void);
void border_update_animating(struct border* border, float progress);
void border_invalidate_props(struct border* border);
void border_hide(struct border* border);
void border_unhide(struct border* border);

struct settings* border_get_settings(struct border* border);
void border_adaptive_fallback_colors(
    struct border* border,
    struct settings* settings,
    const struct color_style* style,
    uint32_t colors[ADAPTIVE_COLOR_SIDE_COUNT]);
