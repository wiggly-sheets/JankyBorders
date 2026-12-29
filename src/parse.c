#include "parse.h"
#include "border.h"
#include "hashtable.h"
#include <ctype.h>
#include <errno.h>
#include <stddef.h>

#define SETTINGS_MAX_TOKEN_LENGTH 4096
#define BORDER_WIDTH_MIN 0.1f
#define BORDER_WIDTH_MAX 256.0f
#define DOUBLE_BORDER_GAP_MAX 256.0f
#define SHIMMER_DURATION_MIN (1.0f / 120.0f)
#define SHIMMER_DURATION_MAX 3600.0f
#define SHIMMER_FPS_MIN 0.1f
#define SHIMMER_FPS_MAX 120.0f
#define ANIMATION_DURATION_MIN 0.01f
#define ANIMATION_DURATION_MAX 60.0f
#define BLUR_RADIUS_MAX 50.0f

static bool str_starts_with(char* string, char* prefix) {
  if (!string || !prefix) return false;
  if (strlen(string) < strlen(prefix)) return false;
  if (strncmp(prefix, string, strlen(prefix)) == 0) return true;
  return false;
}

static bool token_equals(const char* token, size_t token_length, const char* value) {
  return strlen(value) == token_length
         && strncmp(token, value, token_length) == 0;
}

static char* trim_whitespace(char* text) {
  if (!text) return text;
  while (*text && isspace((unsigned char)*text)) ++text;
  char* end = text + strlen(text);
  while (end > text && isspace((unsigned char)*(end - 1))) *--end = '\0';
  return text;
}

static void prune_empty_rule(struct table* list,
                             const char* app,
                             struct app_rule* rule) {
  if (!rule || rule->match_all_windows || rule->pattern_count > 0) return;
  app_rule_free(rule);
  table_remove(list, (void*)app);
}

static bool parse_app_rules(struct table* list,
                            char* token,
                            const char* list_name) {
  if (!list->buckets || list->capacity <= 0 || !list->hash || !list->cmp) {
    return false;
  }
  size_t token_len = strlen(token);
  if (token_len > SETTINGS_MAX_TOKEN_LENGTH) return false;
  char copy[SETTINGS_MAX_TOKEN_LENGTH + 1];
  memcpy(copy, token, token_len + 1);

  struct table temp = {};
  table_init(&temp, list->capacity, list->hash, list->cmp);

  char* entry;
  char* cursor = copy;
  bool entry_found = false;
  bool valid = true;
  bool saw_entry_char = false;

  while ((entry = strsep(&cursor, ","))) {
    char* trimmed = trim_whitespace(entry);
    if (!trimmed || strlen(trimmed) == 0) continue;
    saw_entry_char = true;

    char* app = trimmed;
    char* regex = strchr(trimmed, ':');
    if (regex) {
      *regex = '\0';
      regex = trim_whitespace(regex + 1);
    }
    app = trim_whitespace(app);
    if (!app || strlen(app) == 0) continue;
    for (char* c = app; *c; ++c) *c = (char)tolower((unsigned char)*c);

    struct app_rule* rule = table_find(&temp, app);
    if (!rule) {
      rule = app_rule_create();
      if (!rule) {
        printf("[!] Borders: Out of memory while parsing %s entry '%s'\n",
               list_name,
               app);
        valid = false;
        continue;
      }
      _table_add(&temp, app, strlen(app) + 1, rule);
    }

    if (!regex || strlen(regex) == 0) {
      rule->match_all_windows = true;
      entry_found = true;
      continue;
    }

    if (!app_rule_add_pattern(rule, regex)) {
      printf("[?] Borders: Invalid %s regex '%s' for '%s'\n",
             list_name,
             regex,
             app);
      valid = false;
      prune_empty_rule(&temp, app, rule);
      continue;
    }
    entry_found = true;
  }

  if (!valid || (!entry_found && saw_entry_char)) {
    settings_free_filter_values(&temp);
    table_free(&temp);
    return false;
  }

  settings_free_filter_values(list);
  table_free(list);
  *list = temp;
  return true;
}

static bool parse_gradient(struct color_style* style,
                           const char* token,
                           const char* format,
                           int direction,
                           bool glow) {
  uint32_t color1;
  uint32_t color2;
  int consumed = 0;
  if (sscanf(token, format, &color1, &color2, &consumed) != 2
      || consumed != (int)strlen(token)) {
    return false;
  }

  style->stype = COLOR_STYLE_GRADIENT;
  style->glow = glow;
  style->gradient.direction = direction;
  style->gradient.color1 = color1;
  style->gradient.color2 = color2;
  return true;
}

// Modern gradient form: gradient(angle=45,0xAARRGGBB[@pos],...).
// Missing positions are spread evenly across the stop list.
static bool parse_gradient_modern(struct color_style* style, char* content, bool glow) {
  struct gradient* gradient = &style->gradient;
  memset(gradient, 0, sizeof(*gradient));
  gradient->direction = TL_TO_BR;
  bool angle_seen = false;

  char* cursor = content;
  char* part;
  while ((part = strsep(&cursor, ","))) {
    part = trim_whitespace(part);
    if (!part || strlen(part) == 0) continue;
    if (!angle_seen) {
      if (strncmp(part, "angle=", 6) != 0) return false;
      char* end = NULL;
      float angle = strtof(part + 6, &end);
      if (end == part + 6 || (end && *end != '\0') || !isfinite(angle)) return false;
      gradient->angle = angle;
      angle_seen = true;
      continue;
    }
    if (gradient->stop_count >= GRADIENT_MAX_STOPS) return false;
    uint32_t color = 0;
    float position = -1.f;
    int consumed = 0;
    if (sscanf(part, "0x%x@%f%n", &color, &position, &consumed) == 2
        && part[consumed] == '\0') {
      position = fmaxf(0.f, fminf(position, 1.f));
    } else if (sscanf(part, "0x%x%n", &color, &consumed) == 1
               && part[consumed] == '\0') {
      position = -1.f;
    } else {
      return false;
    }
    gradient->stops[gradient->stop_count++] =
      (struct gradient_stop) { color, position };
  }

  if (!angle_seen || gradient->stop_count < 2) return false;

  int count = gradient->stop_count;
  for (int i = 0; i < count; ++i) {
    float position = gradient->stops[i].position;
    if (position < 0.f) position = (float)i / (float)(count - 1);
    if (i > 0 && position < gradient->stops[i - 1].position)
      position = gradient->stops[i - 1].position;
    gradient->stops[i].position = position;
  }

  style->stype = COLOR_STYLE_GRADIENT;
  style->glow = glow;
  gradient->color1 = gradient->stops[0].color;
  gradient->color2 = gradient->stops[count - 1].color;
  return true;
}

