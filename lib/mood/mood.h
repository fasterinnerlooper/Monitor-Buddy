#pragma once
// Reactive face mood: layered resolver and weather watch. Pure C++ with no
// Arduino headers, so it is unit-tested on the PC (pio test -e native) and
// compiled into the firmware.
//
// Layers, highest first: transient > manual hold > night > PR alert
// (failing beats review) > weather > NORMAL.
#include <stdint.h>

// Face moods. Values match the face renderer's mood table.
#define MOOD_NORMAL     0
#define MOOD_HAPPY      1
#define MOOD_SURPRISED  2
#define MOOD_SLEEPY     3
#define MOOD_ANGRY      4
#define MOOD_SAD        5
#define MOOD_EXCITED    6
#define MOOD_LOVE       7
#define MOOD_SUSPICIOUS 8
#define FACE_MOOD_COUNT 9

static const uint32_t MOOD_MANUAL_HOLD_MS   = 600000;   // manual mood holds 10 min
static const uint32_t MOOD_SPIN_MS          = 3000;     // spin transient (SURPRISED)
static const uint32_t MOOD_IMPROVED_MS      = 60000;    // weather-improved (EXCITED)
static const uint32_t MOOD_PR_STALE_MS      = 1800000;  // PR data older than 30 min is ignored
static const uint32_t MOOD_WEATHER_STALE_MS = 3600000;  // weather older than 60 min is ignored

enum WeatherBucket : uint8_t { WB_UNKNOWN, WB_GOOD, WB_NEUTRAL, WB_BAD };

// Mood for a weather reading. WMO `code`, `temp` in C or F. Night -> NORMAL.
uint8_t       weatherMood(int code, int temp, bool fahrenheit, bool isDay);
// Coarse quality of a reading. Night -> WB_UNKNOWN.
WeatherBucket weatherBucket(int code, int temp, bool fahrenheit, bool isDay);
// True for BAD or NEUTRAL turning GOOD.
bool          weatherImproved(WeatherBucket prev, WeatherBucket next);

// Feed each new reading once. Returns true when EXCITED should fire: the
// previous reading exists, is at most MOOD_WEATHER_STALE_MS older, and the
// weather improved. Stores the reading either way.
struct WeatherWatch {
  WeatherBucket prev = WB_UNKNOWN; uint32_t prevAt = 0; bool has = false;
  bool feed(WeatherBucket b, uint32_t updatedAt);
};

struct MoodInputs {
  uint32_t now;
  bool transientSet; uint8_t transientMood; uint32_t transientUntil;
  bool manualSet;    uint8_t manualMood;    uint32_t manualAt;
  bool night;
  bool prValid; uint32_t prAt; int prFailing; int prReview;
  bool weatherValid; uint32_t weatherAt; int code; int temp; bool fahrenheit; bool isDay;
};

enum MoodLayer : uint8_t { ML_TRANSIENT, ML_MANUAL, ML_NIGHT, ML_PR, ML_WEATHER, ML_DEFAULT };
struct MoodPick { uint8_t mood; MoodLayer layer; };

MoodPick    resolveMood(const MoodInputs &in);
bool        manualHoldActive(const MoodInputs &in);
const char *moodLayerName(MoodLayer l);   // "transient","manual","night","pr","weather","default"
