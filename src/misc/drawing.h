#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <math.h>

#define GRADIENT_MAX_STOPS 16

static inline uint32_t colors_lerp(uint32_t from, uint32_t to, float t);

enum gradient_animation {
  GRADIENT_ANIM_NONE = 0,
  GRADIENT_ANIM_CYCLE,
  GRADIENT_ANIM_SPIN,
};

struct gradient_stop {
  uint32_t color;
  float position;
};

struct gradient {
  // Legacy direction pairs used by gradient(top_left=...,bottom_right=...).
  enum { TL_TO_BR, TR_TO_BL } direction;
  uint32_t color1;
  uint32_t color2;
  // Multi-stop/angle form used by gradient(angle=...,0x...).
  float angle;
  uint8_t stop_count;
  struct gradient_stop stops[GRADIENT_MAX_STOPS];
  uint8_t anim_mode;
  float anim_duration;
};

static inline int gradient_count(const struct gradient* gradient) {
  return gradient->stop_count >= 2 ? gradient->stop_count : 2;
}

static inline uint32_t gradient_stop_color(const struct gradient* gradient, int index) {
  if (gradient->stop_count >= 2) return gradient->stops[index].color;
  return index == 0 ? gradient->color1 : gradient->color2;
}

static inline float gradient_stop_position(const struct gradient* gradient, int index) {
  if (gradient->stop_count >= 2) return gradient->stops[index].position;
  return index == 0 ? 0.f : 1.f;
}

static inline uint32_t gradient_color_at(const struct gradient* gradient, float t) {
  t = fmaxf(0.f, fminf(t, 1.f));
  int count = gradient_count(gradient);
  for (int i = 1; i < count; ++i) {
    float previous = gradient_stop_position(gradient, i - 1);
    float current = gradient_stop_position(gradient, i);
    if (t <= current) {
      float span = current - previous;
      float local = span > 0.f ? (t - previous) / span : 0.f;
      return colors_lerp(gradient_stop_color(gradient, i - 1),
                         gradient_stop_color(gradient, i),
                         local);
    }
  }
  return gradient_stop_color(gradient, count - 1);
}

static inline void colors_from_hex(uint32_t hex, float* a, float* r, float* g, float* b) {
  *a = ((hex >> 24) & 0xff) / 255.f;
  *r = ((hex >> 16) & 0xff) / 255.f;
  *g = ((hex >> 8) & 0xff) / 255.f;
  *b = ((hex >> 0) & 0xff) / 255.f;
}

static inline uint32_t colors_lerp(uint32_t from, uint32_t to, float t) {
  float a1, r1, g1, b1;
  float a2, r2, g2, b2;
  colors_from_hex(from, &a1, &r1, &g1, &b1);
  colors_from_hex(to, &a2, &r2, &g2, &b2);

  r1 *= a1; g1 *= a1; b1 *= a1;
  r2 *= a2; g2 *= a2; b2 *= a2;

  float a = a1 + t * (a2 - a1);
  float r = r1 + t * (r2 - r1);
  float g = g1 + t * (g2 - g1);
  float b = b1 + t * (b2 - b1);

  // Undo premultiplication; the packed form is straight alpha.
  if (a == 0.f) {
    r = 0.f;
    g = 0.f;
    b = 0.f;
  } else {
    r /= a;
    g /= a;
    b /= a;
  }

  uint32_t ia = (uint32_t)lroundf(fmaxf(0.f, fminf(a * 255.f, 255.f)));
  uint32_t ir = (uint32_t)lroundf(fmaxf(0.f, fminf(r * 255.f, 255.f)));
  uint32_t ig = (uint32_t)lroundf(fmaxf(0.f, fminf(g * 255.f, 255.f)));
  uint32_t ib = (uint32_t)lroundf(fmaxf(0.f, fminf(b * 255.f, 255.f)));
  return (ia << 24) | (ir << 16) | (ig << 8) | ib;
}