// Copies the body of prefix(...) into out. The token must end with ')'.
static bool parse_token_inner(const char* token,
                              const char* prefix,
                              char* out,
                              size_t out_size) {
  size_t length = strlen(token);
  size_t prefix_length = strlen(prefix);
  if (length <= prefix_length + 1
      || strncmp(token, prefix, prefix_length) != 0
      || token[length - 1] != ')') {
    return false;
  }
  size_t inner_length = length - prefix_length - 1;
  if (inner_length >= out_size) return false;
  memcpy(out, token + prefix_length, inner_length);
  out[inner_length] = '\0';
  return true;
}

static bool parse_gradient_modern_token(struct color_style* style,
                                        const char* token,
                                        const char* prefix,
                                        bool glow) {
  char inner[SETTINGS_MAX_TOKEN_LENGTH + 1];
  if (!parse_token_inner(token, prefix, inner, sizeof(inner))) return false;
  return parse_gradient_modern(style, inner, glow);
}

// animate(gradient(...),cycle|spin[,seconds])
static bool parse_gradient_animate(struct color_style* style,
                                   const char* token,
                                   const char* prefix,
                                   bool glow) {
  char inner[SETTINGS_MAX_TOKEN_LENGTH + 1];
  if (!parse_token_inner(token, prefix, inner, sizeof(inner))) return false;
  if (strncmp(inner, "gradient(", 9) != 0) return false;

  int depth = 0;
  char* close = NULL;
  for (char* cursor = inner; *cursor; ++cursor) {
    if (*cursor == '(') depth++;
    else if (*cursor == ')' && --depth == 0) { close = cursor; break; }
  }
  if (!close) return false;

  char saved = *close;
  *close = '\0';
  bool ok = parse_gradient_modern(style, inner + strlen("gradient("), glow);
  *close = saved;
  if (!ok) return false;

  char* mode = close + 1;
  if (*mode != ',') return false;
  mode++;
  mode = trim_whitespace(mode);
  char* duration = strchr(mode, ',');
  if (duration) {
    *duration = '\0';
    duration++;
  }
  if (strcmp(mode, "cycle") == 0) {
    style->gradient.anim_mode = GRADIENT_ANIM_CYCLE;
  } else if (strcmp(mode, "spin") == 0) {
    style->gradient.anim_mode = GRADIENT_ANIM_SPIN;
  } else {
    return false;
  }
  style->gradient.anim_duration = 4.f;
  if (duration) {
    char* end = NULL;
    float seconds = strtof(duration, &end);
    if (end == duration || !isfinite(seconds) || seconds <= 0.f
        || seconds > ANIMATION_DURATION_MAX) return false;
    while (isspace((unsigned char)*end)) ++end;
    if (*end != '\0') return false;
    style->gradient.anim_duration = seconds;
  }
  return true;
}

static bool parse_solid(struct color_style* style,
                        const char* token,
                        const char* format,
                        bool glow) {
  uint32_t color;
  int consumed = 0;
  if (sscanf(token, format, &color, &consumed) != 1
      || consumed != (int)strlen(token)) {
    return false;
  }

  style->stype = COLOR_STYLE_SOLID;
  style->glow = glow;
  style->color = color;
  return true;
}

static bool parse_multi(struct color_style* style, const char* token) {
  uint32_t left, top, right, bottom;
  int consumed = 0;
  if (sscanf(token,
             "multi(left=0x%x,top=0x%x,right=0x%x,bottom=0x%x)%n",
             &left, &top, &right, &bottom, &consumed) != 4
      || consumed != (int)strlen(token)) {
    return false;
  }

  style->stype = COLOR_STYLE_MULTI;
  style->glow = false;
  style->multi.left = left;
  style->multi.top = top;
  style->multi.right = right;
  style->multi.bottom = bottom;
  return true;
}

