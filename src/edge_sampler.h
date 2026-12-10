#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "adaptive_color.h"
#include "screen_capture.h"

enum edge_sampler_status {
  EDGE_SAMPLER_OK = 0,
  EDGE_SAMPLER_UNSUPPORTED,
  EDGE_SAMPLER_CAPTURE_PERMISSION_DENIED,
  EDGE_SAMPLER_WINDOW_NOT_FOUND,
  EDGE_SAMPLER_CONTENT_UNAVAILABLE,
  EDGE_SAMPLER_CAPTURE_FAILED,
  EDGE_SAMPLER_INVALID_IMAGE,
  EDGE_SAMPLER_ANALYSIS_FAILED,
};

struct edge_sampler_result {
  enum edge_sampler_status status;
  uint32_t wid;
  uint64_t generation;

  bool has_analysis;
  enum adaptive_color_status analysis_status;
  struct adaptive_color_result analysis;
};

typedef void (*edge_sampler_callback)(const struct edge_sampler_result* result,
                                      void* context);

// Captures the display excluding wid, analyzes the pixels behind its
// frame, and falls back to capturing wid itself when no display intersects
// the frame. Analysis uses a fixed-size BGRA/SDR image.
// palette, previous, and fallback are copied before this function returns, so
// callers do not need to keep them alive. callback is always delivered on the
// main queue. The caller owns context and must keep it alive until callback
// returns.
void edge_sampler_capture(uint32_t wid,
                          uint64_t generation,
                          const struct adaptive_color_palette* palette,
                          const struct adaptive_color_cache* previous,
                          const uint32_t fallback[ADAPTIVE_COLOR_SIDE_COUNT],
                          edge_sampler_callback callback,
                          void* context);
