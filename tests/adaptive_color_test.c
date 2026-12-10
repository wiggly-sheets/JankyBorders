#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/adaptive_color.h"

// Uniform gray 180 has linear-sRGB luminance about 0.456 (light) and gray
// 32 about 0.014 (dark). Both sit far from the black/white palette initial
// threshold of 0.179, so the expected border colors below follow from the
// threshold alone, with no previous cache to add hysteresis.

static void set_pixel(uint8_t* pixels, size_t x, size_t y, uint8_t gray) {
  uint8_t* pixel = pixels + (y * ADAPTIVE_COLOR_IMAGE_WIDTH + x) * 4u;
  pixel[0] = gray;
  pixel[1] = gray;
  pixel[2] = gray;
  pixel[3] = UINT8_MAX;
}

static int in_left_region(size_t x, size_t y) {
  return x >= ADAPTIVE_COLOR_OUTER_SKIP
         && x < ADAPTIVE_COLOR_OUTER_SKIP + ADAPTIVE_COLOR_INNER_DEPTH
         && y >= ADAPTIVE_COLOR_ENDPOINT_SKIP
         && y < ADAPTIVE_COLOR_IMAGE_HEIGHT - ADAPTIVE_COLOR_ENDPOINT_SKIP;
}

static int in_sampled_region(size_t x, size_t y) {
  size_t end = ADAPTIVE_COLOR_IMAGE_WIDTH - ADAPTIVE_COLOR_ENDPOINT_SKIP;
  int top = x >= ADAPTIVE_COLOR_ENDPOINT_SKIP && x < end
            && y >= ADAPTIVE_COLOR_OUTER_SKIP
            && y < ADAPTIVE_COLOR_OUTER_SKIP + ADAPTIVE_COLOR_INNER_DEPTH;
  int right = x >= ADAPTIVE_COLOR_IMAGE_WIDTH - ADAPTIVE_COLOR_OUTER_SKIP
                    - ADAPTIVE_COLOR_INNER_DEPTH
              && x < ADAPTIVE_COLOR_IMAGE_WIDTH - ADAPTIVE_COLOR_OUTER_SKIP
              && y >= ADAPTIVE_COLOR_ENDPOINT_SKIP && y < end;
  int bottom = x >= ADAPTIVE_COLOR_ENDPOINT_SKIP && x < end
               && y >= ADAPTIVE_COLOR_IMAGE_HEIGHT - ADAPTIVE_COLOR_OUTER_SKIP
                              - ADAPTIVE_COLOR_INNER_DEPTH
               && y < ADAPTIVE_COLOR_IMAGE_HEIGHT - ADAPTIVE_COLOR_OUTER_SKIP;
  return top || right || bottom || in_left_region(x, y);
}

static void test_dominant_edge_color_wins_over_outliers(void) {
  static uint8_t pixels[ADAPTIVE_COLOR_IMAGE_WIDTH
                        * ADAPTIVE_COLOR_IMAGE_HEIGHT * 4u];
  // Light background everywhere, dark along the left edge. One pixel in ten
  // inside the sampled regions is flipped to the opposite extreme; ten
  // percent cannot move the median, so each side must still resolve from
  // its dominant color.
  for (size_t y = 0; y < ADAPTIVE_COLOR_IMAGE_HEIGHT; ++y) {
    for (size_t x = 0; x < ADAPTIVE_COLOR_IMAGE_WIDTH; ++x) {
      uint8_t gray = in_left_region(x, y) ? 32 : 180;
      if (in_sampled_region(x, y) && (x + y) % 10u == 0) {
        gray = in_left_region(x, y) ? UINT8_MAX : 0;
      }
      set_pixel(pixels, x, y, gray);
    }
  }

  const uint32_t fallback[ADAPTIVE_COLOR_SIDE_COUNT] = {
    UINT32_C(0xff123456),
    UINT32_C(0xff123456),
    UINT32_C(0xff123456),
    UINT32_C(0xff123456),
  };
  struct adaptive_color_result result = { 0 };
  assert(adaptive_color_analyze_bgra_with_palette(
             pixels,
             sizeof(pixels),
             ADAPTIVE_COLOR_IMAGE_WIDTH,
             ADAPTIVE_COLOR_IMAGE_HEIGHT,
             ADAPTIVE_COLOR_IMAGE_WIDTH * 4u,
             &ADAPTIVE_COLOR_PALETTE_BLACK_WHITE,
             NULL,
             fallback,
             &result)
         == ADAPTIVE_COLOR_OK);

  assert(result.sampled_mask
         == (ADAPTIVE_COLOR_SIDE_MASK(0) | ADAPTIVE_COLOR_SIDE_MASK(1)
             | ADAPTIVE_COLOR_SIDE_MASK(2) | ADAPTIVE_COLOR_SIDE_MASK(3)));
  assert(result.cache_mask == result.sampled_mask);

  // Light edges take the palette on-light color, the dark left edge takes
  // the on-dark color, and no side falls back.
  assert(result.colors[ADAPTIVE_COLOR_SIDE_TOP]
         == ADAPTIVE_COLOR_PALETTE_BLACK_WHITE.on_light);
  assert(result.colors[ADAPTIVE_COLOR_SIDE_RIGHT]
         == ADAPTIVE_COLOR_PALETTE_BLACK_WHITE.on_light);
  assert(result.colors[ADAPTIVE_COLOR_SIDE_BOTTOM]
         == ADAPTIVE_COLOR_PALETTE_BLACK_WHITE.on_light);
  assert(result.colors[ADAPTIVE_COLOR_SIDE_LEFT]
         == ADAPTIVE_COLOR_PALETTE_BLACK_WHITE.on_dark);

}


