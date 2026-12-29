# Fix tracker

One branch per fix, cut from `upstream/main`, pushed to `origin` (our fork).
`daily` merges all of them for everyday use.

Labels: `upstreamable` (clean, tested, one concern), `needs-cleanup`, `local-only`.

| Branch | What it fixes | Tested how | Label |
|---|---|---|---|
| `fix/spell-check` | Spell check never ran: setting not applied to the web context, and WebKitGTK needs languages set. Enables the Settings toggle. | Xvfb: misspelled words in a textarea get red underlines | upstreamable |
| `feat/address-bar-suggestions` | Address bar suggestions had UI but no model. Adds a ranked history query and a ListBox popover with arrow keys, Enter, Escape, click. | Xvfb: typing "127" lists 3 visited pages, Down + Enter opens one | upstreamable |
| `feat/search-suggestions` | The address bar never asked the search engine for suggestions. Now typed text (after a 150 ms pause) goes to the default engine's suggestions URL and the answers show below the history rows; opening one searches for it. Nothing is sent for empty text, text that looks like an address, text over 128 bytes, or when the "Search engine" suggestion setting is off. Private windows send nothing unless "Also use in Private Browsing" is on (that checkbox is still disabled in Settings). Stale requests are cancelled, 3 s timeout, no cookies. Built-in engines only; custom engines are not used yet. | Unit tests for the URL building and OpenSearch parsing (`orion_ui_search_suggestions_tests`, with ASan and UBSan). GUI and live engines: see PR for what was run | needs-cleanup (custom engines in the database are not used) |
| `fix/history-titles` | History saved empty titles because the title often arrives after load finish. Updates the entry when the title arrives. | Xvfb: two visits store "alpha page" and "beta page" | upstreamable |
| `fix/open-urls-from-command-line` | `oriongtk URL` ignored URLs; second launch opened an empty window. Desktop file had no `%U` or MimeType, so Orion could not be the default browser. | Xvfb: first launch with URL opens a tab; second launch with a relative file adds a tab to the running window | upstreamable |
| `fix/local-files-not-external` | file:// URLs showed "Open in external application?" instead of loading. | Xvfb: typing a file:// URL loads the page | upstreamable |
| `fix/printing` | Print and Export as PDF were stubs. Print now runs WebKit's print dialog; Export as PDF prints to a PDF file. | Xvfb: Ctrl+P shows the print dialog; Export as PDF writes a PDF whose text matches the page | upstreamable |
| `feat/https-upgrade` | "Automatic HTTPS upgrade" was a disabled toggle with no code. Now http:// navigations try https:// first and fall back to http on failure or on a redirect back to http. | Xvfb: http://example.com loads over https; http://neverssl.com falls back to http | needs-cleanup (fallback timer and certificate rule added by `fix/https-upgrade-fallback-timer`) |
| `fix/https-upgrade-fallback-timer` | The HTTPS upgrade fell back to http only after the network timeout (60 s or more on a host with no https). Now an upgraded load that has not started within 4 s (`kFallbackTimeoutMs`) loads the http URL, and the host is remembered as http-only. A bad certificate is never downgraded: the normal certificate error shows. A redirect back to http from the upgraded host loads http once and remembers the host, so there is no loop. Setting off means no upgrade. The decision logic is in `common/src/https_upgrade_policy.h`. Stacked on `feat/https-upgrade`. | 4 unit tests in `orion_common_logic_tests` (setting off, local/IP/port, remembered host, redirect back, certificate error, timer decision). The 4 tests pass with g++ here. The webview change is not built or run on this host (no GTK/WebKit dev libraries, no display). | upstreamable (after a build and Xvfb check) |

