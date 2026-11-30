#pragma once
// GitHub pull request watch: search URLs and result parsing for the
// unauthenticated search API. Pure C++ with no Arduino headers, so it is
// unit-tested on the PC (pio test -e native) and compiled into the firmware.
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

enum PrQuery : uint8_t { PR_FAILING, PR_REVIEW };

// Writes the search URL for `q` and `user` to `out`. False if user is null or
// empty, has a char outside [A-Za-z0-9-], or out is too small.
bool prSearchUrl(PrQuery q, const char *user, char *out, size_t outLen);

// total_count if it is a non-negative integer, else -1.
int prTotalCount(JsonVariantConst doc);