static inline uint32_t colors_rotate_hue(uint32_t color, float shift) {
  float a, r, g, b;
  colors_from_hex(color, &a, &r, &g, &b);
  float max = fmaxf(r, fmaxf(g, b));
  float min = fminf(r, fminf(g, b));
  float delta = max - min;
  float h = 0.f;
  if (delta > 0.f) {
    if (max == r) h = fmodf((g - b) / delta, 6.f);
    else if (max == g) h = (b - r) / delta + 2.f;
    else h = (r - g) / delta + 4.f;
    h /= 6.f;
  }
  h = fmodf(h + shift, 1.f);
  if (h < 0.f) h += 1.f;
  float s = max > 0.f ? delta / max : 0.f;
  float v = max;
  float sector = h * 6.f;
  int i = (int)floorf(sector);
  float f = sector - (float)i;
  float p = v * (1.f - s);
  float q = v * (1.f - s * f);
  float u = v * (1.f - s * (1.f - f));
  float rr, gg, bb;
  switch (i % 6) {
  case 0: rr = v; gg = u; bb = p; break;
  case 1: rr = q; gg = v; bb = p; break;
  case 2: rr = p; gg = v; bb = u; break;
  case 3: rr = p; gg = q; bb = v; break;
  case 4: rr = u; gg = p; bb = v; break;
  default: rr = v; gg = p; bb = q; break;
  }
  uint32_t ia = (uint32_t)lroundf(fmaxf(0.f, fminf(a * 255.f, 255.f)));
  uint32_t ir = (uint32_t)lroundf(fmaxf(0.f, fminf(rr * 255.f, 255.f)));
  uint32_t ig = (uint32_t)lroundf(fmaxf(0.f, fminf(gg * 255.f, 255.f)));
  uint32_t ib = (uint32_t)lroundf(fmaxf(0.f, fminf(bb * 255.f, 255.f)));
  return (ia << 24) | (ir << 16) | (ig << 8) | ib;
}

static inline void drawing_set_fill(CGContextRef context, uint32_t color) {
  float a,r,g,b;
  colors_from_hex(color, &a, &r, &g, &b);
  CGContextSetRGBFillColor(context, r, g, b, a);
}

static inline void drawing_set_stroke(CGContextRef context, uint32_t color) {
  float a,r,g,b;
  colors_from_hex(color, &a, &r, &g, &b);
  CGContextSetRGBStrokeColor(context, r, g, b, a);
}

static inline void drawing_set_stroke_and_fill(CGContextRef context, uint32_t color, float glow) {
  float a,r,g,b;
  colors_from_hex(color, &a, &r, &g, &b);
  CGContextSetRGBFillColor(context, r, g, b, a);
  CGContextSetRGBStrokeColor(context, r, g, b, a);

  if (glow > 0.f) {
    CGColorRef color_ref = CGColorCreateGenericRGB(r, g, b, glow);
    CGContextSetShadowWithColor(context, CGSizeZero, 10.0, color_ref);
    CGColorRelease(color_ref);
  }
}

static inline void drawing_clip_between_rect_and_path(CGContextRef context, CGRect frame, CGPathRef path) {
  CGMutablePathRef clip_path = CGPathCreateMutable();
  CGPathAddRect(clip_path, NULL, frame);
  CGPathAddPath(clip_path, NULL, path);
  CGContextAddPath(context, clip_path);
  CGContextEOClip(context);
  CFRelease(clip_path);
}

static inline void drawing_add_rect_with_inset(CGContextRef context, CGRect rect, float inset) {
  CGRect square_rect = CGRectInset(rect, inset, inset);
  CGPathRef square_path = CGPathCreateWithRect(square_rect, NULL);
  CGContextAddPath(context, square_path);
  CFRelease(square_path);
}

static inline void drawing_add_rounded_rect(CGContextRef context, CGRect rect, float border_radius) {
  CGPathRef stroke_path = CGPathCreateWithRoundedRect(rect,
                                                      border_radius,
                                                      border_radius,
                                                      NULL          );

  CGContextAddPath(context, stroke_path);
  CFRelease(stroke_path);
}

static inline void drawing_draw_square_with_inset(CGContextRef context, CGRect rect, float inset, bool fill) {
  drawing_add_rect_with_inset(context, rect, inset);
  if (fill) CGContextFillPath(context);
  else CGContextStrokePath(context);
}

static inline void drawing_draw_square_gradient_with_inset(CGContextRef context,CGGradientRef gradient, CGPoint dir[2], CGRect rect, float inset, bool fill) {
  drawing_add_rect_with_inset(context, rect, inset);
  if (!fill) CGContextReplacePathWithStrokedPath(context);
  CGContextClip(context);
  CGContextDrawLinearGradient(context, gradient, dir[0], dir[1], 0);
}

static inline void drawing_draw_rounded_rect_with_inset(CGContextRef context, CGRect rect, float border_radius, bool fill) {
  drawing_add_rounded_rect(context, rect, border_radius);
  if (fill) CGContextFillPath(context);
  else CGContextStrokePath(context);
}