| `docs/runtime-packages` | Development.md listed build packages only. Adds the runtime packages for video (incl. H.264), camera, spell check, file dialogs and passwords. | Package names checked with apt-cache on Ubuntu 26.04 | upstreamable |
| `fix/download-missing-folder` | A missing download folder made every download cancel after 99 failed file names. Now the folder is created; other errors fail at once. | Xvfb: download into a non-existent XDG_DOWNLOAD_DIR creates it; file matches byte for byte | upstreamable |
| `fix/no-crash-tab-without-window` | Loading a URL in a tab that is not in a window yet dereferenced NULL and crashed. The load now waits for the tab to get a window. | Xvfb with GDK_DEBUG=no-portals: the dialog-then-new-tab steps no longer crash | needs-cleanup (root cause open, see findings) |
| `fix/ext-tabs-query` | `tabs.query` ignored its filters and returned at most the active tab (none from a service worker). Now lists open tabs and applies active, pinned, discarded, currentWindow, windowId, index, title and url filters. | Xvfb, test MV3 extension: 2 tabs gives query({}) = 2 and active+currentWindow = 1 (was 0/0) | upstreamable |
| `feat/ext-tabs-events` | No `tabs.*` event ever fired. Now onCreated, onUpdated, onActivated and onRemoved come from the core's tab and window changes. | Xvfb, test MV3 extension records created, updated (url, title), activated, removed | upstreamable |
| `feat/ext-action-badge` | Badge text was never stored or shown, and `action.getBadgeText` was missing. Now global and per-tab badge text and color are kept, `getBadgeText` works, and the toolbar button shows the badge for the active tab. | Xvfb, test MV3 extension: global "5" green badge, per-tab "7", getBadgeText returns both | upstreamable |
| `feat/ext-action-seticon` | `action.setIcon` did nothing. Now path and imageData icons work, globally and per tab, and the toolbar follows the active tab. Stacked on `feat/ext-action-badge`. | Xvfb, test MV3 extension: global path icon (red), per-tab OffscreenCanvas imageData icon (blue), callback form, switching tabs swaps them | upstreamable |
| `feat/ext-notifications` | `notifications.create` showed nothing because the app never set a notification provider. Now a GNotification provider shows them (portal, GNOME or freedesktop), with buttons, and clicks reach the extension. | Xvfb with a fake org.freedesktop.Notifications daemon: basic and list notifications with icon and 2 buttons; onShown, onClicked and onClosed(byUser) fire | upstreamable |
| `feat/ext-webnavigation` | `webNavigation` was a mock. Now main-frame onBeforeNavigate, onCommitted (typed/link/reload/form_submit), onDOMContentLoaded, onCompleted, onErrorOccurred, onReferenceFragmentUpdated and onHistoryStateUpdated fire, URL filters apply, and getFrame/getAllFrames answer. No subframe events (not visible to the host). | Xvfb, test MV3 extension logged a typed/reload/hash/pushState/connection-refused sequence; pathSuffix filter matched only gamma.html; error page not reported. Back/forward qualifier not verified (page cache) | upstreamable |
| `feat/ext-scripting` | `scripting` was a mock. Now executeScript (func+args or files, ISOLATED or MAIN world, promises awaited, errors reject), insertCSS and removeCSS work on the main frame, with host-permission checks (`host_permissions` now parsed). The extension API is installed on demand in the isolated world. registerContentScripts still missing. | Xvfb, test MV3 extension (on a local merge with `fix/ext-tabs-query`): func/args, promise, chrome.runtime.sendMessage from injected code, MAIN world, files, throw, insertCSS all as Chrome; tab without host permission refused | upstreamable |
| `fix/ext-i18n-locale` | `i18n` was fixed to the default locale and `__MSG_name__` showed raw in the toolbar. Now the system locale is used with Chrome fallback (fr_CA, fr, default), and getUILanguage/getAcceptLanguages report it. | Xvfb, test extension with en/fr/fr_CA under LANG=fr_CA and en_US: tooltip, getMessage with placeholders, @@ui_locale, accept languages all correct | upstreamable |
| `fix/ext-alarms-persist` | `alarms` were lost on restart. Now persisted per profile and extension (not in private mode); alarms missed while closed fire once after startup, waiting for the onAlarm listener. | Xvfb, test MV3 extension: alarm due while the browser was closed fired 2 s after restart, periodic alarm kept, cleared alarm stayed gone | upstreamable |
| `fix/ext-geturl-leading-slash` | `runtime.getURL("/x")` gave `scheme://id//x`. Dark Reader's popup hung on "Loading" because its sender check compares with getURL. Leading slashes are now dropped. | Xvfb, real Dark Reader 4.9.137 (Chrome MV3): popup loads; page darkening already worked on daily | upstreamable |
| `feat/extension-store-install` | Store pages could not install anything (the store button is disabled outside Chrome). Now a banner on Chrome Web Store and Firefox Add-ons detail pages installs the extension, with the same confirm dialog as Popular Extensions. | Xvfb, live stores: Dark Reader from chromewebstore.google.com and SponsorBlock from addons.mozilla.org both installed and appeared in the toolbar | upstreamable |
| `feat/import-from-browsers` | Settings > Import browser data was disabled and its dialog a mock. Now bookmarks (with folders) and the last 90 days of history import from Firefox and Chrome/Chromium/Brave/Edge/Vivaldi profiles (native, Snap, Flatpak). Passwords still go through CSV. | Xvfb with test Firefox and Chrome profiles: 3+3 bookmarks in the right folders, 3+2 history pages with titles; skipped place:, chrome://, hidden and old entries | upstreamable |
| `feat/import-passwords-chromium` | Import saved passwords from Chrome, Chromium, Brave, Edge, Vivaldi and Opera. Reads a copy of `Login Data`, decrypts v10 ("peanuts") and v11 (Safe Storage secret from the Secret Service) AES-128-CBC values, and stores them through the CSV import's dedup path (`ProfilesDb::import_password_items`). New "Passwords" switch in the import dialog with imported/skipped counts (logins without a username are skipped, like in the CSV import, because url + username identify a saved password); an unreadable profile folder (Flatpak/Snap) is reported in the dialog. | 10 unit tests in `orion_core_import_tests` (fixtures made up, ciphertexts generated with `openssl enc`, not the code under test). Compiled the dialog, core API and libsecret code against the release build flags. Not run: the GUI, a real browser profile, a real keyring | upstreamable |
| `feat/import-passwords-firefox` | The import dialog could not read passwords, only CSV files. Now a Passwords switch reads `logins.json` of the chosen Firefox profile (native, Snap, Flatpak) and decrypts it with NSS (`PK11SDR_Decrypt`) on a copy of `key4.db`. libnss3 is loaded with dlopen, so there is no new build or Flatpak dependency; the dialog says so if it is missing. A primary password is asked for in the dialog, and a wrong one shows a message and can be retyped. Logins go through the CSV import path (same duplicate rules); the dialog shows imported and skipped counts (logins without a username are skipped, as in the CSV import). Code: `core/browser_import/firefox_passwords.cpp`. | `orion_core_import_tests`: fixture profiles generated with libnss3 (no real credentials): decrypt, primary password required/wrong/right, undecryptable entries, missing key4.db, no temp files left, CSV round trip. The app builds with the new dialog. Not run: the dialog itself (no display), a real Firefox profile, Flatpak | upstreamable |
| `feat/copy-clean-link` | No way to copy a link without trackers. The link menu now has "Copy Clean Link" when the link carries tracking parameters. | Xvfb: `?id=7&utm_source=news&fbclid=abc123` copied as `?id=7`; not shown on a clean link | upstreamable |
| `fix/media-context-menu` | Right-clicking a video showed only "NOT IMPLEMENTED". Now WebKit's media items show, with state-aware labels. | Xvfb: menu Pause paused the video (time stopped), menu then showed Play; other video kept playing | upstreamable |
| `feat/screenshots` | Tools > Take Screenshot (and of Entire Page) were disabled stubs. Now they snapshot the tab and save a PNG. | Xvfb: 10x300px page gave 1390x3000 full and 1390x774 visible PNGs | upstreamable |
| `feat/rss-feed-detection` | The RSS indicator was hidden and its popover showed sample rows. Now pages that link feeds show the RSS icon; the popover lists them with Copy and Add (feed: handler, else open in a tab). | Xvfb: page with RSS+Atom+2 non-feed links listed exactly the 2 feeds (relative URL resolved); Add opened the feed; page without feeds hides it | upstreamable |
| `feat/float-on-top` | Window > Float on Top was a menu item with no action. Now it is a toggle: on X11 it asks the window manager for `_NET_WM_STATE_ABOVE` (EWMH client message, only when the surface is an X11 one). On Wayland no client API exists (no xdg-shell request, no portal), so the first click explains that and points to the window manager's own Always on Top, then the item is greyed out. Built without GTK X11 it behaves like Wayland. | Unit tests for the message payload (`orion_ui_float_on_top_tests`); Xvfb: see PARITY row | local-only |
| `feat/extension-auto-update` | Extensions never updated. Now store-installed Chrome and Firefox extensions are checked after startup and daily and replaced with newer store versions; "Do not update" is honored; disk zips are skipped. | Xvfb, live stores: downgraded Dark Reader (CRX3) and SponsorBlock (XPI) updated to 4.9.135 and 6.1.7, old packages removed, both loaded; with "Do not update" set, no update | upstreamable |
| `feat/ext-native-messaging` | `runtime.connectNative`/`sendNativeMessage` were rejected, so desktop-app companions (KeePassXC-Browser etc.) could not work. Now hosts are found in the Chrome/Firefox Linux folders, checked against allowed_origins (CRX id) / allowed_extensions (gecko id), and run over length-prefixed stdio. Stacked on `feat/extension-auto-update`. | Xvfb, Firefox-type test add-on + Python echo host: sendNativeMessage reply, port with 2 messages in order, forbidden and missing hosts refused with Chrome's messages, host exits after disconnect | upstreamable |
| `feat/ext-permissions-request` | `permissions.request` never prompted or granted. Now optional permissions/hosts get a plain-words Allow/Deny prompt, grants persist per extension and apply at once. Stacked on `feat/ext-scripting`. | Xvfb, test MV3 extension: notifications denied before, prompt, Allow, request true, notifications work, contains true, onAdded fired, undeclared permission rejected; grant kept after restart | upstreamable |
| `feat/ext-register-content-scripts` | `scripting.registerContentScripts` and related calls were not implemented. Now scripts register, persist, update, unregister and apply to open tabs on their next load; only where the extension has host access. Stacked on `feat/ext-permissions-request`, merges `feat/ext-live-content-scripts`. | Xvfb, test MV3 extension: registered script ran on beta.html without restart; duplicate id, missing file rejected; get/update/unregister as Chrome; saved to disk | upstreamable |
| `feat/ext-tabs-sendmessage` | `tabs.sendMessage` was "not implemented". Now delivers to the extension's content scripts in the tab and returns the first reply. | Xvfb, test MV3 extension: service worker pings the active tab, content script's pong comes back | upstreamable |
| `fix/ext-sender-tab` | `runtime.onMessage` sender had no `tab` or `frameId`. Now set for messages from tabs. | Xvfb, test MV3 extension: sender.tab present in the service worker | upstreamable |
| `feat/ext-live-content-scripts` | Content scripts of a newly installed or enabled extension only ran after a restart. Web views are now reconfigured when the extension list changes. | Xvfb: install test MV3 extension, navigate existing tab: script runs once, no restart | upstreamable |
| `feat/picture-in-picture` | The Picture-in-Picture menu action was a commented-out stub. Now registered; a script picks the playing (else largest visible) `<video>` and calls `requestPictureInPicture()`, or closes an open PiP. WebKitGTK has no PiP API, so today it shows "This version of WebKit does not support Picture in Picture." (no video: "no video" message). No distro or compositor code. New unit test `orion_ui_picture_in_picture_tests`. | Unit test (script shape, result parsing). GUI not run in a real session | upstreamable (the real PiP window needs engine support, not done) |

