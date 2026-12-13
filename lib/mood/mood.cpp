#include "mood.h"

static float tempC(int temp, bool fahrenheit) {
  return fahrenheit ? ((float)temp - 32.0f) * 5.0f / 9.0f : (float)temp;
}

static bool inRange(int v, int lo, int hi) { return v >= lo && v <= hi; }

uint8_t weatherMood(int code, int temp, bool fahrenheit, bool isDay) {
  if (!isDay) return MOOD_NORMAL;
  if (inRange(code, 0, 2)) {
    float c = tempC(temp, fahrenheit);
    return (c >= 15.0f && c <= 28.0f) ? MOOD_HAPPY : MOOD_NORMAL;
  }
  if (inRange(code, 51, 67) || inRange(code, 80, 82)) return MOOD_SAD;
  if (inRange(code, 95, 99)) return MOOD_SUSPICIOUS;
  if (inRange(code, 71, 77) || inRange(code, 85, 86)) return MOOD_EXCITED;
  return MOOD_NORMAL;
}

WeatherBucket weatherBucket(int code, int temp, bool fahrenheit, bool isDay) {
  if (!isDay) return WB_UNKNOWN;
  switch (weatherMood(code, temp, fahrenheit, isDay)) {
    case MOOD_HAPPY: return WB_GOOD;
    case MOOD_SAD:
    case MOOD_SUSPICIOUS:
    case MOOD_EXCITED: return WB_BAD;
    default: return WB_NEUTRAL;
  }
}

bool weatherImproved(WeatherBucket prev, WeatherBucket next) {
  return next == WB_GOOD && (prev == WB_BAD || prev == WB_NEUTRAL);
}

bool WeatherWatch::feed(WeatherBucket b, uint32_t updatedAt) {
  bool fire = has && (uint32_t)(updatedAt - prevAt) <= MOOD_WEATHER_STALE_MS &&
              weatherImproved(prev, b);
  prev = b; prevAt = updatedAt; has = true;
  return fire;
}

bool manualHoldActive(const MoodInputs &in) {
  return in.manualSet && (uint32_t)(in.now - in.manualAt) < MOOD_MANUAL_HOLD_MS;
}

MoodPick resolveMood(const MoodInputs &in) {
  if (in.transientSet && (int32_t)(in.now - in.transientUntil) < 0)
    return { in.transientMood, ML_TRANSIENT };
  if (manualHoldActive(in)) return { in.manualMood, ML_MANUAL };
  if (in.night) return { MOOD_SLEEPY, ML_NIGHT };
  if (in.prValid && (uint32_t)(in.now - in.prAt) < MOOD_PR_STALE_MS) {
    if (in.prFailing > 0) return { MOOD_ANGRY, ML_PR };
    if (in.prReview > 0) return { MOOD_SUSPICIOUS, ML_PR };
  }
  if (in.weatherValid && (uint32_t)(in.now - in.weatherAt) < MOOD_WEATHER_STALE_MS) {
    uint8_t m = weatherMood(in.code, in.temp, in.fahrenheit, in.isDay);
    if (m != MOOD_NORMAL) return { m, ML_WEATHER };
  }
  return { MOOD_NORMAL, ML_DEFAULT };
}

const char *moodLayerName(MoodLayer l) {
  switch (l) {
    case ML_TRANSIENT: return "transient";
    case ML_MANUAL: return "manual";
    case ML_NIGHT: return "night";
    case ML_PR: return "pr";
    case ML_WEATHER: return "weather";
    default: return "default";
  }
}
