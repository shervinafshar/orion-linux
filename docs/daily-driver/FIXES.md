# Fix tracker

One branch per fix, cut from `upstream/main`, pushed to `origin` (our fork).
`daily` merges all of them for everyday use.

Labels: `upstreamable` (clean, tested, one concern), `needs-cleanup`, `local-only`.

| Branch | What it fixes | Tested how | Label |
|---|---|---|---|
| `fix/spell-check` | Spell check never ran: setting not applied to the web context, and WebKitGTK needs languages set. Enables the Settings toggle. | Xvfb: misspelled words in a textarea get red underlines | upstreamable |
| `feat/address-bar-suggestions` | Address bar suggestions had UI but no model. Adds a ranked history query and a ListBox popover with arrow keys, Enter, Escape, click. | Xvfb: typing "127" lists 3 visited pages, Down + Enter opens one | upstreamable |
| `fix/history-titles` | History saved empty titles because the title often arrives after load finish. Updates the entry when the title arrives. | Xvfb: two visits store "alpha page" and "beta page" | upstreamable |
| `fix/open-urls-from-command-line` | `oriongtk URL` ignored URLs; second launch opened an empty window. Desktop file had no `%U` or MimeType, so Orion could not be the default browser. | Xvfb: first launch with URL opens a tab; second launch with a relative file adds a tab to the running window | upstreamable |
| `fix/local-files-not-external` | file:// URLs showed "Open in external application?" instead of loading. | Xvfb: typing a file:// URL loads the page | upstreamable |
| `fix/printing` | Print and Export as PDF were stubs. Print now runs WebKit's print dialog; Export as PDF prints to a PDF file. | Xvfb: Ctrl+P shows the print dialog; Export as PDF writes a PDF whose text matches the page | upstreamable |
| `feat/https-upgrade` | "Automatic HTTPS upgrade" was a disabled toggle with no code. Now http:// navigations try https:// first and fall back to http on failure or on a redirect back to http. | Xvfb: http://example.com loads over https; http://neverssl.com falls back to http | needs-cleanup (fallback waits for the network timeout; add a short timer) |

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
| `feat/copy-clean-link` | No way to copy a link without trackers. The link menu now has "Copy Clean Link" when the link carries tracking parameters. | Xvfb: `?id=7&utm_source=news&fbclid=abc123` copied as `?id=7`; not shown on a clean link | upstreamable |
| `fix/media-context-menu` | Right-clicking a video showed only "NOT IMPLEMENTED". Now WebKit's media items show, with state-aware labels. | Xvfb: menu Pause paused the video (time stopped), menu then showed Play; other video kept playing | upstreamable |
| `feat/screenshots` | Tools > Take Screenshot (and of Entire Page) were disabled stubs. Now they snapshot the tab and save a PNG. | Xvfb: 10x300px page gave 1390x3000 full and 1390x774 visible PNGs | upstreamable |
| `feat/rss-feed-detection` | The RSS indicator was hidden and its popover showed sample rows. Now pages that link feeds show the RSS icon; the popover lists them with Copy and Add (feed: handler, else open in a tab). | Xvfb: page with RSS+Atom+2 non-feed links listed exactly the 2 feeds (relative URL resolved); Add opened the feed; page without feeds hides it | upstreamable |
| `feat/extension-auto-update` | Extensions never updated. Now store-installed Chrome and Firefox extensions are checked after startup and daily and replaced with newer store versions; "Do not update" is honored; disk zips are skipped. | Xvfb, live stores: downgraded Dark Reader (CRX3) and SponsorBlock (XPI) updated to 4.9.135 and 6.1.7, old packages removed, both loaded; with "Do not update" set, no update | upstreamable |
| `feat/ext-native-messaging` | `runtime.connectNative`/`sendNativeMessage` were rejected, so desktop-app companions (KeePassXC-Browser etc.) could not work. Now hosts are found in the Chrome/Firefox Linux folders, checked against allowed_origins (CRX id) / allowed_extensions (gecko id), and run over length-prefixed stdio. Stacked on `feat/extension-auto-update`. | Xvfb, Firefox-type test add-on + Python echo host: sendNativeMessage reply, port with 2 messages in order, forbidden and missing hosts refused with Chrome's messages, host exits after disconnect | upstreamable |
| `feat/ext-permissions-request` | `permissions.request` never prompted or granted. Now optional permissions/hosts get a plain-words Allow/Deny prompt, grants persist per extension and apply at once. Stacked on `feat/ext-scripting`. | Xvfb, test MV3 extension: notifications denied before, prompt, Allow, request true, notifications work, contains true, onAdded fired, undeclared permission rejected; grant kept after restart | upstreamable |
| `feat/ext-register-content-scripts` | `scripting.registerContentScripts` and related calls were not implemented. Now scripts register, persist, update, unregister and apply to open tabs on their next load; only where the extension has host access. Stacked on `feat/ext-permissions-request`, merges `feat/ext-live-content-scripts`. | Xvfb, test MV3 extension: registered script ran on beta.html without restart; duplicate id, missing file rejected; get/update/unregister as Chrome; saved to disk | upstreamable |
| `feat/ext-tabs-sendmessage` | `tabs.sendMessage` was "not implemented". Now delivers to the extension's content scripts in the tab and returns the first reply. | Xvfb, test MV3 extension: service worker pings the active tab, content script's pong comes back | upstreamable |
| `fix/ext-sender-tab` | `runtime.onMessage` sender had no `tab` or `frameId`. Now set for messages from tabs. | Xvfb, test MV3 extension: sender.tab present in the service worker | upstreamable |
| `feat/ext-live-content-scripts` | Content scripts of a newly installed or enabled extension only ran after a restart. Web views are now reconfigured when the extension list changes. | Xvfb: install test MV3 extension, navigate existing tab: script runs once, no restart | upstreamable |
| `feat/download-dont-ask-again` | "Ask for each download" now asks Save / Choose Folder / Cancel, with a "Don't ask again" checkbox that makes the choice the default (Downloads or that folder). Stacked on `fix/download-missing-folder`, so a remembered folder that was removed is recreated. | Xvfb: tick + Save: file in Downloads, next download silent, Settings shows Downloads; tick + Choose Folder: setting = that folder; removed folder is recreated on next download | upstreamable |
| `feat/containers-core` | Containers (Mac parity): each container is its own cookie and storage jar inside a profile (one WebKit network session per container, data in `<profile>/containers/<id>/`). Tabs store `container_id` (migration 0088); links, `target=_blank`, popups and the preview window stay in the opener's container. Defaults: Shopping, Social media, Flights. | Xvfb, cookie+localStorage test page: container and default tabs do not see each other's data; both survive restart; middle-click and target=_blank stay in container | upstreamable |
| `feat/containers-ui` | Containers menus: New Tab in Container (new-tab button and File menu), colored mark on tabs, tab menu Reopen in Container, Settings > Tabs > Manage Containers (add, rename, recolor, delete). Also fixes the new-tab popover keeping a stale size (cut-off rows, also upstream). Stacked on `feat/containers-core`. | Xvfb: menu lists 3 defaults; orange mark on Shopping tab; Reopen > Social media gives blue tab in jar 2 and closes the old one; mark kept after restart; dialog add/rename/delete update the DB | upstreamable |
| `feat/container-rules` | Container site rules: a site (and its subdomains) always opens in its container; most specific rule wins. Checked on the main-frame response (also catches redirects); the page reopens in a tab in the right container and a fresh source tab closes. Tab menu "Always Open <site> in This Container" toggle; Site Rules list in the Containers dialog. Stacked on `feat/containers-ui`. | Xvfb: rule localhost:8765 -> Shopping moved a default-tab load into a Shopping tab and closed the start tab; "Stop Always Opening" removed it; the same URL then stays in the default jar | upstreamable |
| `feat/container-data` | Website data per container: Manage Website Data has a container picker (list and remove work on that jar); Reset Orion clears cookies/cache/storage in every jar; deleting a container removes its data. Stacked on `feat/container-rules`. | Xvfb: Shopping jar lists its own localhost cookie + local storage; Remove all empties it and leaves the default jar unchanged | upstreamable |
| `feat/web-apps` | Install Site as App was a mock (sample text; Create only closed it). Now it takes the tab's title, URL and icon, writes `~/.local/share/applications/orion-webapp-<name>.desktop`, and `oriongtk --web-app=<url>` opens the site in a window without browser toolbars (forwarded to a running Orion). Stacked on `fix/open-urls-from-command-line`. Limit: app windows share Orion's taskbar icon. | Xvfb: Create wrote a valid launcher and opened a chromeless window; disabled on Start Page; two launcher runs with Orion running opened two app windows | upstreamable |
| `feat/notes` | Tools > Notes / toolbar Notes / Ctrl+Super+I did nothing (stub action). Now opens `orion://notes/` in a tab (or switches to it): note list + editor, saved as you type, TXT/MD format, Export, Delete. New `notes` table (migration 0089). No Markdown preview or revision history yet. | Xvfb: two notes typed in are stored (one md); after restart the Notes tab returns with both | upstreamable |
| `feat/ext-webrequest` | webRequest listeners never fired. New WebKit web process extension (`orion-web-process-extension.so`) reports each page request; onBeforeRequest and onBeforeSendHeaders fire for all requests, onCompleted for the main document. url/type/tabId filters and host permissions apply. Observe-only (no blocking). Release tarball must ship `lib/web-process-extensions/`. | Xvfb, test MV3 extension: main_frame/stylesheet/script/image seen with tabId; 6 request headers; onCompleted 200; types filter works; no events for a host without permission | upstreamable |
| `fix/external-links-profile` | Settings > General "Open external links in" was greyed out and ignored. Enabled; URLs from other apps go to the active window (last active profile) or to a window of the default profile (opening one if needed). Stacked on `fix/open-urls-from-command-line`. | Xvfb: Work profile active with "Default profile" set; `oriongtk URL` added the tab to the Default profile's window | upstreamable |
| `feat/copy-link-highlight` | Copy Link with Highlight (Mac parity): page menu item for selected text copies `URL#:~:text=...` (start,end form for long selections). | Xvfb: "block 4" selected gives `long.html#:~:text=block%204`; opening it scrolls to and highlights block 4 | upstreamable |
| `feat/console-errors-indicator` | Console errors indicator (Mac parity): red warning icon with the error count in the address bar when the page logged JS errors; click opens the Web Inspector (`win.open-console` was a stub). Errors come from the web process extension's console-message-sent; favicon 404 is ignored. Stacked on `feat/ext-webrequest`. | Xvfb: 2 console.error + 1 uncaught shows "3"; console lists them; a clean page hides it | upstreamable |
| `feat/privacy-badge` | Privacy Report badge (Mac parity): the privacy shield shows the count of known trackers (ITP) the current page loaded, same as the popover's "Blocked Trackers". Follows the tab; hidden at 0. | Xvfb, real sites: theguardian.com shows "2", popover lists the same 2; local page shows none | upstreamable |
| `feat/dynamic-window-color` | Website color (Mac parity): enables "Show website color for compact & vertical tabs" (was greyed out). In compact or vertical layout the header bar takes the page's theme-color, with contrasting text. | Xvfb: tc.html (#1565c0) turns header blue in Compact; page without theme-color, Standard layout, and setting off all leave it unchanged | upstreamable |
| `feat/tab-groups` | Tab Groups (Mac parity): the keyboard shortcut saved on a Tab Group was stored but never registered. Now it opens the group: focuses its window, or switches in place / opens a new window per "Switch saved windows in place". Saving, switching, next/previous group already worked. Sync stays deferred. | Xvfb: Research with Ctrl+Alt+R; from another group the shortcut switches to Research; still works after restart | upstreamable |
| `feat/external-link-previews` | External link previews (Mac parity): enables "Open external links in Preview (hold Shift to open in new tab)" (default on, as on Mac). One link from another app, with Orion running, opens in the existing Preview Window. Shift, several links, private window, setting off, or cold start open tabs. Also fixes the Preview Window's open-in-tab button, which left a blank tab; it now reloads the URL in a new selected tab. Stacked on `fix/external-links-profile`. | Xvfb: URL sent to running Orion shows the preview; open-in-tab shows the page; Shift and setting off open a tab | upstreamable |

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
