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

### Baseline (2026-12-13, agent host)

- Host: Ubuntu 26.04.1, 6 cores, 15 GB RAM, no display.
- Libraries: GTK 4.22.4, libadwaita 1.9.1, WebKitGTK 2.52.6.
- Build: `linux-system-webkit-release` passes (288 steps, `-j2`, 0 warnings in log).
  Binary: `build/linux-system-webkit-release/app/oriongtk`.
- A `-j4` build was killed once with signal 9. Cause not confirmed. `-j2` peaked well under memory.
- Tests: CTest has 1 target, `orion_common_tests`, with 3 cases (punycode, crypto, enum_reflect). All pass.
- Gap: test coverage is tiny. The core library (db, profiles_db, webextensions) has no tests.
- Not checked: running the app. This host has no display.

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

## Decisions (Shervin)

1. Target: Ubuntu on Wayland first. Every fix must also work on other distros, desktops (GNOME, KDE), X11, and machines with no GPU.
2. Goal: feature parity with Orion on macOS. Phase 4 items (DRM, PiP, screenshots, translation, sync, auto-update) move up to the parity checklist. Phase 1 dogfooding also compares each feature against the Mac app.
3. Build tools are installed on this host (needs a user-run `sudo` script; the agent sandbox blocks sudo).
4. No upstream PRs now. Possibly later.
5. Downloads: ask where to save each time, with a "Don't ask again" checkbox that makes saving straight to Downloads the default (2026-12-14).
6. Per-site download permission: keep as Orion for macOS (Website Settings > Downloads: Ask / Allow / Deny, default Ask). Linux already has it; no change.
7. Sync: deferred.

## Portability rules (so fixes stay upstreamable)

- No Ubuntu-only paths, packages or version checks. Use runtime feature detection (GTK/libadwaita/WebKit version) with a fallback.
- Wayland-specific code sits behind `GDK_IS_WAYLAND_DISPLAY`-style checks. X11 must keep working.
- Test the software-render path (`LIBGL_ALWAYS_SOFTWARE=1`, `GSK_RENDERER=cairo`) for every UI change.
- Keep the Flatpak build working. Use portals (file, print, secret) instead of direct system calls.

## Upstream plan (for later)

1. Keep fork `main` equal to upstream `main`. Never commit local tweaks there.
2. Every fix is its own branch from `upstream/main`, one concern, with a test and a short write-up (problem, cause, fix, how tested). Write it as if it will go upstream.
3. Local-only things (our packaging, personal settings) live on the `daily` branch, never in fix branches.
4. Label each fix branch in `docs/daily-driver/FIXES.md`: `upstreamable`, `needs-cleanup`, or `local-only`.
5. Before sending: check that upstream is still alive (issues are disabled, so look for recent commits and open PRs). If it is dead, publish the fixes as a maintained fork and say so in the README.
6. Send in small batches, lowest risk first (bug fixes, then small features, then the large extension work).

## Parity checklist (macOS Orion)

Fill this in during Phase 1. For each macOS feature: works / partial / missing on Linux. Missing items become fix branches.

First pass (source check, 2026-12-14): see [PARITY.md](PARITY.md). Order of work from it: address-bar Quick Searches, install from the Chrome Web Store, import from other browsers, Copy Clean Link, Picture-in-Picture. Sync and containers are large and come later.

## Phase 5: remaining parity items that need no real machine

Asked for on 2026-12-14 ("Do all"). Small ones first, then medium, then the extension sweep.

| # | Item | Status | Branch |
|---|---|---|---|
| 1 | Open external links in the last active / default profile | done | `fix/external-links-profile` |
| 2 | Copy Link with Highlight (text fragment) | done | `feat/copy-link-highlight` |
| 3 | Console errors indicator | done | `feat/console-errors-indicator` |
| 4 | Privacy Report badge (blocked count on the shield) | done | `feat/privacy-badge` |
| 5 | Dynamic window color (toolbar takes the page color) | done | `feat/dynamic-window-color` |
| 6 | Tab Groups (named windows) | done | `feat/tab-groups` |
| 7 | External link previews | done | `feat/external-link-previews` |
| 8 | YouTube ad-block userscript | done | `feat/youtube-adblock` |
| 9 | Extension Compatibility Mode | done | `feat/ext-compat-mode` |
| 10 | Top 20 real extensions on the daily build; fix what breaks | done | one branch per fix |

Status (2026-12-17): items 1 to 10 are done and merged into `daily`.

Extensions that work on the daily build: uBlock Origin (request blocking works), ClearURLs, Dark Reader, Privacy Badger, Tampermonkey, Violentmonkey, Stylus, Vimium (hints and help), SponsorBlock, Return YouTube Dislike, LocalCDN, Consent-O-Matic, Imagus, Enhancer for YouTube. 1Password has no Orion bug left. Compatibility Mode turns extensions off per site, like Mac.

Extension gaps (details in [FIXES.md](FIXES.md)):

- Early-request blocking: fixed (`fix/ext-webrequest-early-requests`, in `daily`).
- uBlock Origin startup error: fixed (`fix/ext-startup-checks`, in `daily`).
- Content-script registration in open tabs: not reproduced; already fixed by `59f0417`.
- ClearURLs after an early restart: not reproduced.
- Unit tests: 12 cases added (`test/more-unit-tests`, in `daily`).

