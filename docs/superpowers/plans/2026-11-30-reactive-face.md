# Reactive Face Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The face mood reacts on its own to the weather and to the user's public GitHub PRs, behind a `reactive_face` setting that defaults to on.

**Architecture:** There are two pure C++ libraries, both tested on the PC:
- `lib/mood`: the layered mood resolver and the weather mapping.
- `lib/prwatch`: the GitHub search URLs and response parsing.

`main.cpp` gathers the inputs, runs the resolver once a frame, and adds a PR fetch to `netTask`. The new setting goes through the existing schema tables in the firmware and in the web flasher, as settings version 3.

**Tech Stack:** ESP32-C6, Arduino and PlatformIO (pioarduino), ArduinoJson 7, Unity (`pio test -e native`), vanilla ES modules with `node --test`.

**Spec:** `docs/superpowers/specs/2026-11-30-reactive-face-design.md`

## Global Constraints

- The mood layers, highest first: transient > manual hold > night > PR alert (failing beats review) > weather > NORMAL.
- Manual hold 600000 ms. Spin transient SURPRISED 3000 ms. Weather-improved transient EXCITED 60000 ms.
- PR data is stale after 1800000 ms and weather after 3600000 ms. Stale data's layer drops out.
- PR poll every 300000 ms, two searches per poll, unauthenticated, lowest priority in `netTask`, backoff `GITHUB_RETRY_MAX_MS`.
- Weather mapping:
  - `isDay` false → NORMAL.
  - WMO 0–2 at 15–28 °C inclusive (°F converted as (F−32)×5/9) → HAPPY.
  - 51–67 and 80–82 → SAD.
  - 95–99 → SUSPICIOUS.
  - 71–77 and 85–86 → EXCITED.
  - Anything else → NORMAL.
- Setting: JSON key `reactive_face` (bool, default `true`), field `Settings::reactiveFace`, define `REACTIVE_FACE`, `CONFIG_VERSION` 3. It is appended **last** in every schema table and list, after `pages`, to keep the merge with `feat/github-status-screens` mechanical.
- With `reactive_face` false, behaviour is byte-for-byte today's: same `faceMood` writes, no PR fetch, weather only when `pages.weather` is on.
- Deadlines compare as `(int32_t)(now - deadline) >= 0`, never `now > deadline`, as `main.cpp` already does for the face timers.

## Review Focus

1. **`millis()` wrap (after about 49.7 days):** the hold, transient and staleness checks must survive `now` wrapping past `UINT32_MAX`. Pinned in Task 1 (`test_hold_survives_wrap`).
2. **An empty or rate-limited search (HTTP 403 or 422):** must not publish zero counts and clear a real alert. Only HTTP 200 with an integer `total_count` counts. Pinned in Task 2 (`test_total_count_missing_or_bad`) and in Task 4 (the publish only on both OKs).
3. **A long PR body in the one result returned:** must not exhaust the heap. The response is streamed through a filter with `useHTTP10(true)`, so chunked responses don't break `getStream`. Checked in Task 4, step 4.
4. **A tap during a running transient** must show at once (the tap clears the transient). The order is pinned in Task 1 (`test_transient_beats_manual`). The clearing is main-side: Task 5, step 2 sets `moodTransientSet = false`, and Task 5, step 5 checks it on the device.
5. **A sunrise or a long weather gap** must not fire "weather improved". Pinned in Task 1 (`test_watch_night_resets`, `test_watch_stale_gap_resets`).

---

### Task 1: `lib/mood` resolver and weather watch

**Files:**
- Create: `lib/mood/mood.h`, `lib/mood/mood.cpp`
- Test: `test/test_mood/test_main.cpp`