// Comma separated lists: one color for every side, two for top/bottom, or
// four for top/right/bottom/left. Omitted sides stay transparent.
static bool parse_color_list_segment(const char* start,
                                     const char* end,
                                     struct color_style* style,
                                     bool glow) {
  uint32_t parsed[4] = { 0 };
  int count = 0;
  const char* cursor = start;
  while (true) {
    if (count >= 4) return false;
    while (cursor < end && (*cursor == ' ' || *cursor == '\t')) ++cursor;
    if (end - cursor < 3 || cursor[0] != '0'
        || (cursor[1] != 'x' && cursor[1] != 'X')) {
      return false;
    }
    cursor += 2;
    const char* digits = cursor;
    while (cursor < end && isxdigit((unsigned char)*cursor)) ++cursor;
    size_t length = (size_t)(cursor - digits);
    if (!length || length > 8) return false;
    char hex[9];
    memcpy(hex, digits, length);
    hex[length] = '\0';
    parsed[count++] = (uint32_t)strtoul(hex, NULL, 16);
    while (cursor < end && (*cursor == ' ' || *cursor == '\t')) ++cursor;
    if (cursor == end) break;
    if (*cursor != ',') return false;
    ++cursor;
  }

  if (count != 1 && count != 2 && count != 4) return false;
  if (count == 1) {
    style->stype = COLOR_STYLE_SOLID;
    style->glow = glow;
    style->color = parsed[0];
    return true;
  }
  style->stype = COLOR_STYLE_MULTI;
  style->glow = glow;
  if (count == 2) {
    style->multi.top = parsed[0];
    style->multi.bottom = parsed[1];
    style->multi.left = 0;
    style->multi.right = 0;
  } else {
    style->multi.top = parsed[0];
    style->multi.right = parsed[1];
    style->multi.bottom = parsed[2];
    style->multi.left = parsed[3];
  }
  return true;
}

static bool has_top_level_comma(const char* start, const char* end) {
  int depth = 0;
  for (const char* cursor = start; cursor < end; ++cursor) {
    if (*cursor == '(') depth++;
    else if (*cursor == ')') {
      if (depth == 0) return false;
      depth--;
    } else if (*cursor == ',' && depth == 0) {
      return true;
    }
  }
  return false;
}

static bool parse_color_style(struct color_style* style, const char* token) {
  size_t token_length = strlen(token);
  if (has_top_level_comma(token, token + token_length)) {
    return parse_color_list_segment(token, token + token_length, style, false);
  }
  if (token_length > 6 && str_starts_with((char*)token, "glow(")
      && token[token_length - 1] == ')') {
    const char* inner_start = token + strlen("glow(");
    const char* inner_end = token + token_length - 1;
    if (has_top_level_comma(inner_start, inner_end)) {
      return parse_color_list_segment(inner_start, inner_end, style, true);
    }
  }
  if (parse_multi(style, token)
      || parse_gradient(style,
                     token,
                     "glow(gradient(top_left=0x%x,bottom_right=0x%x))%n",
                     TL_TO_BR,
                     true)
      || parse_gradient(style,
                        token,
                        "glow(gradient(top_right=0x%x,bottom_left=0x%x))%n",
                        TR_TO_BL,
                        true)
      || parse_gradient(style,
                        token,
                        "gradient(top_left=0x%x,bottom_right=0x%x)%n",
                        TL_TO_BR,
                        false)
      || parse_gradient(style,
                        token,
                        "gradient(top_right=0x%x,bottom_left=0x%x)%n",
                        TR_TO_BL,
                        false)
      || parse_solid(style, token, "glow(0x%x)%n", true)
      || parse_solid(style, token, "0x%x%n", false)) {
    return true;
  }

  if (strncmp(token, "animate(", 8) == 0) {
    return parse_gradient_animate(style, token, "animate(", false);
  }
  if (strncmp(token, "gradient(", 9) == 0) {
    return parse_gradient_modern_token(style, token, "gradient(", false);
  }
  if (strncmp(token, "glow(", 5) == 0) {
    char inner[SETTINGS_MAX_TOKEN_LENGTH + 1];
    if (!parse_token_inner(token, "glow(", inner, sizeof(inner))) return false;
    if (str_starts_with(inner, "animate(")) {
      return parse_gradient_animate(style, inner, "animate(", true);
    }
    if (str_starts_with(inner, "gradient(")) {
      return parse_gradient_modern_token(style, inner, "gradient(", true);
    }
  }

  return false;
}

static bool parse_color_style_span(struct color_style* style,
                                   const char* start,
                                   const char* end) {
  if (!start || !end || end <= start) return false;
  size_t length = (size_t)(end - start);
  if (length > SETTINGS_MAX_TOKEN_LENGTH) return false;
  char token[SETTINGS_MAX_TOKEN_LENGTH + 1];
  memcpy(token, start, length);
  token[length] = '\0';
  return parse_color_style(style, token);
}

static const char* find_double_separator(const char* start, const char* end) {
  int depth = 0;
  for (const char* cursor = start; cursor < end; ++cursor) {
    if (*cursor == '(') {
      depth++;
    } else if (*cursor == ')') {
      if (depth == 0) return NULL;
      depth--;
    } else if (*cursor == ',' && depth == 0) {
      return cursor;
    }
  }
  return NULL;
}

static bool parse_color(struct border_appearance* appearance,
                        const char* token) {
  if (!token || token[0] != '=') return false;

  const char* value = token + 1;
  const char* end = value + strlen(value);
  struct border_appearance parsed = {};
  if (strncmp(value, "double(", strlen("double(")) == 0
      && end > value
      && end[-1] == ')') {
    const char* outer_start = value + strlen("double(");
    const char* inner_end = end - 1;
    const char* separator = find_double_separator(outer_start, inner_end);
    if (separator
        && parse_color_style_span(&parsed.layers[0], outer_start, separator)
        && parse_color_style_span(&parsed.layers[1], separator + 1, inner_end)) {
      parsed.layer_count = 2;
      *appearance = parsed;
      return true;
    }
  } else if (parse_color_style_span(&parsed.layers[0], value, end)) {
    parsed.layer_count = 1;
    *appearance = parsed;
    return true;
  }

  printf("[?] Borders: Invalid color argument color%s\n", token);
  return false;
}

static bool parse_background_color(struct color_style* background,
                                   const char* token,
                                   const char* name) {
  struct border_appearance appearance;
  if (!parse_color(&appearance, token)) return false;
  if (appearance.layer_count != 1
      || appearance.layers[0].stype != COLOR_STYLE_SOLID) {
    printf("[?] Borders: %s only supports a single solid color\n", name);
    return false;
  }
  *background = appearance.layers[0];
  return true;
}