static int rect_almost_equal(struct adaptive_color_rect rect,
                             double x,
                             double y,
                             double width,
                             double height) {
  return fabs(rect.x - x) < 1e-9
         && fabs(rect.y - y) < 1e-9
         && fabs(rect.width - width) < 1e-9
         && fabs(rect.height - height) < 1e-9;
}

static void test_map_frame_inside_display(void) {
  struct adaptive_color_capture_mapping mapping;
  assert(adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 0, 0, 1000, 500 },
      (struct adaptive_color_rect){ 100, 50, 400, 200 },
      2000,
      1000,
      &mapping));
  assert(rect_almost_equal(mapping.sample_rect, 200, 100, 800, 400));
  assert(rect_almost_equal(mapping.normalized_rect, 0, 0, 128, 128));
}

static void test_map_frame_partially_outside_display(void) {
  struct adaptive_color_capture_mapping mapping;
  assert(adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 0, 0, 1000, 1000 },
      (struct adaptive_color_rect){ -200, -100, 400, 400 },
      500,
      500,
      &mapping));
  assert(rect_almost_equal(mapping.sample_rect, 0, 0, 100, 150));
  assert(rect_almost_equal(mapping.normalized_rect, 64, 32, 64, 96));
}

static void test_map_frame_on_offset_display_nonuniform_scale(void) {
  struct adaptive_color_capture_mapping mapping;
  assert(adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 1920, 0, 2560, 1440 },
      (struct adaptive_color_rect){ 2000, 100, 800, 600 },
      1280,
      1440,
      &mapping));
  assert(rect_almost_equal(mapping.sample_rect, 40, 100, 400, 600));
  assert(rect_almost_equal(mapping.normalized_rect, 0, 0, 128, 128));
}

static void test_map_frame_rejects_invalid(void) {
  struct adaptive_color_capture_mapping mapping;
  assert(!adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 0, 0, 100, 100 },
      (struct adaptive_color_rect){ 200, 200, 50, 50 },
      100,
      100,
      &mapping));
  assert(!adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 0, 0, 0, 100 },
      (struct adaptive_color_rect){ 0, 0, 50, 50 },
      100,
      100,
      &mapping));
  assert(!adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 0, 0, 100, 100 },
      (struct adaptive_color_rect){ 0, 0, 50, 50 },
      0,
      100,
      &mapping));
  assert(!adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 0, 0, INFINITY, 100 },
      (struct adaptive_color_rect){ 0, 0, 50, 50 },
      100,
      100,
      &mapping));
  assert(!adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 0, 0, 100, 100 },
      (struct adaptive_color_rect){ 0, 0, 50, 50 },
      100,
      100,
      NULL));
}