static inline void drawing_draw_rounded_gradient_with_inset(CGContextRef context,CGGradientRef gradient, CGPoint dir[2], CGRect rect, float border_radius) {
  drawing_add_rounded_rect(context, rect, border_radius);
  CGContextReplacePathWithStrokedPath(context);
  CGContextClip(context);
  CGContextDrawLinearGradient(context, gradient, dir[0], dir[1], 0);
}

static inline void drawing_draw_filled_path(CGContextRef context, CGPathRef path, uint32_t color) {
  drawing_set_fill(context, color);
  drawing_set_stroke(context, 0);
  CGContextAddPath(context, path);
  CGContextFillPath(context);
}

static inline CGGradientRef drawing_create_gradient(const struct gradient* gradient, CGAffineTransform trans, CGPoint direction[2]) {
  int count = gradient_count(gradient);
  CGColorRef colors[GRADIENT_MAX_STOPS];
  CGFloat positions[GRADIENT_MAX_STOPS];
  for (int i = 0; i < count; ++i) {
    float a, r, g, b;
    colors_from_hex(gradient_stop_color(gradient, i), &a, &r, &g, &b);
    colors[i] = CGColorCreateSRGB(r, g, b, a);
    positions[i] = gradient_stop_position(gradient, i);
    if (!colors[i]) {
      for (int j = 0; j < i; ++j) CGColorRelease(colors[j]);
      return NULL;
    }
  }
  CFArrayRef cfc = CFArrayCreate(NULL,
                                 (const void **)colors,
                                 count,
                                 &kCFTypeArrayCallBacks);
  if (!cfc) {
    for (int i = 0; i < count; ++i) CGColorRelease(colors[i]);
    return NULL;
  }
  CGGradientRef result = CGGradientCreateWithColors(NULL, cfc, positions);
  CFRelease(cfc);
  for (int i = 0; i < count; ++i) CGColorRelease(colors[i]);

  if (gradient->stop_count >= 2) {
    // Degrees counter-clockwise from left-to-right, in the unflipped context.
    float radians = gradient->angle * 3.14159265358979f / 180.f;
    CGPoint center = CGPointMake(0.5f, 0.5f);
    CGPoint half = CGPointMake(cosf(radians) * 0.5f, sinf(radians) * 0.5f);
    direction[0] = CGPointMake(center.x - half.x, center.y - half.y);
    direction[1] = CGPointMake(center.x + half.x, center.y + half.y);
  } else {
    direction[0] = CGPointMake(0, 1);
    direction[1] = CGPointMake(1, 0);
    if (gradient->direction == TR_TO_BL) {
      direction[0] = CGPointMake(1, 1);
      direction[1] = CGPointZero;
    }
  }
  direction[0] = CGPointApplyAffineTransform(direction[0], trans);
  direction[1] = CGPointApplyAffineTransform(direction[1], trans);
  return result;
}

// Nine slice: a solid rounded border is four cached corner rasterisations plus
// one row (or column) of each, stretched along the edge. The bands are sliced
// out of the corners instead of filled as rects because a stroke edge and a
// fill edge do not rasterise identically, and the corners are not mirrored
// because CoreGraphics resamples a mirrored arc.
struct nine_slice {
  uint32_t color;
  float border_width;
  float outer_offset;
  float corner_radius;
  float inner_radius;
  float scale;
  bool uniform;
};

static inline bool drawing_nine_slice_equal(const struct nine_slice* a, const struct nine_slice* b) {
  return a->color         == b->color
      && a->border_width  == b->border_width
      && a->outer_offset  == b->outer_offset
      && a->corner_radius == b->corner_radius
      && a->inner_radius  == b->inner_radius
      && a->scale         == b->scale
      && a->uniform       == b->uniform;
}

// Distance from a frame corner past which nothing is curved anymore.
// The guard past ceilf(outer_offset + curved) must cover the straight
// profile the rasterizer samples at its cut: the layer template is
// stretched by the render server at contentsCenter starting at extent,
// so its edge resamples pixels either side of the cut, while the
// nine-slice corners are blitted 1:1 and only need the last straight
// row/column inside the tile. ceilf(...) + 1 would suffice for the
// blit, but the zone between +1 and +2 is straight by construction
// (curvature ends at or before ceilf(...)), so sharing the larger
// guard costs the nine-slice path one straight point per tile and
// keeps both rasterizers on one extent they cannot diverge on.
static inline float drawing_style_extent(float outer_offset,
                                         float corner_radius,
                                         float inner_radius) {
  float curved = corner_radius > inner_radius + 1.f
                 ? corner_radius
                 : inner_radius + 1.f;
  return ceilf(outer_offset + curved) + 2.f;
}