// Shared float parser. clamp_to_max clamps values above maximum (blur);
// other callers reject out-of-range. ERANGE rejects except when clamping:
// the old sscanf blur parser accepted underflow to 0 (overflow still
// rejects via isfinite). allow_leading_whitespace matches blur only;
// trailing whitespace/junk rejects for all three callers.
static bool parse_float_token(const char* token,
                              float minimum,
                              float maximum,
                              bool clamp_to_max,
                              bool allow_leading_whitespace,
                              bool* clamped,
                              float* out) {
  if (clamped) *clamped = false;
  if (!token || !*token) return false;
  if (!allow_leading_whitespace && isspace((unsigned char)token[0])) {
    return false;
  }

  errno = 0;
  char* end = NULL;
  float value = strtof(token, &end);
  if (end == token
      || *end != '\0'
      || !isfinite(value)
      || (!clamp_to_max && errno == ERANGE)) {
    return false;
  }
  if (value < minimum) return false;
  if (value > maximum) {
    if (!clamp_to_max) return false;
    value = maximum;
    if (clamped) *clamped = true;
  }
  *out = value;
  return true;
}

static bool parse_blur_radius(float* result,
                              const char* token,
                              const char* name) {
  bool clamped = false;
  if (!parse_float_token(token,
                         0.0f,
                         BLUR_RADIUS_MAX,
                         true,
                         true,
                         &clamped,
                         result)) {
    printf("[?] Borders: %s must be finite and non-negative\n", name);
    return false;
  }
  if (clamped) {
    printf("[?] Borders: %s capped at 50\n", name);
  }
  return true;
}

static bool parse_non_negative_float(float* result,
                                     const char* token,
                                     const char* name,
                                     float maximum) {
  if (!parse_float_token(token, 0.0f, maximum, false, false, NULL, result)) {
    printf("[?] Borders: %s must be between 0 and %g\n", name, maximum);
    return false;
  }
  return true;
}

static bool parse_bounded_positive_float(float* result,
                                         const char* token,
                                         const char* name,
                                         float minimum,
                                         float maximum) {
  if (!parse_float_token(token,
                         minimum,
                         maximum,
                         false,
                         false,
                         NULL,
                         result)) {
    printf("[?] Borders: %s must be between %g and %g\n",
           name, minimum, maximum);
    return false;
  }
  return true;
}

static bool parse_uint32_value(uint32_t* result, const char* token) {
  if (!token || !*token || isspace((unsigned char)token[0])) return false;
  errno = 0;
  char* end = NULL;
  unsigned long value = strtoul(token, &end, 10);
  if (errno == ERANGE
      || end == token
      || *end != '\0'
      || value > UINT32_MAX) return false;
  *result = (uint32_t)value;
  return true;
}

static bool parse_shimmer_colors(uint32_t* colors,
                                 uint32_t* color_count,
                                 const char* value,
                                 const char* name) {
  uint32_t parsed[SHIMMER_MAX_COLORS];
  uint32_t count = 0;
  size_t value_length = strlen(value);
  if (value_length > SETTINGS_MAX_TOKEN_LENGTH) return false;
  char copy[SETTINGS_MAX_TOKEN_LENGTH + 1];
  memcpy(copy, value, value_length + 1);
  char* cursor = copy;
  char* token;
  while ((token = strsep(&cursor, ","))) {
    uint32_t color;
    int consumed = 0;
    if (count == SHIMMER_MAX_COLORS
        || sscanf(token, "0x%x%n", &color, &consumed) != 1
        || consumed != (int)strlen(token)) {
      printf("[?] Borders: %s requires 2-%d colors in 0xAARRGGBB format\n",
             name, SHIMMER_MAX_COLORS);
      return false;
    }
    parsed[count++] = color;
  }
  if (count < 2) {
    printf("[?] Borders: %s requires 2-%d colors in 0xAARRGGBB format\n",
           name, SHIMMER_MAX_COLORS);
    return false;
  }
  memcpy(colors, parsed, count * sizeof(parsed[0]));
  *color_count = count;
  return true;
}

static bool parse_state_color(uint32_t* color, bool* override,
                              const char* value, const char* name) {
  int consumed = 0;
  if (sscanf(value, "0x%x%n", color, &consumed) != 1
      || consumed != (int)strlen(value)) {
    printf("[?] Borders: %s requires a solid 0xAARRGGBB color\n", name);
    return false;
  }
  *override = true;
  return true;
}

static bool parse_animation_modes_detailed(const char* value,
                                           int* result,
                                           const char** invalid_token,
                                           size_t* invalid_length,
                                           bool* none_combined) {
  int modes = 0;
  bool none = false;
  while (value) {
    const char* separator = strchr(value, ',');
    size_t length = separator ? (size_t)(separator - value) : strlen(value);
    if (token_equals(value, length, "none")) none = true;
    else if (token_equals(value, length, "fade")) modes |= ANIM_FADE;
    else if (token_equals(value, length, "ramp")) modes |= ANIM_RAMP;
    else if (token_equals(value, length, "slide")) modes |= ANIM_SLIDE;
    else if (token_equals(value, length, "pulse")) modes |= ANIM_PULSE;
    else {
      if (invalid_token) *invalid_token = value;
      if (invalid_length) *invalid_length = length;
      if (none_combined) *none_combined = none && modes != 0;
      return false;
    }
    value = separator ? separator + 1 : NULL;
  }
  if (none && modes) {
    if (none_combined) *none_combined = true;
    return false;
  }
  *result = modes;
  return true;
}

static bool parse_animation_modes(const char* value, int* result) {
  return parse_animation_modes_detailed(value, result, NULL, NULL, NULL);
}