static void test_extract_clips_offscreen_side(void) {
  static uint8_t source[100 * 100 * 4u];
  for (size_t index = 0; index < 100u * 100u; ++index) {
    source[index * 4u + 0] = 32;
    source[index * 4u + 1] = 32;
    source[index * 4u + 2] = 32;
    source[index * 4u + 3] = UINT8_MAX;
  }

  struct adaptive_color_capture_mapping mapping;
  assert(adaptive_color_map_frame_to_capture(
      (struct adaptive_color_rect){ 0, 0, 100, 100 },
      (struct adaptive_color_rect){ -50, 0, 100, 100 },
      100,
      100,
      &mapping));
  assert(rect_almost_equal(mapping.sample_rect, 0, 0, 50, 100));
  assert(rect_almost_equal(mapping.normalized_rect, 64, 0, 64, 128));

  static uint8_t normalized[ADAPTIVE_COLOR_IMAGE_WIDTH
                            * ADAPTIVE_COLOR_IMAGE_HEIGHT * 4u];
  assert(adaptive_color_extract_capture_rect(source,
                                             sizeof(source),
                                             100,
                                             100,
                                             100u * 4u,
                                             &mapping,
                                             normalized,
                                             sizeof(normalized))
         == ADAPTIVE_COLOR_OK);
  const uint8_t* padded = normalized + (64u * ADAPTIVE_COLOR_IMAGE_WIDTH + 10u) * 4u;
  const uint8_t* sampled = normalized + (64u * ADAPTIVE_COLOR_IMAGE_WIDTH + 100u) * 4u;
  assert(padded[3] == 0);
  assert(sampled[0] == 32 && sampled[3] == UINT8_MAX);

  assert(adaptive_color_extract_capture_rect(source,
                                             sizeof(source),
                                             100,
                                             100,
                                             100u * 4u,
                                             &mapping,
                                             normalized,
                                             sizeof(normalized) - 1u)
         == ADAPTIVE_COLOR_BUFFER_TOO_SMALL);
  assert(adaptive_color_extract_capture_rect(NULL,
                                             sizeof(source),
                                             100,
                                             100,
                                             100u * 4u,
                                             &mapping,
                                             normalized,
                                             sizeof(normalized))
         == ADAPTIVE_COLOR_INVALID_ARGUMENT);

  const uint32_t fallback[ADAPTIVE_COLOR_SIDE_COUNT] = {
    UINT32_C(0xff123456),
    UINT32_C(0xff123456),
    UINT32_C(0xff123456),
    UINT32_C(0xff123456),
  };
  struct adaptive_color_result result = { 0 };
  assert(adaptive_color_analyze_bgra_with_palette(
             normalized,
             sizeof(normalized),
             ADAPTIVE_COLOR_IMAGE_WIDTH,
             ADAPTIVE_COLOR_IMAGE_HEIGHT,
             ADAPTIVE_COLOR_IMAGE_WIDTH * 4u,
             &ADAPTIVE_COLOR_PALETTE_BLACK_WHITE,
             NULL,
             fallback,
             &result)
         == ADAPTIVE_COLOR_OK);
  // Left edge is off the display and stays transparent, so it is not sampled.
  assert(result.sampled_mask
         == (ADAPTIVE_COLOR_SIDE_MASK(ADAPTIVE_COLOR_SIDE_TOP)
             | ADAPTIVE_COLOR_SIDE_MASK(ADAPTIVE_COLOR_SIDE_RIGHT)
             | ADAPTIVE_COLOR_SIDE_MASK(ADAPTIVE_COLOR_SIDE_BOTTOM)));
  assert(result.colors[ADAPTIVE_COLOR_SIDE_LEFT] == fallback[ADAPTIVE_COLOR_SIDE_LEFT]);
  assert(result.colors[ADAPTIVE_COLOR_SIDE_RIGHT]
         == ADAPTIVE_COLOR_PALETTE_BLACK_WHITE.on_dark);
}

int main(void) {
  test_dominant_edge_color_wins_over_outliers();
  test_map_frame_inside_display();
  test_map_frame_partially_outside_display();
  test_map_frame_on_offset_display_nonuniform_scale();
  test_map_frame_rejects_invalid();
  test_extract_clips_offscreen_side();
  puts("adaptive color median over synthetic BGRA edges: ok");
  return 0;
}