static inline float drawing_nine_slice_extent(const struct nine_slice* ns) {
  return drawing_style_extent(ns->outer_offset,
                              ns->corner_radius,
                              ns->inner_radius);
}

static inline void drawing_draw_round_solid(CGContextRef context, CGRect frame, CGRect bounds, const struct nine_slice* ns) {
  CGContextSaveGState(context);
  drawing_set_stroke_and_fill(context, ns->color, false);
  CGContextSetLineWidth(context, ns->border_width);

  CGMutablePathRef inner_clip_path = CGPathCreateMutable();
  CGPathAddRoundedRect(inner_clip_path,
                       NULL,
                       CGRectInset(bounds, 1.0, 1.0),
                       ns->inner_radius,
                       ns->inner_radius             );
  drawing_clip_between_rect_and_path(context, frame, inner_clip_path);
  CFRelease(inner_clip_path);

  if (ns->uniform) {
    drawing_draw_rounded_rect_with_inset(context,
                                         bounds,
                                         ns->corner_radius,
                                         true              );
  }
  drawing_draw_rounded_rect_with_inset(context,
                                       bounds,
                                       ns->corner_radius,
                                       false             );
  CGContextRestoreGState(context);
}

#define NINE_SLICE_BL 0
#define NINE_SLICE_BR 1
#define NINE_SLICE_TL 2
#define NINE_SLICE_TR 3

#define NINE_SLICE_LEFT   0
#define NINE_SLICE_RIGHT  1
#define NINE_SLICE_BOTTOM 2
#define NINE_SLICE_TOP    3

// Bands are one pixel along the edge, trimmed across it to the painted span:
// near is the distance from the frame edge to that span
struct nine_slice_cache {
  struct nine_slice key;
  CGImageRef corner[4];
  CGImageRef band[4];
  float near[4];
  float thickness[4];
};

static inline void drawing_nine_slice_release(struct nine_slice_cache* cache) {
  for (int i = 0; i < 4; ++i) {
    if (cache->band[i]) CGImageRelease(cache->band[i]);
    if (cache->corner[i]) CGImageRelease(cache->corner[i]);
    cache->band[i] = NULL;
    cache->corner[i] = NULL;
    cache->near[i] = 0.f;
    cache->thickness[i] = 0.f;
  }
}

// Renders a 2x2 corner square border, offset so that corner index lands in the
// bitmap. Device RGB keeps the colour conversion identical to the window's.
static inline CGContextRef drawing_nine_slice_corner(const struct nine_slice* ns, int index) {
  float extent = drawing_nine_slice_extent(ns);
  size_t pixels = (size_t)(extent * ns->scale + 0.5f);
  if (pixels == 0) return NULL;

  CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
  CGContextRef context = CGBitmapContextCreate(NULL,
                                               pixels,
                                               pixels,
                                               8,
                                               0,
                                               color_space,
                                               kCGImageAlphaPremultipliedFirst
                                               | kCGBitmapByteOrder32Host    );
  CGColorSpaceRelease(color_space);
  if (!context) return NULL;

  CGContextScaleCTM(context, ns->scale, ns->scale);
  CGContextTranslateCTM(context,
                        (index == NINE_SLICE_BR || index == NINE_SLICE_TR)
                        ? -extent : 0.f,
                        (index == NINE_SLICE_TL || index == NINE_SLICE_TR)
                        ? -extent : 0.f                                   );

  CGRect frame = { { 0.f, 0.f }, { 2.f * extent, 2.f * extent } };
  CGRect bounds = CGRectInset(frame, ns->outer_offset, ns->outer_offset);
  drawing_draw_round_solid(context, frame, bounds, ns);
  return context;
}

static inline void drawing_nine_slice_span(const uint8_t* pixels, size_t stride, size_t count, size_t* first, size_t* last) {
  *first = count;
  *last = 0;
  for (size_t i = 0; i < count; ++i) {
    const uint8_t* p = pixels + i * stride;
    if (p[0] || p[1] || p[2] || p[3]) {
      if (i < *first) *first = i;
      *last = i + 1;
    }
  }
  if (*first > *last) *first = *last;
}