**Interfaces:**
- Produces, in `mood.h`:
  - The defines `MOOD_NORMAL` 0 … `MOOD_SUSPICIOUS` 8 and `FACE_MOOD_COUNT` 9, moved from `main.cpp`.
  - The constants `MOOD_MANUAL_HOLD_MS`, `MOOD_SPIN_MS`, `MOOD_IMPROVED_MS`, `MOOD_PR_STALE_MS`, `MOOD_WEATHER_STALE_MS`, with the values above.
  - The weather types and functions:
    ```cpp
    enum WeatherBucket : uint8_t { WB_UNKNOWN, WB_GOOD, WB_NEUTRAL, WB_BAD };
    uint8_t       weatherMood(int code, int temp, bool fahrenheit, bool isDay);
    WeatherBucket weatherBucket(int code, int temp, bool fahrenheit, bool isDay); // !isDay -> WB_UNKNOWN
    bool          weatherImproved(WeatherBucket prev, WeatherBucket next);         // prev BAD|NEUTRAL, next GOOD
    ```
  - `WeatherWatch`. Feed it each new reading once; it returns true when EXCITED should fire. It fires only if the previous reading exists, is at most `MOOD_WEATHER_STALE_MS` older, and `weatherImproved(prev, b)`. It then stores `b` and `updatedAt`.
    ```cpp
    struct WeatherWatch {
      WeatherBucket prev = WB_UNKNOWN; uint32_t prevAt = 0; bool has = false;
      bool feed(WeatherBucket b, uint32_t updatedAt);
    };
    ```
  - `MoodInputs`, the resolver's inputs:
    ```cpp
    struct MoodInputs {
      uint32_t now;
      bool transientSet; uint8_t transientMood; uint32_t transientUntil;
      bool manualSet;    uint8_t manualMood;    uint32_t manualAt;
      bool night;
      bool prValid; uint32_t prAt; int prFailing; int prReview;
      bool weatherValid; uint32_t weatherAt; int code; int temp; bool fahrenheit; bool isDay;
    };
    ```
  - The resolver and its result:
    ```cpp
    enum MoodLayer : uint8_t { ML_TRANSIENT, ML_MANUAL, ML_NIGHT, ML_PR, ML_WEATHER, ML_DEFAULT };
    struct MoodPick { uint8_t mood; MoodLayer layer; };
    MoodPick    resolveMood(const MoodInputs &in);
    bool        manualHoldActive(const MoodInputs &in);
    const char *moodLayerName(MoodLayer l);   // "transient","manual","night","pr","weather","default"
    ```

- [ ] **Step 1: Write the failing tests** in `test/test_mood/test_main.cpp`, in Unity style as in `test/test_nightmode`. Build a zeroed `MoodInputs base()` helper with `now = 1000000`.
  - `test_weather_mapping`:
    - `weatherMood(0,20,false,true)==MOOD_HAPPY`
    - `(1,30,false,true)==MOOD_NORMAL`
    - `(2,68,true,true)==MOOD_HAPPY`
    - `(0,15,false,true)==MOOD_HAPPY`
    - `(0,28,false,true)==MOOD_HAPPY`
    - `(0,83,true,true)==MOOD_NORMAL`
    - `(3,20,false,true)==MOOD_NORMAL`
    - `(45,20,false,true)==MOOD_NORMAL`
    - `(61,…)==MOOD_SAD`, `(80,…)==MOOD_SAD`
    - `(95,…)==MOOD_SUSPICIOUS`
    - `(71,…)==MOOD_EXCITED`, `(85,…)==MOOD_EXCITED`
    - `(61,20,false,false)==MOOD_NORMAL`
  - `test_buckets`:
    - `(0,20,C,day)` → GOOD
    - `(0,35,C,day)` → NEUTRAL
    - `(3,…)` → NEUTRAL
    - `(61|95|71,…)` → BAD
    - any `isDay=false` → UNKNOWN
  - `test_improved`: true for BAD→GOOD and NEUTRAL→GOOD; false for UNKNOWN→GOOD, GOOD→GOOD and BAD→NEUTRAL.
  - `test_watch_first_reading_never_fires`: `feed(WB_GOOD, 1000)` returns false.
  - `test_watch_fires_on_improvement`: feed BAD@0, then GOOD@900000 → true.
  - `test_watch_night_resets`: feed BAD@0, UNKNOWN@900000, then GOOD@1800000 → false.
  - `test_watch_stale_gap_resets`: feed BAD@0, then GOOD@3600001 → false.
  - `test_order`. Set every layer, then switch them off one at a time from the top. The expected layers in turn are TRANSIENT, MANUAL, NIGHT (SLEEPY), PR, WEATHER and DEFAULT (NORMAL).
  - `test_pr_failing_beats_review`: failing 1, review 2 → ANGRY. Failing 0, review 1 → SUSPICIOUS. Both 0 → falls to weather.
  - `test_manual_hold_expires`: `manualAt = now - 599999` → MANUAL. `manualAt = now - 600000` → not MANUAL.
  - `test_transient_expires`: `transientUntil = now` → not TRANSIENT. `now + 1` → TRANSIENT.
  - `test_transient_beats_manual`: both active → TRANSIENT.
  - `test_stale_pr_and_weather_drop_out`: `prAt = now - 1800000` → not PR. `weatherAt = now - 3600000` → DEFAULT.
  - `test_hold_survives_wrap`: `now = 100`, `manualAt = 0xFFFFFF00` → MANUAL (the elapsed time is 356 ms).

