# Reactive face: weather and PR moods

## Intent

The face page is the Buddy's main screen. Today its expression changes only
when you tap it, spin the board, or night mode starts or ends. The owner wants
to leave it on the face and have the expression react on its own: brighten up
when the weather turns nice, and look at you differently when one of their
PRs has failing CI or a PR is waiting on their review. It should feel more
alive while needing no new API keys.

## Goals

- The face mood follows weather (ambient) and GitHub PR state (alerts) on its
  own, with a clear order of precedence.
- A tap still picks a mood by hand; the Buddy goes back to reacting after a
  while.
- PR checks work for **public repos with no token**, using the GitHub username
  already in settings.
- One setting, "Reactive face", on by default, turns the whole thing off.
- The deciding logic is a pure C++ library, unit-tested on the PC like
  `lib/nightmode`.

## Non-goals

- Private or org repos. A PAT field is coming on another branch; adding
  `Authorization` to the PR search is a follow-up once that lands.
- Stocks, coins, GitHub follower changes, time-of-day moods, desk-tap
  detection, a push-mood endpoint. All are possible later; none are in this
  change.
- New eye shapes or animations. Only the existing 9 moods are used.
- Showing reactive moods in the web flasher's face preview (`web/js/face.js`).
- Per-condition tuning settings (temperature band, which mood for which
  weather). Fixed in firmware.

## Anti-goals

- Mood flicker: the face must not bounce between moods on every fetch or
  every frame.
- The face or touch waiting on the network. All fetching stays in `netTask`.
- A tap that gets overridden within seconds, so the user can't pick a mood.
- Breaking older boards or older config files: a missing key loads its
  default, as today.

## Constraints (from the code)

- `faceMood` (`src/main.cpp`) is the mood the renderer reads. It is written
  by the tap handler (cycles), `readSensors` (fast spin: SURPRISED), and
  `updateNightMode` (SLEEPY on entering the night window, NORMAL on leaving).
- `netTask` is the only writer of `netShared`; the loop reads copies under
  the lock (`publishNetData` / readers). New PR data follows the same pattern.