| `feat/reopen-last-session` | Menu item "Reopen All Windows from Last Session" had no action. Now non-private windows open at the end of the last session (remembered at startup, before cleanup) and not shown now are reopened, without duplicates; with nothing to reopen a dialog says so. Unsaved tab groups survive only in the restore-session startup modes (other modes delete them at startup). | Unit test `orion_ui_last_session_tests` (selection logic, built and run with g++). Not built or run in the app: no cmake or display on this host | needs-cleanup (GUI path unverified) |

## Findings without a fix yet

- New tab broken after the built-in file dialog (no portal, or
  `GDK_DEBUG=no-portals`): open Tools > Extensions > Install from Disk, cancel,
  open a new tab, load a URL. The new tab's content is never put into the
  window. It used to crash (NULL root in `orion_webview_tab_content_load_uri`);
  `fix/no-crash-tab-without-window` stops the crash, but the tab stays blank.
  Root cause still open. Happens with Ctrl+T and with the + button.
- Extensions: content scripts do run (the README says they do not).
  Checked working: `runtime.sendMessage` from a content script to an MV3
  service worker with async `sendResponse`, `storage.local` get/set,
  `notifications.create` (see `feat/ext-notifications`).
  Other README gaps not checked yet.

- Downloads default to "Ask for each download" with a folder picker that
  opens on "Recent", not on Downloads. Safari and Orion on macOS save to
  Downloads by default. Changing the default is a product decision.
