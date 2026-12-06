#include <unity.h>
#include <stdint.h>
#include "mood.h"

void setUp() {}
void tearDown() {}

static MoodInputs base() {
  MoodInputs in = {};
  in.now = 1000000;
  return in;
}

static void test_weather_mapping() {
  TEST_ASSERT_EQUAL(MOOD_HAPPY, weatherMood(0, 20, false, true));
  TEST_ASSERT_EQUAL(MOOD_NORMAL, weatherMood(1, 30, false, true));
  TEST_ASSERT_EQUAL(MOOD_HAPPY, weatherMood(2, 68, true, true));
  TEST_ASSERT_EQUAL(MOOD_HAPPY, weatherMood(0, 15, false, true));
  TEST_ASSERT_EQUAL(MOOD_HAPPY, weatherMood(0, 28, false, true));
  TEST_ASSERT_EQUAL(MOOD_NORMAL, weatherMood(0, 83, true, true));
  TEST_ASSERT_EQUAL(MOOD_NORMAL, weatherMood(3, 20, false, true));
  TEST_ASSERT_EQUAL(MOOD_NORMAL, weatherMood(45, 20, false, true));
  TEST_ASSERT_EQUAL(MOOD_SAD, weatherMood(61, 20, false, true));
  TEST_ASSERT_EQUAL(MOOD_SAD, weatherMood(80, 20, false, true));
  TEST_ASSERT_EQUAL(MOOD_SUSPICIOUS, weatherMood(95, 20, false, true));
  TEST_ASSERT_EQUAL(MOOD_EXCITED, weatherMood(71, 20, false, true));
  TEST_ASSERT_EQUAL(MOOD_EXCITED, weatherMood(85, 20, false, true));
  TEST_ASSERT_EQUAL(MOOD_NORMAL, weatherMood(61, 20, false, false));
}

static void test_buckets() {
  TEST_ASSERT_EQUAL(WB_GOOD, weatherBucket(0, 20, false, true));
  TEST_ASSERT_EQUAL(WB_NEUTRAL, weatherBucket(0, 35, false, true));
  TEST_ASSERT_EQUAL(WB_NEUTRAL, weatherBucket(3, 20, false, true));
  TEST_ASSERT_EQUAL(WB_BAD, weatherBucket(61, 20, false, true));
  TEST_ASSERT_EQUAL(WB_BAD, weatherBucket(95, 20, false, true));
  TEST_ASSERT_EQUAL(WB_BAD, weatherBucket(71, 20, false, true));
  TEST_ASSERT_EQUAL(WB_UNKNOWN, weatherBucket(0, 20, false, false));
  TEST_ASSERT_EQUAL(WB_UNKNOWN, weatherBucket(61, 20, false, false));
}

static void test_improved() {
  TEST_ASSERT_TRUE(weatherImproved(WB_BAD, WB_GOOD));
  TEST_ASSERT_TRUE(weatherImproved(WB_NEUTRAL, WB_GOOD));
  TEST_ASSERT_FALSE(weatherImproved(WB_UNKNOWN, WB_GOOD));
  TEST_ASSERT_FALSE(weatherImproved(WB_GOOD, WB_GOOD));
  TEST_ASSERT_FALSE(weatherImproved(WB_BAD, WB_NEUTRAL));
}

static void test_watch_first_reading_never_fires() {
  WeatherWatch w;
  TEST_ASSERT_FALSE(w.feed(WB_GOOD, 1000));
}
static void test_watch_fires_on_improvement() {
  WeatherWatch w;
  TEST_ASSERT_FALSE(w.feed(WB_BAD, 0));
  TEST_ASSERT_TRUE(w.feed(WB_GOOD, 900000));
}
static void test_watch_night_resets() {
  WeatherWatch w;
  w.feed(WB_BAD, 0);
  TEST_ASSERT_FALSE(w.feed(WB_UNKNOWN, 900000));
  TEST_ASSERT_FALSE(w.feed(WB_GOOD, 1800000));
}
static void test_watch_stale_gap_resets() {
  WeatherWatch w;
  w.feed(WB_BAD, 0);
  TEST_ASSERT_FALSE(w.feed(WB_GOOD, 3600001));
}

static void test_order() {
  MoodInputs in = base();
  in.transientSet = true; in.transientMood = MOOD_SURPRISED; in.transientUntil = in.now + 1000;
  in.manualSet = true; in.manualMood = MOOD_LOVE; in.manualAt = in.now - 1000;
  in.night = true;
  in.prValid = true; in.prAt = in.now - 1000; in.prFailing = 1;
  in.weatherValid = true; in.weatherAt = in.now - 1000; in.code = 61; in.temp = 20; in.isDay = true;

  MoodPick p = resolveMood(in);
  TEST_ASSERT_EQUAL(ML_TRANSIENT, p.layer);
  TEST_ASSERT_EQUAL(MOOD_SURPRISED, p.mood);

  in.transientSet = false;
  p = resolveMood(in);
  TEST_ASSERT_EQUAL(ML_MANUAL, p.layer);
  TEST_ASSERT_EQUAL(MOOD_LOVE, p.mood);

  in.manualSet = false;
  p = resolveMood(in);
  TEST_ASSERT_EQUAL(ML_NIGHT, p.layer);
  TEST_ASSERT_EQUAL(MOOD_SLEEPY, p.mood);

  in.night = false;
  p = resolveMood(in);
  TEST_ASSERT_EQUAL(ML_PR, p.layer);
  TEST_ASSERT_EQUAL(MOOD_ANGRY, p.mood);

  in.prValid = false;
  p = resolveMood(in);
  TEST_ASSERT_EQUAL(ML_WEATHER, p.layer);
  TEST_ASSERT_EQUAL(MOOD_SAD, p.mood);

  in.weatherValid = false;
  p = resolveMood(in);
  TEST_ASSERT_EQUAL(ML_DEFAULT, p.layer);
  TEST_ASSERT_EQUAL(MOOD_NORMAL, p.mood);
}