- First run of an extension: fixed by a 5 s hold (`feat/ext-fresh-install-hold`).
- Blocking listeners that return a Promise: cap raised to 10 s (`fix/ext-webrequest-promise-cap`).
- `sender.frameId` and `sender.url` in iframes: fixed (`fix/ext-sender-frame-id`).

Upstream (checked 2026-12-20): PRs #8, #9 and #12 (printing) are merged (#12 on 2026-12-20 by lofidesigner, with an approval and two CodeRabbit reviews). The maintainer also merged #10 (contributing guide) and #11 (flatpak download folder). Discussions #13 and #14 have 0 comments. Issues #4 and #5 are open with no comments. `upstream/main` has 5 commits that `daily` does not have yet (#8 to #12 as squashed there), so `daily` needs a merge of `upstream/main`.

### Testing (2026-12-18/19)

- 8 CTest targets (was 2): `orion_common_tests`, `orion_common_util_tests`, `orion_common_logic_tests`, `orion_sync_payload_tests`, `orion_core_db_tests`, `orion_core_profiles_db_tests`, `orion_core_import_tests`, `orion_core_webext_tests`.
- Line coverage of `app/src`: 0.8% to 14.8% (CI run on `daily`). `core_module/core` 0% to 34.6%, `common` 21.6%, `sync` 19.8%. Window and action code is still 0%.
- CI jobs added: Coverage (`ci/coverage`) and Extension smoke test (`ci/ext-smoke`, steady after `ci/ext-smoke-flaky`: 10 of 10 runs).
- 22 bugs found by the tests, all fixed on their own branches (see [FIXES.md](FIXES.md)).
- Upstream: Discussion #14 asks how to send the tests and fixes. The planned PR order is in "Upstream PR plan" in [FIXES.md](FIXES.md).

Leftovers:

- `tabs.sendMessage` `frameId` and `webNavigation.getAllFrames`: being fixed on `fix/ext-frame-messaging`.
- The seeded `generate_uuid_v4(seed)` has the same bit bug. It builds stored IDs such as extension SKUs, so a fix needs a migration.
- A partial extension download can be reused.
- Bookmark export (now `&amp;`, `&quot;`, `&#10;`) has not been imported into real Firefox or Chrome.

### VM tests (2026-12-19/20)

Test VM: Ubuntu 26.04.1 on Parallels, 4 cores, 7 GB, no GPU. The CI `daily` binary needs 26.04 (glibc, libstdc++ 15, libadwaita 1.8, WebKitGTK 2.52). It does not run on 24.04. Headless Wayland (weston, sway) and Xvfb were used. Evidence and scripts are on the agent host in `~/vm-work/{pages,media,pm,pr3,uifix,wayland}/`.

| Area | Result |
|---|---|
| Pages (X11) | example.com, Wikipedia, GitHub, Hacker News, Excalidraw, BBC render. Bad-cert page, PDF, tabs, find, zoom, Web Inspector (Ctrl+Shift+I), History (Ctrl+Y) work. F12 and Ctrl+H do nothing. |
| Wayland cold start with a URL | Blank tabs. Cause: `insert_page` waits for `notify::is-active`, and a headless seat has no keyboard, so the window is never active. Fixed in PR #6. A real desktop probably does not hit it. |
| Wayland, sway headless | Default output reports 0 Hz and WebKitGTK 2.52.6 crashes (SIGFPE in `webkit_web_view_load_uri`). WebKit bug. Use `mode 1280x800@60Hz`. |
| Camera and mic prompt | Camera Always plus mic Never still gave a live mic on a combined request. Fixed in PR #3 (one combined prompt, a stored Never denies the whole request). Verified on the VM, 6 of 6 cases. |
| Camera video | v4l2 cameras give no frames: WebKit 2.52.6 asks PipeWire 1.6 for a DMA-BUF format without a matching memory type. Upstream WebKit bug. A system-memory PipeWire source works (640x480). Real webcam not tested. |
| Microphone | Works (440 Hz tone, level meter). |
| WebRTC | `RTCPeerConnection` is undefined. Ubuntu's WebKitGTK is built without GStreamer WebRTC. MiniBrowser behaves the same. |
| Camera and mic indicator | Orion shows none while capturing. Not done. |
| Portal timeout ("Timeout was reached" on a second request) | Same in MiniBrowser, so not Orion. Not fully explained. |
| Address bar | Error badge, RSS icon and zoom % covered the URL. Fixed in PRs #4 and #7. |
| PDF tabs | No title, and two History entries. Fixed in PRs #5 and #7. |
| Bitwarden and 1Password | Both install and reach their login screens, popup renders. Not logged in. No native messaging host, no 1Password desktop app, so desktop unlock is untested. |
| Second Orion in the same D-Bus session | Exits at once (the app id is owned by the first). Use `dbus-run-session` for tests. |

Second round (2026-12-20): PRs #8 (focus after Enter), #9 (Ctrl+H opens History) and #11 (downloads prompt remembered, panel file name) are merged into `daily`, and CI is green on `9bb0d3e`. F12 already worked. PR #10 (camera and mic indicator) is open: the camera icon sticks after capture stops, which a real webcam should settle. Details are in "Second round" in [FIXES.md](FIXES.md).

Blocked on Shervin's machine: a real Wayland desktop (GPU and focus), a real webcam, Bitwarden and 1Password logins and autofill, video and audio playback, dogfooding.

Deferred: sync.

Not possible here: Picture-in-Picture and Float on Top (WebKitGTK / Wayland), Summarize Page (needs a Kagi login), Orion+ (paid).