- Typed-URL downloads first ask "Do you want to allow downloads on <site>?".

## Checked and working (no change needed)

- Saved passwords (Phase 2 item 7): with gnome-keyring as the Secret Service,
  the save prompt stores the login, the username field offers it on the next
  visit, and picking it fills and submits the form.
- Session restore (Phase 2 item 8): after `kill -9` of the app with two tabs
  open, a restart restores both tabs and the selected tab.
- Web process crash (Phase 2 item 8): killing one tab's WebKitWebProcess
  leaves the app and the other tab running; the crashed tab shows
  "Failed to open page".

- Video and GPU (Phase 2 item 6): H.264 (MP4) and VP9 (WebM) play under Xvfb
  with no GPU, so the forced `hardware-acceleration-policy` ALWAYS works with
  Mesa software rendering on X11. WebKitGTK 2.52 offers only ALWAYS or NEVER.
- Wayland without a GPU: under headless Weston (pixman renderer, no EGL) the
  window draws but web content stays blank, even with `LIBGL_ALWAYS_SOFTWARE=1`.
  This is not a normal desktop setup, so it needs a check on a real Wayland
  session (GPU and no-GPU) before any code change.

- Camera and microphone remembered choices: the code reads and writes the
  per-site setting (`orion_webkit_webview.cpp`, user media handler). The
  README says this is missing. Needs a test with a real camera.