static bool parse_widths(struct settings* settings, const char* token) {
  float outer;
  float inner;
  int consumed = 0;
  if (sscanf(token, "double(%f,%f)%n", &outer, &inner, &consumed) == 2
      && consumed == (int)strlen(token)) {
    if (!isfinite(outer) || !isfinite(inner)
        || outer < BORDER_WIDTH_MIN || inner < BORDER_WIDTH_MIN
        || outer > BORDER_WIDTH_MAX || inner > BORDER_WIDTH_MAX) {
      printf("[?] Borders: double border widths must be between %g and %g\n",
             BORDER_WIDTH_MIN, BORDER_WIDTH_MAX);
      return false;
    }
    settings->border_width = outer;
    settings->inner_border_width = inner;
    return true;
  }

  float width;
  if (!parse_bounded_positive_float(&width,
                                    token,
                                    "width",
                                    BORDER_WIDTH_MIN,
                                    BORDER_WIDTH_MAX)) return false;
  settings->border_width = width;
  settings->inner_border_width = width;
  return true;
}

// Table-driven simple keys. Offsets keep tables file-scope; a prefixed
// table claims its key before value lookup, so error text and fallthrough
// match the former per-key branches.
enum setting_dest_kind {
  SETTING_DEST_BOOL,
  SETTING_DEST_INT,
  SETTING_DEST_CHAR,
};

static void store_setting_value(struct settings* settings,
                                size_t offset,
                                enum setting_dest_kind kind,
                                int value) {
  char* dest = (char*)settings + offset;
  switch (kind) {
    case SETTING_DEST_BOOL: *(bool*)dest = value != 0; break;
    case SETTING_DEST_INT: *(int*)dest = value; break;
    case SETTING_DEST_CHAR: *(char*)dest = (char)value; break;
  }
}

struct exact_setting {
  const char* token;
  size_t offset;
  enum setting_dest_kind kind;
  int value;
  uint32_t mask;
};

// Claim only on an exact token match; anything else falls through.
static const struct exact_setting exact_settings[] = {
  { "position=inside", offsetof(struct settings, border_position),
    SETTING_DEST_INT, BORDER_POSITION_INSIDE,
    BORDER_UPDATE_MASK_RECREATE_ALL },
  { "position=auto", offsetof(struct settings, border_position),
    SETTING_DEST_INT, BORDER_POSITION_AUTO,
    BORDER_UPDATE_MASK_RECREATE_ALL },
  { "position=outside", offsetof(struct settings, border_position),
    SETTING_DEST_INT, BORDER_POSITION_OUTSIDE,
    BORDER_UPDATE_MASK_RECREATE_ALL },
  { "hidpi=on", offsetof(struct settings, hidpi),
    SETTING_DEST_BOOL, true, BORDER_UPDATE_MASK_RECREATE_ALL },
  { "hidpi=off", offsetof(struct settings, hidpi),
    SETTING_DEST_BOOL, false, BORDER_UPDATE_MASK_RECREATE_ALL },
  { "renderer=layer", offsetof(struct settings, force_cg),
    SETTING_DEST_BOOL, false, BORDER_UPDATE_MASK_RECREATE_ALL },
  { "renderer=cg", offsetof(struct settings, force_cg),
    SETTING_DEST_BOOL, true, BORDER_UPDATE_MASK_RECREATE_ALL },
  { "ax_focus=on", offsetof(struct settings, ax_focus),
    SETTING_DEST_BOOL, true, BORDER_UPDATE_MASK_SETTING },
  { "ax_focus=off", offsetof(struct settings, ax_focus),
    SETTING_DEST_BOOL, false, BORDER_UPDATE_MASK_SETTING },
  { "adaptive_color=off", offsetof(struct settings, adaptive_color),
    SETTING_DEST_INT, ADAPTIVE_COLOR_MODE_OFF,
    BORDER_UPDATE_MASK_RECREATE_ALL },
  { "adaptive_color=active", offsetof(struct settings, adaptive_color),
    SETTING_DEST_INT, ADAPTIVE_COLOR_MODE_ACTIVE,
    BORDER_UPDATE_MASK_RECREATE_ALL },
  { "adaptive_color=focus", offsetof(struct settings, adaptive_color),
    SETTING_DEST_INT, ADAPTIVE_COLOR_MODE_FOCUS,
    BORDER_UPDATE_MASK_RECREATE_ALL },
  { "hide_single_window=on", offsetof(struct settings, hide_single_window),
    SETTING_DEST_BOOL, true, BORDER_UPDATE_MASK_RECREATE_ALL },
  { "hide_single_window=off", offsetof(struct settings, hide_single_window),
    SETTING_DEST_BOOL, false, BORDER_UPDATE_MASK_RECREATE_ALL },
  { "active_only=on", offsetof(struct settings, active_only),
    SETTING_DEST_BOOL, true, BORDER_UPDATE_MASK_RECREATE_ALL },
  { "active_only=off", offsetof(struct settings, active_only),
    SETTING_DEST_BOOL, false, BORDER_UPDATE_MASK_RECREATE_ALL },
  { "inactive_foreground=on", offsetof(struct settings, inactive_foreground),
    SETTING_DEST_BOOL, true, BORDER_UPDATE_MASK_ALL },
  { "inactive_foreground=off", offsetof(struct settings, inactive_foreground),
    SETTING_DEST_BOOL, false, BORDER_UPDATE_MASK_ALL },
};

static bool apply_exact_setting(struct settings* settings,
                                const char* argument,
                                uint32_t* mask) {
  *mask = 0;
  for (size_t i = 0; i < sizeof(exact_settings) / sizeof(exact_settings[0]); i++) {
    const struct exact_setting* entry = &exact_settings[i];
    if (strcmp(argument, entry->token) == 0) {
      store_setting_value(settings, entry->offset, entry->kind, entry->value);
      *mask = entry->mask;
      return true;
    }
  }
  return false;
}