- [ ] **Step 2: Run and see it fail**
  - Run: `pio test -e native -f test_mood`
  - Expected: a compile error, `mood.h` not found.

- [ ] **Step 3: Implement `lib/mood/mood.h` and `lib/mood/mood.cpp`** with the interfaces above. Pure C++ with `<stdint.h>` only and no Arduino headers, in the same header-comment style as `lib/nightmode/nightmode.h`. Convert temperatures in float. Compute ages as `now - at`, unsigned, which is wrap-safe.

- [ ] **Step 4: Run and see it pass**
  - Run: `pio test -e native -f test_mood`
  - Expected: all tests PASS.

- [ ] **Step 5: Commit**
  ```bash
  git add lib/mood test/test_mood
  git commit -m "feat(mood): layered face mood resolver and weather watch"
  ```

### Task 2: `lib/prwatch` search URLs and parsing

**Files:**
- Create: `lib/prwatch/prwatch.h`, `lib/prwatch/prwatch.cpp`
- Test: `test/test_prwatch/test_main.cpp`

**Interfaces:**
- Produces:
  ```cpp
  enum PrQuery : uint8_t { PR_FAILING, PR_REVIEW };
  // False if user is empty, has a char outside [A-Za-z0-9-], or out is too small.
  bool prSearchUrl(PrQuery q, const char *user, char *out, size_t outLen);
  // total_count if it is a non-negative integer, else -1.
  int  prTotalCount(JsonVariantConst doc);
  ```

- [ ] **Step 1: Write the failing tests**
  - `test_failing_url`: `prSearchUrl(PR_FAILING,"octocat",buf,256)` gives exactly `https://api.github.com/search/issues?q=is%3Apr+is%3Aopen+author%3Aoctocat+status%3Afailure&per_page=1`.
  - `test_review_url`: `PR_REVIEW` gives exactly `https://api.github.com/search/issues?q=is%3Apr+is%3Aopen+review-requested%3Aoctocat&per_page=1`.
  - `test_url_rejects`: false for `""`, `"a b"`, `"a&b"`, and for an `outLen` of 20.
  - `test_total_count`: `{"total_count":3,"items":[]}` → 3, and `{"total_count":0}` → 0.
  - `test_total_count_missing_or_bad`: `{}`, `{"total_count":"3"}`, `{"total_count":-1}` and `{"message":"API rate limit exceeded"}` all → -1.

- [ ] **Step 2: Run and see it fail**
  - Run: `pio test -e native -f test_prwatch`
  - Expected: a compile error.

- [ ] **Step 3: Implement** with `snprintf` and a character check. Use `doc["total_count"].is<int>()` for the count.