static inline bool drawing_nine_slice_build(struct nine_slice_cache* cache, const struct nine_slice* ns) {
  drawing_nine_slice_release(cache);
  cache->key = *ns;

  float extent = drawing_nine_slice_extent(ns);
  float scale = ns->scale;
  size_t pixels = (size_t)(extent * scale + 0.5f);
  if (pixels == 0) return false;

  CGContextRef corner[4] = { NULL, NULL, NULL, NULL };
  bool ok = true;

  for (int i = 0; i < 4; ++i) {
    corner[i] = drawing_nine_slice_corner(ns, i);
    if (!corner[i]) ok = false;
  }

  for (int i = 0; ok && i < 4; ++i) {
    cache->corner[i] = CGBitmapContextCreateImage(corner[i]);
    if (!cache->corner[i]) ok = false;
  }

  for (int i = 0; ok && i < 4; ++i) {
    bool vertical = (i == NINE_SLICE_LEFT || i == NINE_SLICE_RIGHT);
    int source = i == NINE_SLICE_RIGHT ? NINE_SLICE_BR
               : i == NINE_SLICE_TOP   ? NINE_SLICE_TL
                                       : NINE_SLICE_BL;

    const uint8_t* data = CGBitmapContextGetData(corner[source]);
    size_t row_bytes = CGBitmapContextGetBytesPerRow(corner[source]);
    size_t first, last;

    // The row (or column) of the corner farthest from its edge is the profile
    // of the straight band; image row 0 is the top row
    if (vertical) {
      drawing_nine_slice_span(data, 4, pixels, &first, &last);
    } else {
      drawing_nine_slice_span(data + (pixels - 1) * 4, row_bytes, pixels,
                              &first, &last                             );
    }

    if (last <= first) {
      cache->thickness[i] = 0.f;
      continue;
    }

    CGRect slice = vertical
                   ? CGRectMake((float)first, 0.f, (float)(last - first), 1.f)
                   : CGRectMake((float)(pixels - 1), (float)first,
                                1.f, (float)(last - first));
    cache->band[i] = CGImageCreateWithImageInRect(cache->corner[source], slice);
    if (!cache->band[i]) { ok = false; break; }

    cache->thickness[i] = (float)(last - first) / scale;

    cache->near[i] = (i == NINE_SLICE_LEFT || i == NINE_SLICE_TOP)
                     ? (float)first / scale
                     : extent - (float)last / scale;
  }

  for (int i = 0; i < 4; ++i) if (corner[i]) CGContextRelease(corner[i]);
  if (!ok) drawing_nine_slice_release(cache);
  return ok;
}

static inline void drawing_draw_nine_slice(CGContextRef context, CGRect frame, const struct nine_slice_cache* cache) {
  float extent = drawing_nine_slice_extent(&cache->key);
  float width = frame.size.width;
  float height = frame.size.height;
  float span_x = width - 2.f * extent;
  float span_y = height - 2.f * extent;
  float far_x = width - extent;
  float far_y = height - extent;

  float x = frame.origin.x;
  float y = frame.origin.y;

  const float* near = cache->near;
  const float* thick = cache->thickness;

  CGRect corners[4] = {
    { { x,         y         }, { extent, extent } },
    { { x + far_x, y         }, { extent, extent } },
    { { x,         y + far_y }, { extent, extent } },
    { { x + far_x, y + far_y }, { extent, extent } },
  };

  CGRect bands[4] = {
    { { x + near[0], y + extent }, { thick[0], span_y } },
    { { x + width - near[1] - thick[1], y + extent }, { thick[1], span_y } },
    { { x + extent, y + near[2] }, { span_x, thick[2] } },
    { { x + extent, y + height - near[3] - thick[3] }, { span_x, thick[3] } },
  };

  CGContextSaveGState(context);
  CGContextSetInterpolationQuality(context, kCGInterpolationNone);

  for (int i = 0; i < 4; ++i)
    CGContextDrawImage(context, corners[i], cache->corner[i]);

  for (int i = 0; i < 4; ++i) {
    bool vertical = (i == NINE_SLICE_LEFT || i == NINE_SLICE_RIGHT);
    if (!cache->band[i]) continue;
    if ((vertical ? span_y : span_x) <= 0.f) continue;
    CGContextDrawImage(context, bands[i], cache->band[i]);
  }

  CGContextRestoreGState(context);
}
