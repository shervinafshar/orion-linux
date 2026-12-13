# Orion Linux: daily-driver plan

Goal: make Orion good enough to use as the main browser on Linux.
Secondary goal: send clean, separable fixes upstream.

## Facts (checked in the repo)

- Our fork: `shervinafshar/orion-linux`. Upstream: `DoublOne-Studios/orion-linux`.
  Issues are disabled on both. Upstream is an archive, so PRs may not be reviewed.
- Last Kagi release: 0.4.3 beta. Kagi advised against using it as a main browser.
- Fastest build: preset `linux-system-webkit-release` (system WebKitGTK, no WebKit compile).
  Needs GTK >= 4.18, libadwaita >= 1.7, Go (downloaded by CMake), Blueprint (vendored).
- CI: `.github/workflows/app.yml`, `core-module.yml`. CTest unit tests exist.
- `app/src/action/main_window/action_map.cpp` is the source of truth for live features.
- The software-GL env vars in `app/src/main.cpp` are inside `#ifndef NDEBUG`. Release builds are unaffected.
- This agent host has no cmake, ninja, go, pkg-config or dev libraries, and no display.
  Building and GUI testing must happen on Shervin's Linux machine, or after we install tools here.

## Phase 0: baseline (blocks everything)

1. Build `linux-system-webkit-release` and `linux-system-webkit-debug`.
2. Run the CTest suite. Record pass/fail as the baseline.
3. Run the app on the daily machine (Wayland and X11). Log crashes in `docs/daily-driver/DOGFOOD.md`.
4. Package a local install (`scripts/orion-install.sh`) so we can switch to it for real use.

Done when: the browser starts, loads sites, tests pass, and the baseline is written down.

## Phase 1: dogfood triage

Use it for 3 to 5 days. Log every break as: symptom, site, severity, repro.
Rank by how often it hurts. This list overrides the guesses below.

## Phase 2: likely daily blockers (starting guesses)

| # | Item | Why it matters | Where to look |
|---|------|----------------|---------------|
| 1 | Address bar autocomplete and search suggestions | UI exists, no model behind it | `app/src/window/search_completion_popover.cpp`, history/bookmark DB |
| 2 | Printing | Dialog opens, prints nothing | `app/src/window/` print code, `WebKitPrintOperation` |
| 3 | Spell check | Toggles disabled | `settings_dialog.cpp`, WebKit spell API, enchant |
| 4 | Camera/mic persistent grants | Re-prompts forever | `permission_handler.cpp` |
| 5 | HTTPS upgrade | Setting disabled | settings + navigation policy |
| 6 | Video, codecs, GPU, Wayland | Playback and scroll quality | GStreamer plugins, `main.cpp`, WebKit env |
| 7 | Downloads, keyring, file portals | Daily friction | `libsecret/`, downloader |
| 8 | Crash recovery and session restore | Trust | crash reporter, snapshots |

## Phase 3: extensions (large)

Password managers and ad blockers need these WebExtensions APIs:
`scripting`, `webRequest`, `webNavigation`, `permissions` host grants,
native messaging, `storage.sync`.
Also an install pipeline for store extensions.
Tracker: `app/src/core_module/docs/webextensions_api_tracker/`.
Start with one target extension (pick one: Bitwarden, uBlock Origin Lite, or similar) and make it work end to end.

## Phase 4: stretch

DRM (Widevine), PiP, screenshots, page translation, auto-update, cloud sync.
Each is large or depends on closed pieces. Take only if dogfooding demands it.

## Working rules

- One branch per fix, cut from `upstream/main`. One concern per PR. Tests with each fix.
- Branch names: `fix/<topic>` or `feat/<topic>`. Push to our fork `origin`.
- Keep a local integration branch `daily` that merges our fixes, for daily use.
- Upstream PRs: open only after the fix is clean, tested and small. Do not mix local-only tweaks in.
- Follow `.editorconfig`, existing C++20/coroutine style, and `NewDialog.md` for dialogs.
- Re-run CTest and CI before each PR.

## Open questions for Shervin

1. Distro, desktop (GNOME/KDE), Wayland or X11, GPU. This decides Phase 0 and item 6.
2. Which sites and extensions must work on day one?
3. Do we install build tools on this host, or build only on your machine?
4. Do you want upstream PRs against `DoublOne-Studios/orion-linux`, or keep the fork private for now?