- [ ] **Step 4: Run and see it pass**
  - Run: `pio test -e native -f test_prwatch`
  - Expected: PASS.

- [ ] **Step 5: Commit**
  ```bash
  git add lib/prwatch test/test_prwatch
  git commit -m "feat(prwatch): GitHub PR search URLs and count parsing"
  ```

### Task 3: The `reactive_face` setting, in firmware and flasher

**Files:**
- Modify, firmware settings: `lib/settings/settings.h` (`CONFIG_VERSION` → 3, `bool reactiveFace;` after `pages`), `lib/settings/settings.cpp` (`SETTINGS_FIELDS`)
- Modify, firmware defaults: `src/main.cpp` (`REACTIVE_FACE` default define near `CLOCK_12H` at about line 175, and `d.reactiveFace = REACTIVE_FACE;` in the defaults builder at about line 2367), `config/config.h.example`
- Modify, fixtures: `test/fixtures/settings-cases.json`, `test/fixtures/config-future.json` if its keys must be complete
- Modify, flasher: `web/js/settings.js`, `web/js/form.js`, `web/js/configh.js`, `web/js/app.js`, `web/js/strings.js`
- Test: `test/test_settings/test_main.cpp`, `test/test_compat/test_main.cpp`, `web-tests/settings.test.mjs`, `web-tests/compat.test.mjs`, `web-tests/form.test.mjs`, `web-tests/configh.test.mjs`

**Interfaces:**
- Produces:
  - `Settings::reactiveFace` (bool) and JSON `reactive_face`.
  - In the flasher: `DEFAULTS.reactive_face === true`, and `PATHS_BY_CFG[3]`, which is `PATHS_BY_CFG[2]` plus `"reactive_face"`.

- [ ] **Step 1: Write the failing tests**
  - `settings-cases.json` (shared by both suites):
    - Add `"reactive_face":true` to `defaults`.
    - Add the cases `{"name":"reactive face off","op":"merge","patch":{"reactive_face":false},"ok":true,"config":{"reactive_face":false}}` and `{"name":"bad reactive face","op":"merge","patch":{"reactive_face":"yes"},"ok":false,"errors":{"reactive_face":"must be true or false"}}`.
    - Append `"reactive_face"` to the end of every load case's `added` array.
  - `test_compat`:
    - In the K1/K2 test, `added.count` goes up by 1 and asserts `added.has("reactive_face")`. The 1.3 fixture comparison removes `reactive_face`, sets `"v"` to 2, and then compares. This mirrors how `feat/github-status-screens` handled its keys.
    - The future-file test expects `reactive_face` among the added keys, unless the fixture gains it.
  - `web-tests/settings.test.mjs`:
    - `KEYS` ends `…, "night", "pages", "reactive_face"`.
    - `pathsForCfg(3) === PATHS_BY_CFG[3]` and `pathsForCfg(9) === PATHS_BY_CFG[3]`.
    - `PATHS_BY_CFG[3]` includes `"reactive_face"`; `PATHS_BY_CFG[2]` does not.
  - `web-tests/compat.test.mjs` C4: the expected merge result gains `reactive_face: true`.
  - `web-tests/form.test.mjs`: `fromBoard({...a 1.3 config without reactive_face})` has `.reactive_face === true`.
  - `web-tests/configh.test.mjs`: importing a config.h with `#define REACTIVE_FACE false` gives `config.reactive_face === false`.

- [ ] **Step 2: Run and see them fail**
  - Run: `pio test -e native -f test_settings -f test_compat -f test_schema`, then `node --test "web-tests/*.test.mjs"`
  - Expected: the new and changed assertions FAIL.

- [ ] **Step 3: Implement the firmware side**
  - Add `schema::boolField("reactive_face", AT(reactiveFace), "must be true or false")` as the last row of `SETTINGS_FIELDS`.
  - In `config.h.example`, add a `REACTIVE_FACE true` define with a one-line comment in the style of `CLOCK_12H`.

