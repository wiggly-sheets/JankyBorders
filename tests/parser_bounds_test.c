#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../src/parse.c"

static TABLE_HASH_FUNC(hash_string) {
  unsigned long hash = 5381;
  char c;
  while ((c = *((char*)key++))) hash = ((hash << 5) + hash) + c;
  return hash;
}

static TABLE_COMPARE_FUNC(compare_string) {
  return strcmp(key_a, key_b) == 0;
}

static uint32_t parse_one(struct settings* settings, char* argument) {
  return parse_settings(settings, 1, &argument);
}

int main(void) {
  struct settings settings = {
    .border_order = BORDER_ORDER_BELOW,
    .border_style = BORDER_STYLE_ROUND,
    .border_width = 4.0f,
    .inner_border_width = 4.0f,
    .double_border_gap = 1.0f,
    .shimmer_duration = 3.0f,
    .shimmer_fps = 30.0f,
  };
  settings_init_filter_tables(&settings, 8, hash_string, compare_string);

  char order_above[] = "order=above";
  assert(parse_one(&settings, order_above) == BORDER_UPDATE_MASK_ALL);
  assert(settings.border_order == BORDER_ORDER_ABOVE);
  char invalid_order[] = "order=aardvark";
  assert(parse_one(&settings, invalid_order) == 0);
  assert(settings.border_order == BORDER_ORDER_ABOVE);
  char trailing_order[] = "order=below-now";
  assert(parse_one(&settings, trailing_order) == 0);
  assert(settings.border_order == BORDER_ORDER_ABOVE);

  char shimmer_duration[] = "shimmer_duration=3600";
  assert(parse_one(&settings, shimmer_duration) == BORDER_UPDATE_MASK_ALL);
  char shimmer_duration_high[] = "shimmer_duration=3601";
  assert(parse_one(&settings, shimmer_duration_high) == 0);
  // Just below the 1/120 s minimum; avoids strtof ERANGE masking the bound.
  char shimmer_duration_low[] = "shimmer_duration=0.008";
  assert(parse_one(&settings, shimmer_duration_low) == 0);
  char shimmer_trailing[] = "shimmer_duration=3seconds";
  assert(parse_one(&settings, shimmer_trailing) == 0);
  assert(settings.shimmer_duration == 3600.0f);

  char shimmer_fps[] = "shimmer_fps=120";
  assert(parse_one(&settings, shimmer_fps) == BORDER_UPDATE_MASK_ALL);
  char shimmer_fps_high[] = "shimmer_fps=121";
  assert(parse_one(&settings, shimmer_fps_high) == 0);
  char shimmer_fps_low[] = "shimmer_fps=0.09";
  assert(parse_one(&settings, shimmer_fps_low) == 0);
  char shimmer_fps_trailing[] = "shimmer_fps=30fps";
  assert(parse_one(&settings, shimmer_fps_trailing) == 0);
  assert(settings.shimmer_fps == 120.0f);

  char width[] = "width=256";
  assert(parse_one(&settings, width) == BORDER_UPDATE_MASK_ALL);
  char width_high[] = "width=257";
  assert(parse_one(&settings, width_high) == 0);
  char width_tiny[] = "width=0.01";
  assert(parse_one(&settings, width_tiny) == 0);
  char double_width_high[] = "width=double(4,257)";
  assert(parse_one(&settings, double_width_high) == 0);
  assert(settings.border_width == 256.0f);

  char gap[] = "double_gap=256";
  assert(parse_one(&settings, gap) == BORDER_UPDATE_MASK_ALL);
  char gap_high[] = "double_gap=257";
  assert(parse_one(&settings, gap_high) == 0);
  char gap_trailing[] = "double_gap=2px";
  assert(parse_one(&settings, gap_trailing) == 0);
  assert(settings.double_border_gap == 256.0f);

  char gap_leading_ws[] = "double_gap= 2";
  assert(parse_one(&settings, gap_leading_ws) == 0);
  assert(settings.double_border_gap == 256.0f);

  char border_gap[] = "gap=256";
  assert(parse_one(&settings, border_gap) == BORDER_UPDATE_MASK_ALL);
  assert(settings.border_gap == 256.0f);
  char border_gap_high[] = "gap=257";
  assert(parse_one(&settings, border_gap_high) == 0);
  char border_gap_negative[] = "gap=-1";
  assert(parse_one(&settings, border_gap_negative) == 0);
  char border_gap_trailing[] = "gap=2px";
  assert(parse_one(&settings, border_gap_trailing) == 0);
  assert(settings.border_gap == 256.0f);

  char width_min[] = "width=0.1";
  assert(parse_one(&settings, width_min) == BORDER_UPDATE_MASK_ALL);
  assert(settings.border_width == 0.1f);
  char width_trailing_ws[] = "width=5 ";
  assert(parse_one(&settings, width_trailing_ws) == 0);
  assert(settings.border_width == 0.1f);

  char blur[] = "blur_radius=50";
  assert(parse_one(&settings, blur) == BORDER_UPDATE_MASK_ALL);
  assert(settings.blur_radius == 50.0f);
  char blur_clamped[] = "blur_radius=50.1";
  assert(parse_one(&settings, blur_clamped) == BORDER_UPDATE_MASK_ALL);
  assert(settings.blur_radius == 50.0f);
  char blur_leading_ws[] = "blur_radius= 10";
  assert(parse_one(&settings, blur_leading_ws) == BORDER_UPDATE_MASK_ALL);
  assert(settings.blur_radius == 10.0f);
  char blur_trailing_ws[] = "blur_radius=10 ";
  assert(parse_one(&settings, blur_trailing_ws) == 0);
  assert(settings.blur_radius == 10.0f);
  char blur_trailing[] = "blur_radius=10px";
  assert(parse_one(&settings, blur_trailing) == 0);
  char blur_negative[] = "blur_radius=-1";
  assert(parse_one(&settings, blur_negative) == 0);
  assert(settings.blur_radius == 10.0f);

  char fade_duration_max[] = "fade_duration=60";
  assert(parse_one(&settings, fade_duration_max) == BORDER_UPDATE_MASK_SETTING);
  assert(settings.fade_duration == 60.0f);
  char fade_duration_trailing[] = "fade_duration=2px";
  assert(parse_one(&settings, fade_duration_trailing) == 0);
  char fade_duration_leading_ws[] = "fade_duration= 2";
  assert(parse_one(&settings, fade_duration_leading_ws) == 0);
  assert(settings.fade_duration == 60.0f);

  char animation_invalid[] = "animation=fade,bogus";
  assert(parse_one(&settings, animation_invalid) == 0);
  assert(settings.animation == 0);
  char animation_empty[] = "animation=";
  assert(parse_one(&settings, animation_empty) == 0);
  assert(settings.animation == 0);
  char animation_none_combined[] = "animation=none,pulse";
  assert(parse_one(&settings, animation_none_combined) == 0);
  assert(settings.animation == 0);
  char animation_valid[] = "animation=fade,pulse";
  assert(parse_one(&settings, animation_valid) == BORDER_UPDATE_MASK_ANIMATION);
  assert(settings.animation == (ANIM_FADE | ANIM_PULSE));

  char invalid_style[] = "style=roundish";
  assert(parse_one(&settings, invalid_style) == 0);
  assert(settings.border_style == BORDER_STYLE_ROUND);

  char apply_to[] = "apply-to=4294967295";
  assert(parse_one(&settings, apply_to) == BORDER_UPDATE_MASK_SETTING);
  assert(settings.apply_to == UINT32_MAX);
  char apply_to_overflow[] = "apply-to=4294967296";
  assert(parse_one(&settings, apply_to_overflow) == 0);
  char apply_to_trailing[] = "apply-to=42window";
  assert(parse_one(&settings, apply_to_trailing) == 0);
  char apply_to_zero[] = "apply-to=0";
  assert(parse_one(&settings, apply_to_zero) == 0);
  assert(settings.apply_to == UINT32_MAX);

  char blacklist[] = "blacklist=Safari";
  assert(parse_one(&settings, blacklist) == BORDER_UPDATE_MASK_RECREATE_ALL);
  struct settings snapshot;
  settings_snapshot(&snapshot, &settings);
  char replacement[] = "blacklist=kitty";
  assert(parse_one(&snapshot, replacement) == BORDER_UPDATE_MASK_RECREATE_ALL);
  assert(snapshot.owns_filter_tables);
  assert(table_find(&settings.blacklist, "safari"));
  assert(!table_find(&settings.blacklist, "kitty"));
  assert(table_find(&snapshot.blacklist, "kitty"));

  char title_rules[] = "blacklist=kitty:^Scratch$,Safari";
  assert(parse_one(&settings, title_rules) == BORDER_UPDATE_MASK_RECREATE_ALL);
  struct app_rule* kitty = table_find(&settings.blacklist, "kitty");
  assert(kitty && !kitty->match_all_windows && kitty->pattern_count == 1);
  assert(app_rule_matches(kitty, "Scratch"));
  assert(!app_rule_matches(kitty, "Terminus"));
  struct app_rule* safari = table_find(&settings.blacklist, "safari");
  assert(safari && safari->match_all_windows);
  char invalid_rule[] = "blacklist=kitty:[";
  assert(parse_one(&settings, invalid_rule) == 0);
  assert(settings.blacklist_enabled);
  kitty = table_find(&settings.blacklist, "kitty");
  assert(kitty && !kitty->match_all_windows && kitty->pattern_count == 1);
  assert(app_rule_matches(kitty, "Scratch"));
  assert(table_find(&settings.blacklist, "safari"));

  char clear_rule[] = "blacklist=";
  assert(parse_one(&settings, clear_rule) == BORDER_UPDATE_MASK_RECREATE_ALL);
  assert(!table_find(&settings.blacklist, "kitty"));
  assert(!table_find(&settings.blacklist, "safari"));

  char oversized[SETTINGS_MAX_TOKEN_LENGTH + 2];
  memset(oversized, 'x', sizeof(oversized) - 1);
  oversized[sizeof(oversized) - 1] = '\0';
  assert(parse_one(&settings, oversized) == 0);

  settings_destroy(&snapshot);
  settings_destroy(&settings);
  puts("strict parser bounds: ok");
  return 0;
}
