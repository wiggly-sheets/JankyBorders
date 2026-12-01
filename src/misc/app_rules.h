#pragma once

#include <regex.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

struct app_rule_pattern {
  regex_t regex;
  char* source;
};

struct app_rule {
  bool match_all_windows;
  size_t pattern_count;
  struct app_rule_pattern* patterns;
};

static inline struct app_rule* app_rule_create(void) {
  return calloc(1, sizeof(struct app_rule));
}

static inline void app_rule_free(struct app_rule* rule) {
  if (!rule) return;
  for (size_t i = 0; i < rule->pattern_count; ++i) {
    regfree(&rule->patterns[i].regex);
    free(rule->patterns[i].source);
  }
  free(rule->patterns);
  free(rule);
}

static inline bool app_rule_add_pattern(struct app_rule* rule,
                                        const char* source) {
  struct app_rule_pattern* patterns = realloc(rule->patterns,
      (rule->pattern_count + 1) * sizeof(struct app_rule_pattern));
  if (!patterns) return false;
  rule->patterns = patterns;

  struct app_rule_pattern* pattern = &rule->patterns[rule->pattern_count];
  if (regcomp(&pattern->regex, source, REG_EXTENDED | REG_NOSUB) != 0) {
    return false;
  }
  pattern->source = strdup(source);
  if (!pattern->source) {
    regfree(&pattern->regex);
    return false;
  }
  ++rule->pattern_count;
  return true;
}

static inline struct app_rule* app_rule_clone(const struct app_rule* rule) {
  if (!rule) return NULL;
  struct app_rule* copy = app_rule_create();
  if (!copy) return NULL;
  copy->match_all_windows = rule->match_all_windows;
  for (size_t i = 0; i < rule->pattern_count; ++i) {
    if (!app_rule_add_pattern(copy, rule->patterns[i].source)) {
      app_rule_free(copy);
      return NULL;
    }
  }
  return copy;
}

static inline bool app_rule_matches(const struct app_rule* rule,
                                    const char* title) {
  if (!rule) return false;
  if (rule->match_all_windows) return true;
  if (!title) title = "";
  for (size_t i = 0; i < rule->pattern_count; ++i) {
    if (regexec(&rule->patterns[i].regex, title, 0, NULL, 0) == 0) {
      return true;
    }
  }
  return false;
}