static void test_pr_failing_beats_review() {
  MoodInputs in = base();
  in.prValid = true; in.prAt = in.now;
  in.prFailing = 1; in.prReview = 2;
  TEST_ASSERT_EQUAL(MOOD_ANGRY, resolveMood(in).mood);
  in.prFailing = 0; in.prReview = 1;
  TEST_ASSERT_EQUAL(MOOD_SUSPICIOUS, resolveMood(in).mood);
  in.prReview = 0;
  MoodPick p = resolveMood(in);
  TEST_ASSERT_EQUAL(ML_DEFAULT, p.layer);
  in.weatherValid = true; in.weatherAt = in.now; in.code = 0; in.temp = 20; in.isDay = true;
  p = resolveMood(in);
  TEST_ASSERT_EQUAL(ML_WEATHER, p.layer);
  TEST_ASSERT_EQUAL(MOOD_HAPPY, p.mood);
}

static void test_manual_hold_expires() {
  MoodInputs in = base();
  in.manualSet = true; in.manualMood = MOOD_LOVE;
  in.manualAt = in.now - 599999;
  TEST_ASSERT_TRUE(manualHoldActive(in));
  TEST_ASSERT_EQUAL(ML_MANUAL, resolveMood(in).layer);
  in.manualAt = in.now - 600000;
  TEST_ASSERT_FALSE(manualHoldActive(in));
  TEST_ASSERT_NOT_EQUAL(ML_MANUAL, resolveMood(in).layer);
}

static void test_transient_expires() {
  MoodInputs in = base();
  in.transientSet = true; in.transientMood = MOOD_SURPRISED;
  in.transientUntil = in.now;
  TEST_ASSERT_NOT_EQUAL(ML_TRANSIENT, resolveMood(in).layer);
  in.transientUntil = in.now + 1;
  TEST_ASSERT_EQUAL(ML_TRANSIENT, resolveMood(in).layer);
}

static void test_transient_beats_manual() {
  MoodInputs in = base();
  in.transientSet = true; in.transientMood = MOOD_SURPRISED; in.transientUntil = in.now + 5;
  in.manualSet = true; in.manualMood = MOOD_LOVE; in.manualAt = in.now;
  TEST_ASSERT_EQUAL(ML_TRANSIENT, resolveMood(in).layer);
}

static void test_stale_pr_and_weather_drop_out() {
  MoodInputs in = base();
  in.prValid = true; in.prFailing = 1; in.prAt = in.now - 1800000;
  TEST_ASSERT_NOT_EQUAL(ML_PR, resolveMood(in).layer);
  in.prAt = in.now - 1799999;
  TEST_ASSERT_EQUAL(ML_PR, resolveMood(in).layer);
  in.prValid = false;
  in.weatherValid = true; in.weatherAt = in.now - 3600000;
  in.code = 61; in.temp = 20; in.isDay = true;
  TEST_ASSERT_EQUAL(ML_DEFAULT, resolveMood(in).layer);
  in.weatherAt = in.now - 3599999;
  TEST_ASSERT_EQUAL(ML_WEATHER, resolveMood(in).layer);
}

static void test_hold_survives_wrap() {
  MoodInputs in = base();
  in.now = 100;
  in.manualSet = true; in.manualMood = MOOD_LOVE; in.manualAt = 0xFFFFFF00u;
  TEST_ASSERT_EQUAL(ML_MANUAL, resolveMood(in).layer);
}

static void test_layer_names() {
  TEST_ASSERT_EQUAL_STRING("transient", moodLayerName(ML_TRANSIENT));
  TEST_ASSERT_EQUAL_STRING("manual", moodLayerName(ML_MANUAL));
  TEST_ASSERT_EQUAL_STRING("night", moodLayerName(ML_NIGHT));
  TEST_ASSERT_EQUAL_STRING("pr", moodLayerName(ML_PR));
  TEST_ASSERT_EQUAL_STRING("weather", moodLayerName(ML_WEATHER));
  TEST_ASSERT_EQUAL_STRING("default", moodLayerName(ML_DEFAULT));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_weather_mapping);
  RUN_TEST(test_buckets);
  RUN_TEST(test_improved);
  RUN_TEST(test_watch_first_reading_never_fires);
  RUN_TEST(test_watch_fires_on_improvement);
  RUN_TEST(test_watch_night_resets);
  RUN_TEST(test_watch_stale_gap_resets);
  RUN_TEST(test_order);
  RUN_TEST(test_pr_failing_beats_review);
  RUN_TEST(test_manual_hold_expires);
  RUN_TEST(test_transient_expires);
  RUN_TEST(test_transient_beats_manual);
  RUN_TEST(test_stale_pr_and_weather_drop_out);
  RUN_TEST(test_hold_survives_wrap);
  RUN_TEST(test_layer_names);
  return UNITY_END();
}
