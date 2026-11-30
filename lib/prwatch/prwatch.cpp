#include "prwatch.h"
#include <stdio.h>

static bool validUser(const char *user) {
  if (!user || !*user) return false;
  for (const char *p = user; *p; p++) {
    char c = *p;
    bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '-';
    if (!ok) return false;
  }
  return true;
}

bool prSearchUrl(PrQuery q, const char *user, char *out, size_t outLen) {
  if (!out || outLen == 0 || !validUser(user)) return false;
  const char *fmt = (q == PR_FAILING)
      ? "https://api.github.com/search/issues?q=is%%3Apr+is%%3Aopen+author%%3A%s+status%%3Afailure&per_page=1"
      : "https://api.github.com/search/issues?q=is%%3Apr+is%%3Aopen+review-requested%%3A%s&per_page=1";
  int n = snprintf(out, outLen, fmt, user);
  return n > 0 && (size_t)n < outLen;
}

int prTotalCount(JsonVariantConst doc) {
  JsonVariantConst v = doc["total_count"];
  if (!v.is<int>()) return -1;
  int n = v.as<int>();
  return n < 0 ? -1 : n;
}