- [ ] **Step 4: Implement the flasher side**
  - `settings.js`: add `{ name: "reactive_face", kind: "bool", error: MSG_PAGE }` last in `SCHEMA`, and add `PATHS_BY_CFG[3]`.
  - `form.js`: add `DEFAULTS.reactive_face: true`. In `fromBoard`, a missing key gets the default.
  - `configh.js`: map `REACTIVE_FACE` to `reactive_face`. A bool define, handled like `CLOCK_12H`.
  - `app.js`: a `switchRow` in `lookSection`, placed before `pagesBlock`. Its label is `S.form.reactiveFace`, its help key `"reactive_face"`, and it is gated with `fieldState(f, "reactive_face")` and `newerNote`, like the brightness block at about line 1735.
  - `strings.js`:
    - `form.reactiveFace: "Reactive face"`
    - `help.reactive_face: "The face reacts on its own: happy in nice weather, gloomy in rain, cross when CI fails on one of your public pull requests, suspicious when one waits for your review. A tap keeps your pick for 10 minutes."`

- [ ] **Step 5: Run and see them pass**
  - Run: the same commands as step 2.
  - Expected: all PASS, with the existing suites unchanged otherwise.

- [ ] **Step 6: Commit**
  ```bash
  git add lib/settings src/main.cpp config/config.h.example test web web-tests
  git commit -m "feat(settings): reactive_face setting (config v3)"
  ```

### Task 4: PR fetch and weather fetch gating in `netTask`

**Files:**
- Modify: `src/main.cpp`. Touches the `NetData` struct at about line 788, a new `fetchPrs()` next to `fetchGithub` at about line 1471, `netTask` at about lines 2968–3010, and the constants at about line 260.

**Interfaces:**
- Consumes: `prSearchUrl` and `prTotalCount` (Task 2), and `Settings::reactiveFace` (Task 3).
- Produces:
  - `struct PrData { bool valid; int failing, review; uint32_t updatedAt; };`
  - A `NetData` member `PrData prs;`
  - `bool fetchPrs();`
  - `static constexpr uint32_t PR_REFRESH_INTERVAL_MS = 5UL * 60UL * 1000UL;`

- [ ] **Step 1: Add `PrData`** to `NetData`, and add `prs` to the struct's comment.

- [ ] **Step 2: Implement `fetchPrs()`**
  - For each `PrQuery`, build the URL. Use one `WiFiClientSecure` with the CA bundle and handshake timeout, as `fetchGithub` does.
  - On the `HTTPClient`:
    - `http.useHTTP10(true)`
    - the timeouts
    - `User-Agent: ESP32-C6-Touch-LCD`
    - `Accept: application/vnd.github+json`
  - On `GET() == 200`, use `deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter))` with `filter["total_count"] = true`, then `prTotalCount`.
  - Any non-200 status, parse error or count of -1 returns false and publishes nothing.
  - If both counts are good, publish `PrData` via `publishNetData(netShared.prs, …)` and return true.

- [ ] **Step 3: Change `netTask`**
  - The weather branch condition becomes `(settings.pages[PAGE_WEATHER] || settings.reactiveFace)`.
  - Add a `prPacer` and a last `else if`: `settings.reactiveFace && githubConfigured() && (!netShared.prs.valid || now - netShared.prs.updatedAt >= PR_REFRESH_INTERVAL_MS) && prPacer.ready(now)` → `runFetch("prs", fetchPrs, prPacer, now, 0, GITHUB_RETRY_MAX_MS); ran = usedTls = true;`

- [ ] **Step 4: Build and check on the device**
  - Run: `pio run -e esp32-c6`
  - Expected: SUCCESS.
  - Flash, with a public GitHub username set, and watch the serial log for `prs` fetch lines and `[net] heap` lines. The minimum free heap after the first PR fetch must not fall more than about 5 KB below what it is after the GitHub fetch alone.

- [ ] **Step 5: Commit**
  ```bash
  git add src/main.cpp
  git commit -m "feat(net): poll public PR status for the reactive face"
  ```