- The software-GL environment variables in `app/src/main.cpp` apply only to
  debug builds.
- Test harness only: xdg-desktop-portal-gtk crashes under Xvfb here, so file
  dialogs are tested with `GDK_DEBUG=no-portals` (in-process GTK dialog).
- `daily` only, not for upstream: `.github/workflows/daily-binary.yml` builds a
  test tarball on a Namespace runner (`nscloud-ubuntu-26.04-amd64-8x16`).
- Test harness only: WebKit's web-process sandbox (bwrap) cannot start inside
  the agent sandbox, so test runs set `WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1`.
  Real use must not.

## Upstream status (checked 2026-12-28)

Upstream is active: `lofidesigner` (Zoé Kilperti) reviews and merges our PRs. No PR of ours is open there now. `daily` has been merged with `upstream/main` at `0f8b96b`.

Merged upstream:

| Upstream PR | Fix branch | Merged |
|---|---|---|
| #8 | `fix/download-missing-folder` | 2026-12-17 |
| #9 | `fix/local-files-not-external` | 2026-12-17 |
| #11 | Flatpak download folder (by lofidesigner, same bug as #8) | 2026-12-20 |
| #12 | `fix/printing` | 2026-12-20 |
| #15 | new tab selected in a space that is still loading | 2026-12-28 |
| #16 | `fix/favicon-private-addresses` | 2026-12-28 |
| #17 | PDF tab title and one history entry | 2026-12-28 |
| #18 | page focus after Enter in the address bar | 2026-12-28 |

Not upstream yet:

- Every other row in the table above (spell check, address bar suggestions, history titles, command-line URLs, HTTPS upgrade, extension APIs, import, screenshots, RSS, containers, web apps, notes and the rest).
- Security fixes (fork PRs #33 to #49): narrow Flatpak devices, security policy, signed releases, sandbox guard, console handler world, TLS exceptions, permission request types, certificate warning, ephemeral private windows, extension navigation lock, ITP scope, web process crash.
- Performance work (#50 to #58) and the perf benchmark CI.
- Fixes and tests from the review (#62 to #73, #77, #78): env bounds, libsecret without JSC, run loop race and destructor, favicon size guard (`favicon_parse.cpp`, a file upstream does not have), web app fresh profile crash, unit tests, unused variables, include trim, `action.cpp` split.
- Daily only, never upstream: `.github/workflows/daily-binary.yml`.

Open question: how to send the rest. The draft Discussion is in `drafts/upstream-discussion-structural-changes.md`.