struct prefixed_enum_setting {
  const char* prefix;
  const char* value;
  size_t offset;
  enum setting_dest_kind kind;
  int setting_value;
  uint32_t mask;
  const char* invalid_noun;
};

// Entries for one prefix stay contiguous; the prefix claims the key, so an
// unknown value prints the key-specific error instead of falling through.
static const struct prefixed_enum_setting prefixed_enum_settings[] = {
  { "order=", "above", offsetof(struct settings, border_order),
    SETTING_DEST_INT, BORDER_ORDER_ABOVE, BORDER_UPDATE_MASK_ALL, "order" },
  { "order=", "below", offsetof(struct settings, border_order),
    SETTING_DEST_INT, BORDER_ORDER_BELOW, BORDER_UPDATE_MASK_ALL, "order" },
  { "background_host=", "auto", offsetof(struct settings, background_mode),
    SETTING_DEST_INT, BORDER_BACKGROUND_AUTO, BORDER_UPDATE_MASK_ALL,
    "background host" },
  { "background_host=", "border", offsetof(struct settings, background_mode),
    SETTING_DEST_INT, BORDER_BACKGROUND_FORCE_BORDER, BORDER_UPDATE_MASK_ALL,
    "background host" },
  { "background_host=", "companion",
    offsetof(struct settings, background_mode),
    SETTING_DEST_INT, BORDER_BACKGROUND_FORCE_COMPANION,
    BORDER_UPDATE_MASK_ALL, "background host" },
  { "style=", "round", offsetof(struct settings, border_style),
    SETTING_DEST_CHAR, BORDER_STYLE_ROUND,
    BORDER_UPDATE_MASK_RECREATE_ALL, "style" },
  { "style=", "uniform", offsetof(struct settings, border_style),
    SETTING_DEST_CHAR, BORDER_STYLE_ROUND_UNIFORM,
    BORDER_UPDATE_MASK_RECREATE_ALL, "style" },
  { "style=", "square", offsetof(struct settings, border_style),
    SETTING_DEST_CHAR, BORDER_STYLE_SQUARE,
    BORDER_UPDATE_MASK_RECREATE_ALL, "style" },
  { "style=", "none", offsetof(struct settings, border_style),
    SETTING_DEST_CHAR, BORDER_STYLE_NONE,
    BORDER_UPDATE_MASK_RECREATE_ALL, "style" },
  { "animation_easing=", "linear",
    offsetof(struct settings, animation_easing),
    SETTING_DEST_INT, ANIMATION_EASING_LINEAR,
    BORDER_UPDATE_MASK_ANIMATION, "animation easing" },
  { "animation_easing=", "ease_in_expo",
    offsetof(struct settings, animation_easing),
    SETTING_DEST_INT, ANIMATION_EASING_EASE_IN_EXPO,
    BORDER_UPDATE_MASK_ANIMATION, "animation easing" },
  { "animation_easing=", "ease_out_expo",
    offsetof(struct settings, animation_easing),
    SETTING_DEST_INT, ANIMATION_EASING_EASE_OUT_EXPO,
    BORDER_UPDATE_MASK_ANIMATION, "animation easing" },
  { "animation_easing=", "ease_in_out_expo",
    offsetof(struct settings, animation_easing),
    SETTING_DEST_INT, ANIMATION_EASING_EASE_IN_OUT_EXPO,
    BORDER_UPDATE_MASK_ANIMATION, "animation easing" },
};

static bool apply_prefixed_enum_setting(struct settings* settings,
                                        const char* argument,
                                        uint32_t* mask) {
  *mask = 0;
  const struct prefixed_enum_setting* group = NULL;
  for (size_t i = 0;
       i < sizeof(prefixed_enum_settings) / sizeof(prefixed_enum_settings[0]);
       i++) {
    const struct prefixed_enum_setting* entry = &prefixed_enum_settings[i];
    size_t prefix_length = strlen(entry->prefix);
    if (strncmp(argument, entry->prefix, prefix_length) != 0) continue;
    if (!group) group = entry;
    if (strcmp(argument + prefix_length, entry->value) == 0) {
      store_setting_value(settings,
                          entry->offset,
                          entry->kind,
                          entry->setting_value);
      *mask = entry->mask;
      return true;
    }
  }
  if (group) {
    printf("[?] Borders: Invalid %s '%s'\n",
           group->invalid_noun,
           argument + strlen(group->prefix));
    return true;
  }
  return false;
}

enum float_setting_kind {
  FLOAT_SETTING_NON_NEGATIVE,
  FLOAT_SETTING_BOUNDED_POSITIVE,
  FLOAT_SETTING_BLUR,
};

struct float_setting {
  const char* prefix;
  const char* name;
  size_t offset;
  size_t override_offset;
  bool has_override;
  enum float_setting_kind kind;
  float minimum;
  float maximum;
  uint32_t mask;
};