- Weather is fetched every 15 min, but only while `pages.weather` is on.
  `WeatherData` has `code` (WMO), `temp` (**in the user's unit**, C or F),
  `isDay`, `valid` and `updatedAt`.
- The GitHub profile fetch runs every 30 min, only while `pages.github` is on.
- Settings flow through `lib/settings` (schema table, `Settings` struct,
  defaults), `config/config.h.example` defines, `web/js/settings.js`,
  `web/js/form.js` (defaults, version gating via `fieldState`),
  `web/js/app.js` (the form), `web/js/configh.js` (config.h import), with
  tests under `test/` and `web-tests/`. Fields new in a firmware version are
  greyed with a "needs newer firmware" note on older boards.
- Unauthenticated GitHub search allows 10 requests a minute per IP.

## Approaches considered

- **A. A mood resolver library plus one on/off setting. (Chosen.)** It gives
  the behaviour asked for, testable logic, and a way out for owners who
  prefer manual moods.
- B. The same resolver, always on with no setting. Less settings work, but
  it removes manual control for everyone, apart from the tap hold.
- C. An indicator (corner icon or tinted iris) with the moods left alone. It
  is the least intrusive, but the eyes themselves don't react, which was the
  point.

## Design

### Mood layers (highest wins)

1. **Transient.** A short one-shot reaction that plays and then expires:
   - Fast spin → SURPRISED, 3 s. This replaces today's permanent switch.
   - Weather improved → EXCITED, 60 s.
2. **Manual hold.** A tap cycles the mood as today and holds it for 10
   minutes from the last tap. A later tap restarts the 10 minutes.
3. **Night.** Inside the night window → SLEEPY. This ranks above alerts on
   purpose: at night the owner isn't working, and the dim, sleepy face is
   what night mode promises.
4. **PR alert.** Stays while the condition holds:
   - At least one open PR authored by the user with failing CI → ANGRY (red
     sclera).
   - Otherwise at least one open PR requesting the user's review →
     SUSPICIOUS.
5. **Weather ambient**, from the latest valid weather:
   - Night-time weather (`isDay` false) → NORMAL.
   - Clear, mainly clear or partly cloudy (WMO 0–2) and pleasant (15–28 °C,
     converted when the unit is F) → HAPPY.
   - Rain or drizzle (51–67, 80–82) → SAD.
   - Thunderstorm (95–99) → SUSPICIOUS.
   - Snow (71–77, 85–86) → EXCITED.
   - Anything else → NORMAL.
6. **Default** → NORMAL.

With **Reactive face off**, the behaviour is exactly today's.

Taps and transients (builder's call):
- A tap clears any active transient, so the pick shows at once.
- "Weather improved" is dropped, not deferred, while a manual hold or night
  is active, so it never hides a pick or lights up the night screen.

### "Weather improved"

Each daytime weather reading falls into one bucket: good (0–2 and pleasant),
neutral, or bad (rain, storm, snow). A night-time reading (`isDay` false) has
no bucket. EXCITED fires once when two consecutive daytime readings move from
bad or neutral to good (builder's call).

The previous bucket resets to "unknown", and so never fires, in these cases:
- the first reading after boot
- the first reading after the weather data went stale
- the first reading after a night-time reading, so sunrise is not an
  "improvement"
- `reactive_face` turned on again (that restarts the board anyway)

### Staleness

PR data older than 30 min, or weather older than 60 min, counts as absent:
its layer drops out. A failed fetch keeps the last good data until it goes
stale, as the pages do today.

### Library: `lib/mood`

Pure C++, no Arduino headers. It has:
- `MoodInputs`: the night flag, weather (valid, code, temp, unit, isDay,
  age), PR counts (valid, failing, review requested, age), the manual mood
  and when it was set, the transient mood and when it ends, and `now`.
- `uint8_t resolveMood(const MoodInputs&)`: returns a `MOOD_*` value. The
  `MOOD_*` defines move from `main.cpp` into the library's header.
- `weatherMood(code, temp, unit, isDay)` and `weatherBucket(...)`, exposed
  for tests.
- `bool weatherImproved(prevBucket, newBucket)`.

`main.cpp` keeps the state (manual mood and time, transient and end time,
previous weather bucket and its `updatedAt`), feeds the resolver once a
frame, and writes the result to `faceMood`. The tap handler, `readSensors`
and `updateNightMode` set inputs instead of writing `faceMood` directly.

### PR fetch

- **When:** `settings.reactiveFace && githubConfigured()`, every 5 min,
  regardless of `pages.github`. Lowest priority in `netTask`'s chain. It
  gets its own `FetchPacer` with the GitHub backoff.
- **Requests (2 per poll, 24 an hour):**
  - `GET https://api.github.com/search/issues?q=is:pr+is:open+author:{user}+status:failure&per_page=1`
  - `GET https://api.github.com/search/issues?q=is:pr+is:open+review-requested:{user}&per_page=1`
- `status:failure` covers GitHub Actions check runs as well as legacy commit
  statuses. Checked on 2026-11-30: open vscode PRs it matched had no legacy
  statuses and 2 failing check runs. Any failing check counts, not only
  required ones, and draft PRs count. Telling those apart would take a
  per-PR lookup (builder's call).
- Only `total_count` is read, through an ArduinoJson filter, so the response
  never sits in memory whole. Headers: the `User-Agent` that `fetchGithub`
  sends, plus `Accept: application/vnd.github+json` (`fetchGithub` sends no
  `Accept` today).
- Both succeed → publish `PrData { valid, failing, reviewRequested,
  updatedAt }` into `netShared`. Either fails → the pacer backs off and the
  previous data stays.
- The username is the existing `githubUser`. It is URL-encoded, although
  GitHub logins are `[A-Za-z0-9-]` already.

### Weather fetch

The condition becomes `(pages.weather || reactiveFace)`. The request itself
does not change.

### Setting: "Reactive face"

- JSON key `reactive_face`, a bool, default `true`. `Settings.reactiveFace`.
- `config.h` define `REACTIVE_FACE` (true or false), with import support in
  `configh.js`.
- Flasher: a checkbox in the **Look and pages** section, next to the face
  page toggle. Help text: the face changes with the weather and with your
  public GitHub PRs, and a tap keeps your pick for 10 minutes. The field is
  new in the next firmware version, so older boards show the usual
  "newer firmware" note.
- `form.js` defaults: a board without the key gets `true`, as a fresh install
  does.

### Settings version and the PAT branch

Version 2 is frozen: 1.3.0 shipped with it. This branch is based on `main`.
It sets `CONFIG_VERSION` to 3 and adds `reactive_face` to `PATHS_BY_CFG[3]`
in `web/js/settings.js`, together with the C++ compat fixtures.
`feat/github-status-screens` does the same thing for `github_token` and
`github_repos`. Both target the next release, so whichever merges second
merges the two version 3 lists and the two `netTask` fetch additions.

### Docs

The README feature list and section 4.10 (everyday controls) get one bullet
each. The manual PDF is out of scope.

## Tests

- `test/test_mood`: the layer order (each layer beats the ones below it),
  manual hold expiry at 10 minutes, transient expiry, every weather mapping
  including F conversion and night-time weather, staleness, bucket
  transitions (including no fire on the first reading), and reactive off.
- `test/test_settings` and `test_schema`: the new key, its default, a
  missing key loads `true`, and invalid types are rejected.
- `web-tests`: settings schema parity, form default and version gating,
  `configh` import of `REACTIVE_FACE`.
- On device: by hand, with the serial log showing the resolved mood and the
  reason (one line on change, not every frame).

## Left to the builder

- Exact struct layout, naming within the conventions above, and where the
  per-frame resolve call sits in `loop()`.
- Log wording.
- Whether the two search requests share one TLS client.