### Task 5: Wire the resolver into the face

**Files:**
- Modify: `src/main.cpp`. Touches the `MOOD_*` block at about line 652 (replace it with `#include "mood.h"`), the tap handler at about line 2701, `readSensors` at about line 2730, `updateNightMode` at about line 2886, and a new `updateReactiveMood()` called in `loop()` right after `snapshotNetData()` at about line 3238.

**Interfaces:**
- Consumes: everything from Tasks 1, 3 and 4.
- Produces: `void updateReactiveMood();`
- Its state, file-static:
  - `bool moodManualSet; uint8_t moodManual; uint32_t moodManualAt;`
  - `bool moodTransientSet; uint8_t moodTransient; uint32_t moodTransientUntil;`
  - `WeatherWatch weatherWatch; uint32_t weatherSeenAt; MoodPick lastPick;`

- [ ] **Step 1: Keep the legacy behaviour** behind `if (!settings.reactiveFace)`: the tap cycling `faceMood`, the spin setting SURPRISED, and night setting or clearing SLEEPY. `updateReactiveMood()` returns at once when the setting is off.

- [ ] **Step 2: Reactive branches**
  - **Tap on the face page:** `moodManual = (faceMood + 1) % FACE_MOOD_COUNT; moodManualSet = true; moodManualAt = now; moodTransientSet = false;` and keep `pressPulse = 1.0f`.
  - **Spin:** `moodTransient = MOOD_SURPRISED; moodTransientUntil = now + MOOD_SPIN_MS; moodTransientSet = true;`
  - **Night:** `nightActive` is still computed; the reactive path writes no `faceMood`.

- [ ] **Step 3: Implement `updateReactiveMood()`**
  1. If `netView.weather.valid` and `netView.weather.updatedAt != weatherSeenAt`, feed `weatherWatch` with `weatherBucket(...)`, with `fahrenheit = settings.tempUnit == TEMP_FAHRENHEIT`, and store `weatherSeenAt`.
  2. If the watch fires and `!manualHoldActive(in) && !nightActive`, set the transient to EXCITED for `MOOD_IMPROVED_MS`. Otherwise drop it.
  3. Build `MoodInputs` from the state, `nightActive` and `netView.prs`/`netView.weather`, then call `resolveMood`. Assign `faceMood`.
  4. When the mood or layer changes from `lastPick`, log `Serial.printf("[mood] %u (%s)\n", mood, moodLayerName(layer))`.

- [ ] **Step 4: Run every test and the build**
  - Run: `pio test -e native` then `pio run -e esp32-c6`
  - Expected: every suite PASS and the build SUCCESS.

- [ ] **Step 5: Check on the device**
  - With a board flashed with `reactive_face` on, check:
    - The log shows `[mood] … (weather)` or `(default)` after boot.
    - A tap logs `(manual)` and shows the next mood at once.
    - A spin logs `(transient)`, then reverts after about 3 s.
    - With night hours set around the current hour, it logs `(night)`.
  - With `reactive_face` off, taps, spin and night behave exactly as on 1.3.0.

- [ ] **Step 6: Commit**
  ```bash
  git add src/main.cpp
  git commit -m "feat(face): drive the face mood from weather, PRs, taps and night"
  ```

### Task 6: README

**Files:**
- Modify: `README.md`. Touches the feature list in section 1 and section 4.10, everyday controls.

- [ ] **Step 1: Add one feature bullet.** "Reactive face: the eyes brighten up in nice weather, droop in the rain, and glare when CI fails on one of your public pull requests or look sideways at you when a review is waiting. A tap keeps your chosen face for 10 minutes. On by default; switch it off in the web flasher."
- [ ] **Step 2: Add one line to section 4.10** saying that a tap on the face holds the chosen mood for 10 minutes while Reactive face is on.
- [ ] **Step 3: Commit**
  ```bash
  git add README.md
  git commit -m "docs: reactive face"
  ```