static const struct float_setting float_settings[] = {
  { "gap=", "gap", offsetof(struct settings, border_gap), 0, false,
    FLOAT_SETTING_NON_NEGATIVE, 0.0f, DOUBLE_BORDER_GAP_MAX,
    BORDER_UPDATE_MASK_ALL },
  { "double_gap=", "double_gap",
    offsetof(struct settings, double_border_gap), 0, false,
    FLOAT_SETTING_NON_NEGATIVE, 0.0f, DOUBLE_BORDER_GAP_MAX,
    BORDER_UPDATE_MASK_ALL },
  { "shimmer_duration=", "shimmer_duration",
    offsetof(struct settings, shimmer_duration), 0, false,
    FLOAT_SETTING_BOUNDED_POSITIVE, SHIMMER_DURATION_MIN,
    SHIMMER_DURATION_MAX, BORDER_UPDATE_MASK_ALL },
  { "shimmer_fps=", "shimmer_fps", offsetof(struct settings, shimmer_fps), 0,
    false, FLOAT_SETTING_BOUNDED_POSITIVE, SHIMMER_FPS_MIN, SHIMMER_FPS_MAX,
    BORDER_UPDATE_MASK_ALL },
  { "fade_duration=", "fade_duration",
    offsetof(struct settings, fade_duration), 0, false,
    FLOAT_SETTING_NON_NEGATIVE, 0.0f, ANIMATION_DURATION_MAX,
    BORDER_UPDATE_MASK_SETTING },
  { "animation_duration=", "animation_duration",
    offsetof(struct settings, animation_duration), 0, false,
    FLOAT_SETTING_BOUNDED_POSITIVE, ANIMATION_DURATION_MIN,
    ANIMATION_DURATION_MAX, BORDER_UPDATE_MASK_ANIMATION },
  { "active_blur_radius=", "active_blur_radius",
    offsetof(struct settings, active_blur_radius),
    offsetof(struct settings, active_blur_override), true,
    FLOAT_SETTING_BLUR, 0.0f, BLUR_RADIUS_MAX, BORDER_UPDATE_MASK_ACTIVE },
  { "inactive_blur_radius=", "inactive_blur_radius",
    offsetof(struct settings, inactive_blur_radius),
    offsetof(struct settings, inactive_blur_override), true,
    FLOAT_SETTING_BLUR, 0.0f, BLUR_RADIUS_MAX, BORDER_UPDATE_MASK_INACTIVE },
  { "blur_radius=", "blur_radius", offsetof(struct settings, blur_radius), 0,
    false, FLOAT_SETTING_BLUR, 0.0f, BLUR_RADIUS_MAX, BORDER_UPDATE_MASK_ALL },
};

static bool apply_float_setting(struct settings* settings,
                                const char* argument,
                                uint32_t* mask) {
  *mask = 0;
  for (size_t i = 0; i < sizeof(float_settings) / sizeof(float_settings[0]); i++) {
    const struct float_setting* entry = &float_settings[i];
    size_t prefix_length = strlen(entry->prefix);
    if (strncmp(argument, entry->prefix, prefix_length) != 0) continue;
    float* dest = (float*)((char*)settings + entry->offset);
    const char* value = argument + prefix_length;
    bool ok = false;
    switch (entry->kind) {
      case FLOAT_SETTING_NON_NEGATIVE:
        ok = parse_non_negative_float(dest, value, entry->name, entry->maximum);
        break;
      case FLOAT_SETTING_BOUNDED_POSITIVE:
        ok = parse_bounded_positive_float(dest,
                                          value,
                                          entry->name,
                                          entry->minimum,
                                          entry->maximum);
        break;
      case FLOAT_SETTING_BLUR:
        ok = parse_blur_radius(dest, value, entry->name);
        break;
    }
    if (ok) {
      if (entry->has_override) {
        *(bool*)((char*)settings + entry->override_offset) = true;
      }
      *mask = entry->mask;
    }
    return true;
  }
  return false;
}

uint32_t parse_settings(struct settings* settings, int count, char** arguments) {
  static char active_color[] = "active_color";
  static char inactive_color[] = "inactive_color";
  static char background_color[] = "background_color";
  static char active_background_color[] = "active_background_color";
  static char inactive_background_color[] = "inactive_background_color";
  static char blacklist[] = "blacklist=";
  static char whitelist[] = "whitelist=";

  uint32_t update_mask = 0;
  uint32_t key_mask = 0;
  for (int i = 0; i < count; i++) {
    if (!arguments[i]
        || strnlen(arguments[i], SETTINGS_MAX_TOKEN_LENGTH + 1)
           > SETTINGS_MAX_TOKEN_LENGTH) {
      printf("[?] Borders: argument exceeds %d bytes\n",
             SETTINGS_MAX_TOKEN_LENGTH);
      continue;
    }
    if (str_starts_with(arguments[i], active_color)) {
      if (parse_color(&settings->active_window,
                                 arguments[i] + strlen(active_color))) {
        update_mask |= BORDER_UPDATE_MASK_ACTIVE;
      }
    }
    else  if (str_starts_with(arguments[i], inactive_color)) {
      if (parse_color(&settings->inactive_window,
                                 arguments[i] + strlen(inactive_color))) {
        update_mask |= BORDER_UPDATE_MASK_INACTIVE;
      }
    }
    else if (str_starts_with(arguments[i], active_background_color)) {
      if (parse_background_color(&settings->active_background,
                                 arguments[i] + strlen(active_background_color),
                                 active_background_color)) {
        settings->active_background_override = true;
        update_mask |= BORDER_UPDATE_MASK_ACTIVE;
      }
    }
    else if (str_starts_with(arguments[i], inactive_background_color)) {
      if (parse_background_color(&settings->inactive_background,
                                 arguments[i] + strlen(inactive_background_color),
                                 inactive_background_color)) {
        settings->inactive_background_override = true;
        update_mask |= BORDER_UPDATE_MASK_INACTIVE;
      }
    }
    else if (str_starts_with(arguments[i], background_color)) {
      if (parse_background_color(&settings->background,
                                 arguments[i] + strlen(background_color),
                                 background_color)) {
        update_mask |= BORDER_UPDATE_MASK_ALL;
      }
    }
    else if (str_starts_with(arguments[i], blacklist)) {
      settings_take_filter_ownership(settings);
      if (parse_app_rules(&settings->blacklist,
                          arguments[i] + strlen(blacklist),
                          "blacklist")) {
        settings->blacklist_enabled = true;
        update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      }
    }
    else if (str_starts_with(arguments[i], whitelist)) {
      settings_take_filter_ownership(settings);
      if (parse_app_rules(&settings->whitelist,
                          arguments[i] + strlen(whitelist),
                          "whitelist")) {
        settings->whitelist_enabled = true;
        update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
      }
    }
    else if (str_starts_with(arguments[i], "width=")) {
      if (parse_widths(settings, arguments[i] + strlen("width="))) {
        update_mask |= BORDER_UPDATE_MASK_ALL;
      }
    }
    else if (apply_float_setting(settings, arguments[i], &key_mask)) {
      update_mask |= key_mask;
    }
    else if (apply_prefixed_enum_setting(settings, arguments[i], &key_mask)) {
      update_mask |= key_mask;
    }
    else if (apply_exact_setting(settings, arguments[i], &key_mask)) {
      update_mask |= key_mask;
    }
    else if (str_starts_with(arguments[i], "animation=")) {
      int animation = 0;
      const char* invalid_token = NULL;
      size_t invalid_length = 0;
      bool none_combined = false;
      if (parse_animation_modes_detailed(arguments[i] + strlen("animation="),
                                         &animation,
                                         &invalid_token,
                                         &invalid_length,
                                         &none_combined)) {
        settings->animation = animation;
        update_mask |= BORDER_UPDATE_MASK_ANIMATION;
      } else {
        if (invalid_token) {
          printf("[?] Borders: Invalid animation value '%.*s'\n",
                 (int)invalid_length,
                 invalid_token);
        }
        if (none_combined) {
          printf("[?] Borders: animation=none cannot be combined with other modes\n");
        }
      }
    }
    else if (str_starts_with(arguments[i], "shimmer=")) {
      if (parse_shimmer_colors(settings->shimmer_colors,
                               &settings->shimmer_color_count,
                               arguments[i] + strlen("shimmer="),
                               "shimmer")) {
        update_mask |= BORDER_UPDATE_MASK_ACTIVE;
      }
    }
    else if (str_starts_with(arguments[i], "inactive_animation=")) {
      int animation;
      if (parse_animation_modes(arguments[i] + strlen("inactive_animation="),
                                &animation)) {
        settings->inactive_animation = animation;
        update_mask |= BORDER_UPDATE_MASK_ANIMATION;
      } else {
        printf("[?] Borders: Invalid inactive_animation value\n");
      }
    }
    else if (str_starts_with(arguments[i], "inactive_shimmer=")) {
      if (parse_shimmer_colors(settings->inactive_shimmer_colors,
                               &settings->inactive_shimmer_color_count,
                               arguments[i] + strlen("inactive_shimmer="),
                               "inactive_shimmer")) {
        update_mask |= BORDER_UPDATE_MASK_INACTIVE;
      }
    }
    else if (str_starts_with(arguments[i], "stack_color=")) {
      if (parse_state_color(&settings->state_color[BORDER_WINDOW_STATE_STACK],
                            &settings->state_color_set[BORDER_WINDOW_STATE_STACK],
                            arguments[i] + strlen("stack_color="), "stack_color"))
        update_mask |= BORDER_UPDATE_MASK_ALL;
    }
    else if (str_starts_with(arguments[i], "floating_color=")) {
      if (parse_state_color(&settings->state_color[BORDER_WINDOW_STATE_FLOATING],
                            &settings->state_color_set[BORDER_WINDOW_STATE_FLOATING],
                            arguments[i] + strlen("floating_color="), "floating_color"))
        update_mask |= BORDER_UPDATE_MASK_ALL;
    }
    else if (str_starts_with(arguments[i], "bsp_color=")) {
      if (parse_state_color(&settings->state_color[BORDER_WINDOW_STATE_BSP],
                            &settings->state_color_set[BORDER_WINDOW_STATE_BSP],
                            arguments[i] + strlen("bsp_color="), "bsp_color"))
        update_mask |= BORDER_UPDATE_MASK_ALL;
    }
    else if (str_starts_with(arguments[i], "state=")) {
      const char* state = arguments[i] + strlen("state=");
      int window_state;
      if (strcmp(state, "none") == 0) window_state = BORDER_WINDOW_STATE_NONE;
      else if (strcmp(state, "stack") == 0) window_state = BORDER_WINDOW_STATE_STACK;
      else if (strcmp(state, "floating") == 0) window_state = BORDER_WINDOW_STATE_FLOATING;
      else if (strcmp(state, "bsp") == 0) window_state = BORDER_WINDOW_STATE_BSP;
      else { printf("[?] Borders: Invalid state '%s'\n", state); continue; }
      if (settings->apply_to == 0) {
        printf("[?] Borders: state= requires apply-to=<window id>\n");
        continue;
      }
      settings->window_state = window_state;
      update_mask |= BORDER_UPDATE_MASK_WINDOW_STATE;
    }
    else if (strcmp(arguments[i], "toggle=on") == 0) {
      settings->enabled = !settings->enabled;
      update_mask |= BORDER_UPDATE_MASK_RECREATE_ALL;
    }
    else if (str_starts_with(arguments[i], "apply-to=")) {
      uint32_t window_id;
      if (parse_uint32_value(&window_id,
                             arguments[i] + strlen("apply-to="))
          && window_id > 0) {
        settings->apply_to = window_id;
        update_mask |= BORDER_UPDATE_MASK_SETTING;
      } else {
        printf("[?] Borders: apply-to must be a window id from 1 through %u\n",
               UINT32_MAX);
      }
    }
    else {
      printf("[?] Borders: Invalid argument '%s'\n", arguments[i]);
    }
  }
  return update_mask;
}
