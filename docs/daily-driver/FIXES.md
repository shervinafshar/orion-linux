# Fix tracker

One branch per fix, cut from `upstream/main`, pushed to `origin` (our fork).
`daily` merges all of them for everyday use.

Labels: `upstreamable` (clean, tested, one concern), `needs-cleanup`, `local-only`.

Status: every branch below is merged into `daily`. Details (what, cause, test) follow the table.

| Branch | Label | Upstream |
|---|---|---|
| `fix/spell-check` | upstreamable | not sent |
| `feat/address-bar-suggestions` | upstreamable | not sent |
| `fix/history-titles` | upstreamable | not sent |
| `fix/open-urls-from-command-line` | upstreamable | not sent |
| `fix/local-files-not-external` | upstreamable | merged upstream #9 |
| `fix/printing` | upstreamable | upstream PR #12 open |
| `feat/https-upgrade` | needs-cleanup | not sent |
| `docs/runtime-packages` | upstreamable | not sent |
| `fix/download-missing-folder` | upstreamable | merged upstream #8 |
| `fix/no-crash-tab-without-window` | needs-cleanup | not sent |
| `fix/ext-tabs-query` | upstreamable | not sent |
| `feat/ext-tabs-events` | upstreamable | not sent |
| `feat/ext-action-badge` | upstreamable | not sent |
| `feat/ext-action-seticon` | upstreamable | not sent |
| `feat/ext-notifications` | upstreamable | not sent |
| `feat/ext-webnavigation` | upstreamable | not sent |
| `feat/ext-scripting` | upstreamable | not sent |
| `fix/ext-i18n-locale` | upstreamable | not sent |
| `fix/ext-alarms-persist` | upstreamable | not sent |
| `fix/ext-geturl-leading-slash` | upstreamable | not sent |
| `feat/extension-store-install` | upstreamable | not sent |
| `feat/import-from-browsers` | upstreamable | not sent |
| `feat/copy-clean-link` | upstreamable | not sent |
| `fix/media-context-menu` | upstreamable | not sent |
| `feat/screenshots` | upstreamable | not sent |
| `feat/rss-feed-detection` | upstreamable | not sent |
| `feat/extension-auto-update` | upstreamable | not sent |
| `feat/ext-native-messaging` | upstreamable | not sent |
| `feat/ext-permissions-request` | upstreamable | not sent |
| `feat/ext-register-content-scripts` | upstreamable | not sent |
| `feat/ext-tabs-sendmessage` | upstreamable | not sent |
| `fix/ext-sender-tab` | upstreamable | not sent |
| `feat/ext-live-content-scripts` | upstreamable | not sent |
| `feat/download-dont-ask-again` | upstreamable | not sent |
| `feat/containers-core` | upstreamable | not sent |
| `feat/containers-ui` | upstreamable | not sent |
| `feat/container-rules` | upstreamable | not sent |
| `feat/container-data` | upstreamable | not sent |
| `feat/web-apps` | upstreamable | not sent |
| `feat/notes` | upstreamable | not sent |
| `feat/ext-webrequest` | upstreamable | not sent |
| `fix/external-links-profile` | upstreamable | not sent |
| `feat/copy-link-highlight` | upstreamable | not sent |
| `feat/console-errors-indicator` | upstreamable | not sent |
| `feat/privacy-badge` | upstreamable | not sent |
| `feat/dynamic-window-color` | upstreamable | not sent |
| `feat/tab-groups` | upstreamable | not sent |
| `feat/external-link-previews` | upstreamable | not sent |
| `feat/youtube-adblock` | upstreamable | not sent |
| `fix/ext-active-tab` | upstreamable | not sent |
| `fix/ext-open-tab` | upstreamable | not sent |
| `fix/ext-vimium` | upstreamable | not sent |
| `fix/ext-web-accessible-resources` | upstreamable | not sent |
| `fix/ext-action-onclicked` | upstreamable | not sent |
| `fix/ext-api-call-matching` | upstreamable | not sent |
| `fix/ext-manifest-messages` | upstreamable | not sent |
| `fix/ext-webrequest-constants` | upstreamable | not sent |
| `fix/ext-browseraction-methods` | upstreamable | not sent |
| `fix/ext-commands-api` | upstreamable | not sent |
| `fix/ext-tabs-get-update-remove` | upstreamable | not sent |
| `fix/ext-null-optional-members` | upstreamable | not sent |
| `fix/ext-action-set-popup` | upstreamable | not sent |
| `fix/ext-data-collection-permissions` | upstreamable | not sent |
| `fix/ext-tabs-execute-script` | upstreamable | not sent |
| `fix/ext-page-script-csp` | upstreamable | not sent |
| `fix/ext-frame-context` | upstreamable | not sent |
| `feat/ext-webrequest-blocking` | upstreamable | not sent |
| `feat/ext-compat-mode` | upstreamable | not sent |
| `fix/ext-webrequest-early-requests` | upstreamable | not sent |
| `fix/ext-webrequest-promise-cap` | upstreamable | not sent |
| `feat/ext-fresh-install-hold` | fork-only | not sent |
| `fix/ext-sender-frame-id` | upstreamable | not sent |
| `fix/ext-startup-checks` | upstreamable | not sent |
| `test/more-unit-tests` | upstreamable | not sent |
| `ci/coverage` | fork-only | not sent |
| `ci/ext-smoke` | fork-only | not sent |
| `ci/ext-smoke-flaky` | fork-only | not sent |
| `test/core-db` | upstreamable | not sent |
| `test/core-import` | upstreamable | not sent |
| `test/core-webext` | upstreamable | not sent |
| `test/core-common-sync` | upstreamable | not sent |
| `fix/core-db-bugs` | upstreamable | not sent |
| `fix/core-bookmark-html` | upstreamable | not sent |
| `fix/core-common-bugs` | upstreamable | not sent |
| `fix/core-webext-locale` | upstreamable | not sent |
| `fix/launch-url-tab` | upstreamable | not sent |

## Details

### `fix/spell-check`

- Fix: Spell check never ran: setting not applied to the web context, and WebKitGTK needs languages set. Enables the Settings toggle.
- Tested: Xvfb: misspelled words in a textarea get red underlines
- Label: upstreamable

### `feat/address-bar-suggestions`

- Fix: Address bar suggestions had UI but no model. Adds a ranked history query and a ListBox popover with arrow keys, Enter, Escape, click.
- Tested: Xvfb: typing "127" lists 3 visited pages, Down + Enter opens one
- Label: upstreamable

### `fix/history-titles`

- Fix: History saved empty titles because the title often arrives after load finish. Updates the entry when the title arrives.
- Tested: Xvfb: two visits store "alpha page" and "beta page"
- Label: upstreamable

### `fix/open-urls-from-command-line`

- Fix: `oriongtk URL` ignored URLs; second launch opened an empty window. Desktop file had no `%U` or MimeType, so Orion could not be the default browser.
- Tested: Xvfb: first launch with URL opens a tab; second launch with a relative file adds a tab to the running window
- Label: upstreamable

### `fix/local-files-not-external`

- Fix: file:// URLs showed "Open in external application?" instead of loading.
- Tested: Xvfb: typing a file:// URL loads the page
- Label: upstreamable

### `fix/printing`

- Fix: Print and Export as PDF were stubs. Print now runs WebKit's print dialog; Export as PDF prints to a PDF file.
- Tested: Xvfb: Ctrl+P shows the print dialog; Export as PDF writes a PDF whose text matches the page
- Label: upstreamable

### `feat/https-upgrade`

- Fix: "Automatic HTTPS upgrade" was a disabled toggle with no code. Now http:// navigations try https:// first and fall back to http on failure or on a redirect back to http.
- Tested: Xvfb: http://example.com loads over https; http://neverssl.com falls back to http
- Label: needs-cleanup (fallback waits for the network timeout; add a short timer)

### `docs/runtime-packages`

- Fix: Development.md listed build packages only. Adds the runtime packages for video (incl. H.264), camera, spell check, file dialogs and passwords.
- Tested: Package names checked with apt-cache on Ubuntu 26.04
- Label: upstreamable

### `fix/download-missing-folder`

- Fix: A missing download folder made every download cancel after 99 failed file names. Now the folder is created; other errors fail at once.
- Tested: Xvfb: download into a non-existent XDG_DOWNLOAD_DIR creates it; file matches byte for byte
- Label: upstreamable

### `fix/no-crash-tab-without-window`

- Fix: Loading a URL in a tab that is not in a window yet dereferenced NULL and crashed. The load now waits for the tab to get a window.
- Tested: Xvfb with GDK_DEBUG=no-portals: the dialog-then-new-tab steps no longer crash
- Label: needs-cleanup (root cause open, see findings)

### `fix/ext-tabs-query`

- Fix: `tabs.query` ignored its filters and returned at most the active tab (none from a service worker). Now lists open tabs and applies active, pinned, discarded, currentWindow, windowId, index, title and url filters.
- Tested: Xvfb, test MV3 extension: 2 tabs gives query({}) = 2 and active+currentWindow = 1 (was 0/0)
- Label: upstreamable

### `feat/ext-tabs-events`

- Fix: No `tabs.*` event ever fired. Now onCreated, onUpdated, onActivated and onRemoved come from the core's tab and window changes.
- Tested: Xvfb, test MV3 extension records created, updated (url, title), activated, removed
- Label: upstreamable

### `feat/ext-action-badge`

- Fix: Badge text was never stored or shown, and `action.getBadgeText` was missing. Now global and per-tab badge text and color are kept, `getBadgeText` works, and the toolbar button shows the badge for the active tab.
- Tested: Xvfb, test MV3 extension: global "5" green badge, per-tab "7", getBadgeText returns both
- Label: upstreamable

### `feat/ext-action-seticon`

- Fix: `action.setIcon` did nothing. Now path and imageData icons work, globally and per tab, and the toolbar follows the active tab. Stacked on `feat/ext-action-badge`.
- Tested: Xvfb, test MV3 extension: global path icon (red), per-tab OffscreenCanvas imageData icon (blue), callback form, switching tabs swaps them
- Label: upstreamable

### `feat/ext-notifications`

- Fix: `notifications.create` showed nothing because the app never set a notification provider. Now a GNotification provider shows them (portal, GNOME or freedesktop), with buttons, and clicks reach the extension.
- Tested: Xvfb with a fake org.freedesktop.Notifications daemon: basic and list notifications with icon and 2 buttons; onShown, onClicked and onClosed(byUser) fire
- Label: upstreamable

### `feat/ext-webnavigation`

- Fix: `webNavigation` was a mock. Now main-frame onBeforeNavigate, onCommitted (typed/link/reload/form_submit), onDOMContentLoaded, onCompleted, onErrorOccurred, onReferenceFragmentUpdated and onHistoryStateUpdated fire, URL filters apply, and getFrame/getAllFrames answer. No subframe events (not visible to the host).
- Tested: Xvfb, test MV3 extension logged a typed/reload/hash/pushState/connection-refused sequence; pathSuffix filter matched only gamma.html; error page not reported. Back/forward qualifier not verified (page cache)
- Label: upstreamable

### `feat/ext-scripting`

- Fix: `scripting` was a mock. Now executeScript (func+args or files, ISOLATED or MAIN world, promises awaited, errors reject), insertCSS and removeCSS work on the main frame, with host-permission checks (`host_permissions` now parsed). The extension API is installed on demand in the isolated world. registerContentScripts still missing.
- Tested: Xvfb, test MV3 extension (on a local merge with `fix/ext-tabs-query`): func/args, promise, chrome.runtime.sendMessage from injected code, MAIN world, files, throw, insertCSS all as Chrome; tab without host permission refused
- Label: upstreamable

### `fix/ext-i18n-locale`

- Fix: `i18n` was fixed to the default locale and `__MSG_name__` showed raw in the toolbar. Now the system locale is used with Chrome fallback (fr_CA, fr, default), and getUILanguage/getAcceptLanguages report it.
- Tested: Xvfb, test extension with en/fr/fr_CA under LANG=fr_CA and en_US: tooltip, getMessage with placeholders, @@ui_locale, accept languages all correct
- Label: upstreamable

### `fix/ext-alarms-persist`

- Fix: `alarms` were lost on restart. Now persisted per profile and extension (not in private mode); alarms missed while closed fire once after startup, waiting for the onAlarm listener.
- Tested: Xvfb, test MV3 extension: alarm due while the browser was closed fired 2 s after restart, periodic alarm kept, cleared alarm stayed gone
- Label: upstreamable

### `fix/ext-geturl-leading-slash`

- Fix: `runtime.getURL("/x")` gave `scheme://id//x`. Dark Reader's popup hung on "Loading" because its sender check compares with getURL. Leading slashes are now dropped.
- Tested: Xvfb, real Dark Reader 4.9.137 (Chrome MV3): popup loads; page darkening already worked on daily
- Label: upstreamable

### `feat/extension-store-install`

- Fix: Store pages could not install anything (the store button is disabled outside Chrome). Now a banner on Chrome Web Store and Firefox Add-ons detail pages installs the extension, with the same confirm dialog as Popular Extensions.
- Tested: Xvfb, live stores: Dark Reader from chromewebstore.google.com and SponsorBlock from addons.mozilla.org both installed and appeared in the toolbar
- Label: upstreamable

### `feat/import-from-browsers`

- Fix: Settings > Import browser data was disabled and its dialog a mock. Now bookmarks (with folders) and the last 90 days of history import from Firefox and Chrome/Chromium/Brave/Edge/Vivaldi profiles (native, Snap, Flatpak). Passwords still go through CSV.
- Tested: Xvfb with test Firefox and Chrome profiles: 3+3 bookmarks in the right folders, 3+2 history pages with titles; skipped place:, chrome://, hidden and old entries
- Label: upstreamable

### `feat/copy-clean-link`

- Fix: No way to copy a link without trackers. The link menu now has "Copy Clean Link" when the link carries tracking parameters.
- Tested: Xvfb: `?id=7&utm_source=news&fbclid=abc123` copied as `?id=7`; not shown on a clean link
- Label: upstreamable

### `fix/media-context-menu`

- Fix: Right-clicking a video showed only "NOT IMPLEMENTED". Now WebKit's media items show, with state-aware labels.
- Tested: Xvfb: menu Pause paused the video (time stopped), menu then showed Play; other video kept playing
- Label: upstreamable

### `feat/screenshots`

- Fix: Tools > Take Screenshot (and of Entire Page) were disabled stubs. Now they snapshot the tab and save a PNG.
- Tested: Xvfb: 10x300px page gave 1390x3000 full and 1390x774 visible PNGs
- Label: upstreamable

### `feat/rss-feed-detection`

- Fix: The RSS indicator was hidden and its popover showed sample rows. Now pages that link feeds show the RSS icon; the popover lists them with Copy and Add (feed: handler, else open in a tab).
- Tested: Xvfb: page with RSS+Atom+2 non-feed links listed exactly the 2 feeds (relative URL resolved); Add opened the feed; page without feeds hides it
- Label: upstreamable

### `feat/extension-auto-update`

- Fix: Extensions never updated. Now store-installed Chrome and Firefox extensions are checked after startup and daily and replaced with newer store versions; "Do not update" is honored; disk zips are skipped.
- Tested: Xvfb, live stores: downgraded Dark Reader (CRX3) and SponsorBlock (XPI) updated to 4.9.135 and 6.1.7, old packages removed, both loaded; with "Do not update" set, no update
- Label: upstreamable

### `feat/ext-native-messaging`

- Fix: `runtime.connectNative`/`sendNativeMessage` were rejected, so desktop-app companions (KeePassXC-Browser etc.) could not work. Now hosts are found in the Chrome/Firefox Linux folders, checked against allowed_origins (CRX id) / allowed_extensions (gecko id), and run over length-prefixed stdio. Stacked on `feat/extension-auto-update`.
- Tested: Xvfb, Firefox-type test add-on + Python echo host: sendNativeMessage reply, port with 2 messages in order, forbidden and missing hosts refused with Chrome's messages, host exits after disconnect
- Label: upstreamable

### `feat/ext-permissions-request`

- Fix: `permissions.request` never prompted or granted. Now optional permissions/hosts get a plain-words Allow/Deny prompt, grants persist per extension and apply at once. Stacked on `feat/ext-scripting`.
- Tested: Xvfb, test MV3 extension: notifications denied before, prompt, Allow, request true, notifications work, contains true, onAdded fired, undeclared permission rejected; grant kept after restart
- Label: upstreamable

### `feat/ext-register-content-scripts`

- Fix: `scripting.registerContentScripts` and related calls were not implemented. Now scripts register, persist, update, unregister and apply to open tabs on their next load; only where the extension has host access. Stacked on `feat/ext-permissions-request`, merges `feat/ext-live-content-scripts`.
- Tested: Xvfb, test MV3 extension: registered script ran on beta.html without restart; duplicate id, missing file rejected; get/update/unregister as Chrome; saved to disk
- Label: upstreamable

### `feat/ext-tabs-sendmessage`

- Fix: `tabs.sendMessage` was "not implemented". Now delivers to the extension's content scripts in the tab and returns the first reply.
- Tested: Xvfb, test MV3 extension: service worker pings the active tab, content script's pong comes back
- Label: upstreamable

### `fix/ext-sender-tab`

- Fix: `runtime.onMessage` sender had no `tab` or `frameId`. Now set for messages from tabs.
- Tested: Xvfb, test MV3 extension: sender.tab present in the service worker
- Label: upstreamable

### `feat/ext-live-content-scripts`

- Fix: Content scripts of a newly installed or enabled extension only ran after a restart. Web views are now reconfigured when the extension list changes.
- Tested: Xvfb: install test MV3 extension, navigate existing tab: script runs once, no restart
- Label: upstreamable

### `feat/download-dont-ask-again`

- Fix: "Ask for each download" now asks Save / Choose Folder / Cancel, with a "Don't ask again" checkbox that makes the choice the default (Downloads or that folder). Stacked on `fix/download-missing-folder`, so a remembered folder that was removed is recreated.
- Tested: Xvfb: tick + Save: file in Downloads, next download silent, Settings shows Downloads; tick + Choose Folder: setting = that folder; removed folder is recreated on next download
- Label: upstreamable

### `feat/containers-core`

- Fix: Containers (Mac parity): each container is its own cookie and storage jar inside a profile (one WebKit network session per container, data in `<profile>/containers/<id>/`). Tabs store `container_id` (migration 0088); links, `target=_blank`, popups and the preview window stay in the opener's container. Defaults: Shopping, Social media, Flights.
- Tested: Xvfb, cookie+localStorage test page: container and default tabs do not see each other's data; both survive restart; middle-click and target=_blank stay in container
- Label: upstreamable

### `feat/containers-ui`

- Fix: Containers menus: New Tab in Container (new-tab button and File menu), colored mark on tabs, tab menu Reopen in Container, Settings > Tabs > Manage Containers (add, rename, recolor, delete). Also fixes the new-tab popover keeping a stale size (cut-off rows, also upstream). Stacked on `feat/containers-core`.
- Tested: Xvfb: menu lists 3 defaults; orange mark on Shopping tab; Reopen > Social media gives blue tab in jar 2 and closes the old one; mark kept after restart; dialog add/rename/delete update the DB
- Label: upstreamable

### `feat/container-rules`

- Fix: Container site rules: a site (and its subdomains) always opens in its container; most specific rule wins. Checked on the main-frame response (also catches redirects); the page reopens in a tab in the right container and a fresh source tab closes. Tab menu `Always Open <site> in This Container` toggle; Site Rules list in the Containers dialog. Stacked on `feat/containers-ui`.
- Tested: Xvfb: rule localhost:8765 -> Shopping moved a default-tab load into a Shopping tab and closed the start tab; "Stop Always Opening" removed it; the same URL then stays in the default jar
- Label: upstreamable

### `feat/container-data`

- Fix: Website data per container: Manage Website Data has a container picker (list and remove work on that jar); Reset Orion clears cookies/cache/storage in every jar; deleting a container removes its data. Stacked on `feat/container-rules`.
- Tested: Xvfb: Shopping jar lists its own localhost cookie + local storage; Remove all empties it and leaves the default jar unchanged
- Label: upstreamable

### `feat/web-apps`

- Fix: Install Site as App was a mock (sample text; Create only closed it). Now it takes the tab's title, URL and icon, writes `~/.local/share/applications/orion-webapp-<name>.desktop`, and `oriongtk --web-app=<url>` opens the site in a window without browser toolbars (forwarded to a running Orion). Stacked on `fix/open-urls-from-command-line`. Limit: app windows share Orion's taskbar icon.
- Tested: Xvfb: Create wrote a valid launcher and opened a chromeless window; disabled on Start Page; two launcher runs with Orion running opened two app windows
- Label: upstreamable

### `feat/notes`

- Fix: Tools > Notes / toolbar Notes / Ctrl+Super+I did nothing (stub action). Now opens `orion://notes/` in a tab (or switches to it): note list + editor, saved as you type, TXT/MD format, Export, Delete. New `notes` table (migration 0089). No Markdown preview or revision history yet.
- Tested: Xvfb: two notes typed in are stored (one md); after restart the Notes tab returns with both
- Label: upstreamable

### `feat/ext-webrequest`

- Fix: webRequest listeners never fired. New WebKit web process extension (`orion-web-process-extension.so`) reports each page request; onBeforeRequest and onBeforeSendHeaders fire for all requests, onCompleted for the main document. url/type/tabId filters and host permissions apply. Observe-only (no blocking). Release tarball must ship `lib/web-process-extensions/`.
- Tested: Xvfb, test MV3 extension: main_frame/stylesheet/script/image seen with tabId; 6 request headers; onCompleted 200; types filter works; no events for a host without permission
- Label: upstreamable

### `fix/external-links-profile`

- Fix: Settings > General "Open external links in" was greyed out and ignored. Enabled; URLs from other apps go to the active window (last active profile) or to a window of the default profile (opening one if needed). Stacked on `fix/open-urls-from-command-line`.
- Tested: Xvfb: Work profile active with "Default profile" set; `oriongtk URL` added the tab to the Default profile's window
- Label: upstreamable

### `feat/copy-link-highlight`

- Fix: Copy Link with Highlight (Mac parity): page menu item for selected text copies `URL#:~:text=...` (start,end form for long selections).
- Tested: Xvfb: "block 4" selected gives `long.html#:~:text=block%204`; opening it scrolls to and highlights block 4
- Label: upstreamable

### `feat/console-errors-indicator`

- Fix: Console errors indicator (Mac parity): red warning icon with the error count in the address bar when the page logged JS errors; click opens the Web Inspector (`win.open-console` was a stub). Errors come from the web process extension's console-message-sent; favicon 404 is ignored. Stacked on `feat/ext-webrequest`.
- Tested: Xvfb: 2 console.error + 1 uncaught shows "3"; console lists them; a clean page hides it
- Label: upstreamable

### `feat/privacy-badge`

- Fix: Privacy Report badge (Mac parity): the privacy shield shows the count of known trackers (ITP) the current page loaded, same as the popover's "Blocked Trackers". Follows the tab; hidden at 0.
- Tested: Xvfb, real sites: theguardian.com shows "2", popover lists the same 2; local page shows none
- Label: upstreamable

### `feat/dynamic-window-color`

- Fix: Website color (Mac parity): enables "Show website color for compact & vertical tabs" (was greyed out). In compact or vertical layout the header bar takes the page's theme-color, with contrasting text.
- Tested: Xvfb: tc.html (#1565c0) turns header blue in Compact; page without theme-color, Standard layout, and setting off all leave it unchanged
- Label: upstreamable

### `feat/tab-groups`

- Fix: Tab Groups (Mac parity): the keyboard shortcut saved on a Tab Group was stored but never registered. Now it opens the group: focuses its window, or switches in place / opens a new window per "Switch saved windows in place". Saving, switching, next/previous group already worked. Sync stays deferred.
- Tested: Xvfb: Research with Ctrl+Alt+R; from another group the shortcut switches to Research; still works after restart
- Label: upstreamable

### `feat/external-link-previews`

- Fix: External link previews (Mac parity): enables "Open external links in Preview (hold Shift to open in new tab)" (default on, as on Mac). One link from another app, with Orion running, opens in the existing Preview Window. Shift, several links, private window, setting off, or cold start open tabs. Also fixes the Preview Window's open-in-tab button, which left a blank tab; it now reloads the URL in a new selected tab. Stacked on `fix/external-links-profile`.
- Tested: Xvfb: URL sent to running Orion shows the preview; open-in-tab shows the page; Shift and setting off open a tab
- Label: upstreamable

### `feat/youtube-adblock`

- Fix: YouTube ad blocking (Mac parity): new Settings > Privacy "Block YouTube ads (applies on reload)", default on. A document-start user script on YouTube strips ad fields from player data, skips ads that still play, hides ad slots.
- Tested: Xvfb: local page imitating YouTube (with a temporary 127.0.0.1 allow-list entry, removed before commit): data pruned, slot hidden, Skip clicked; setting off: not injected; real youtube.com watch page loads and plays
- Label: upstreamable

### `fix/ext-active-tab`

- Fix: A new window never saved its selected tab (the sync is blocked while tabs load), so `tabs.query({active: true})` from a background page found nothing; Dark Reader's popup showed "about:". Now saved after loading when none was stored. Found by the Phase 5 item 10 real-extension test.
- Tested: Xvfb: fresh profile, window selected_tab_id 1 (was 0); Dark Reader popup shows 127.0.0.1:8765 (was about:); on the daily build it is no longer "protected"
- Label: upstreamable

### `fix/ext-open-tab`

- Fix: `tabs.create` and `runtime.openOptionsPage` were not implemented, so extension buttons that open a page did nothing. Now they open a tab (absolute or extension-relative URL; window = windowId, caller's, or selected; active selects it via a new optional `WebViewHost::web_view_select_created_tab`). Manifest schema gains `options_ui`/`options_page`. Found by the item 10 test.
- Tested: Xvfb, daily build: uBlock Origin popup "Open the dashboard" opens and selects the dashboard tab. Still broken (other cause, popup to background messaging): Stylus manager, Violentmonkey dashboard
- Label: upstreamable

### `fix/ext-vimium`

- Fix: Vimium (Firefox build) showed no link hints or help. Two causes: `runtime.getBrowserInfo` / `getPlatformInfo` had no implementation (the generated default rejects), which broke Vimium's background start; and `storage.session.setAccessLevel` was hidden from content scripts, so Vimium's content scripts swapped `storage.session` for `storage.local` and read an empty key mapping (`keyChar in mapping` TypeError on every key). Implemented both runtime calls and exposed `setAccessLevel` in all contexts (still rejected for content scripts).
- Tested: Xvfb, daily build: Vimium `f` shows link hints (A, D, S) on links.html. `?` (help dialog) still shows nothing: see `fix/ext-web-accessible-resources` and the iframe note below
- Label: upstreamable

### `fix/ext-web-accessible-resources`

- Fix: Extension URLs requested by a web page, or by an extension iframe inside a page, got 403 ("outside security origin") because the check compared the extension id with the top-level page's host. Now `web_accessible_resources` (MV2 and MV3 forms) is honoured, own-document requests are recognised by Origin/Referer, and header-less stylesheet/image/font requests pass.
- Tested: Xvfb, daily build: the "outside security origin" warnings for Vimium's help iframe are gone and the iframe document loads. The dialog still does not appear: scripts inside an extension iframe in a web page get "WebExtensions: inaccessible context" (the native bridge identifies the extension from the top-level page host; trusting the frame needs WebKit frame info).
- Label: upstreamable

### `fix/ext-action-onclicked`

- Fix: Toolbar buttons of extensions with no popup opened an empty white popover and never fired `action.onClicked` / `browserAction.onClicked` (Video DownloadHelper, Enhancer for YouTube, others). Now such a click fires onClicked instead.
- Tested: Xvfb, daily 7cbcfa3: Enhancer for YouTube's button opens its settings tab (was blank popup). 1Password's button still shows nothing
- Label: upstreamable

### `fix/ext-api-call-matching`

- Fix: The API binder rejected calls with an extra trailing callback or `undefined` first argument ("No unambiguous v2 overload"), e.g. Tampermonkey `runtime.getBrowserInfo(cb)`, Raindrop `runtime.sendMessage(undefined, msg)`; `tabs.TAB_ID_NONE` was missing. Now empty extra arguments and callbacks are accepted and the constant is defined.
- Tested: Xvfb, daily 7cbcfa3: Tampermonkey popup renders (was endless spinner) and its Dashboard opens; Raindrop shows its login; Grammarly popup no longer stuck
- Label: upstreamable

### `fix/ext-manifest-messages`

- Fix: `runtime.getManifest()` returned the raw manifest, so pages showing manifest strings displayed `__MSG_extName__`. Fix: localize the manifest JSON (JSON-escaped) before embedding it. Stacked on `fix/ext-i18n-locale`.
- Tested: Built in daily, Xvfb. Tampermonkey options page loads; no page with a raw `__MSG_` title was available to confirm visually (Violentmonkey not installed).
- Label: upstreamable (after i18n-locale)

### `fix/ext-webrequest-constants`

- Fix: Privacy Badger's `badger` global was never set: its constructor calls `webrequest.startListeners()`, which reads `chrome.webRequest.OnBeforeRequestOptions` (undefined) and threw. Fix: define the `On*Options` enums and `MAX_HANDLER_BEHAVIOR_CHANGED_CALLS_PER_10_MINUTES`.
- Tested: Xvfb: PB background initializes (log), popup renders on alpha.html.
- Label: upstreamable

### `fix/ext-browseraction-methods`

- Fix: `browserAction` had only `onClicked`, so Privacy Badger saw no `setPopup`/`getPopup` and used its Firefox-Android fake popup (blank). Fix: browserAction gets the badge and icon methods of action plus `getPopup` (manifest default) and `setPopup` (rejects). Stacked on the action branches.
- Tested: Xvfb: PB popup shows its UI on a page and on a special page.
- Label: upstreamable (after action branches)

### `fix/ext-commands-api`

- Fix: No `chrome.commands`: 1Password's start-up threw at `commands.onCommand`, so its click handler waited forever (also Enhancer, Raindrop, LocalCDN logs). Fix: `commands.getAll` from the manifest and `onCommand` listeners (shortcuts not bound).
- Tested: Xvfb: 1Password background now starts and a click opens its page. Popup itself still needs `browserAction.setPopup`/`openPopup` and WASM init.
- Label: upstreamable

### `fix/ext-tabs-get-update-remove`

- Fix: Stylus's popup button for an already-open style manager showed "Tabs.update is not implemented" (it focuses the open tab with tabs.update); Privacy Badger and Grammarly hit "Tabs.get is not implemented". Orion had only getCurrent, query, sendMessage, create. Fix: tabs.get, tabs.update (active, pinned; url rejected) and tabs.remove, limited to the runtime's own profile and mode. Stacked on `fix/ext-open-tab`.
- Tested: Xvfb: Stylus popup manager button from an alpha.html tab selects the open Style manager tab, no error toast.
- Label: upstreamable

### `fix/ext-null-optional-members`

- Fix: Stylus's "+" (write style) button did nothing: its background calls `tabs.query({url, currentWindow: null})` and the generated argument matcher rejected null for an optional boolean ("No unambiguous overload"), which Stylus swallowed. Fix: null for an optional, non-nullable dictionary member counts as absent (typeMatches, normalize, project). Stacked on `fix/ext-api-call-matching`.
- Tested: Xvfb: Stylus "+" opens the editor tab (edit.html with url-prefix).
- Label: upstreamable

### `fix/ext-action-set-popup`

- Fix: 1Password has no `default_popup`; it sets its popup with `browserAction.setPopup`, which Orion rejected, and the toolbar button read only the manifest. Fix: native `action`/`browserAction` `setPopup`/`getPopup` with an extension-wide and a per-tab store (like the badge state), `""` = no popup; the toolbar button reads it for the current tab, else the manifest default; popover and web view factory take the popup URL. `openPopup` not done. Stacked on `fix/ext-browseraction-methods`.
- Tested: Xvfb: build OK; Stylus (manifest popup) still opens; 1Password click opens its welcome tab (it sets `""` without the desktop app, as in Firefox). The non-empty popup branch was not exercised (could not force 1Password to set one).
- Label: upstreamable

### `fix/ext-data-collection-permissions`

- Fix: Return YouTube Dislike's popup "Allow" did nothing: `permissions.request({data_collection})` resolved true without asking and `getAll()` never listed the category, because only named permissions and origins were handled. Fix: optional `data_collection_permissions` categories are validated against the manifest, shown in the permission prompt, stored with the grants, reported by getAll/contains, removable and sent in onAdded. Stacked on `feat/ext-permissions-request`.
- Tested: Xvfb, empty profile, RYD from AMO: popup Allow shows the prompt, Allow grants, popup switches to its main view, grant persisted in extension-permissions. Dislike count still missing (separate cause: page CSP blocks the injected menu-fixer.js).
- Label: upstreamable (after feat/ext-permissions-request)

### `fix/ext-tabs-execute-script`

- Fix: Violentmonkey's popup said "cannot run userscripts in this page" on every http page: it checks the tab with `tabs.executeScript({code: "true"})`, which rejected with "Tabs.executeScript is not implemented" (only `scripting.executeScript` existed). Fix: `tabs.executeScript`, `insertCSS` and `removeCSS` (MV2) reuse the scripting code (isolated world, permission check; main frame only, code or file, active tab when no id). Stacked on `feat/ext-scripting`.
- Tested: Xvfb: Violentmonkey popup on http://127.0.0.1:8765/alpha.html now shows the script list and "Find scripts for this site" instead of the failure text (runs/fx5/b1.png). Script injection itself not exercised.
- Label: upstreamable (after feat/ext-scripting)

### `fix/ext-page-script-csp`

- Fix: Return YouTube Dislike showed no dislike count: its content script appends `<script src="moz-extension://.../menu-fixer.js">` to the page and waits for load/error; YouTube's CSP refuses the load and WebKit fires neither event, so init hangs (Firefox exempts web accessible extension scripts; WebKitGTK has no CSP-bypass scheme API). Fix: a shim in the content script world holds back such script elements, the UI process checks web_accessible_resources and runs the file in the page world (not subject to CSP), then the shim fires load/error. Main frame only.
- Tested: Xvfb, fresh profile, RYD from AMO, allow data permission, reload https://www.youtube.com/watch?v=jNQXAC9IVRw: shows 454K dislikes (runs/fx9/b7.png). Stacked on `fix/ext-web-accessible-resources` (is_web_accessible).
- Label: upstreamable (after fix/ext-web-accessible-resources)

### `fix/ext-frame-context`

- Fix: Vimium's `?` help (an extension iframe inside a web page) stayed empty: such a frame had no extension context, and the host cannot address a frame with `web_view_call` or tell which frame posted a message. Fix: a shim in extension frames posts to per-extension secret message handlers and long-polls a reply handler, so replies and events reach the frame. Stacked on `feat/ext-compat-mode`.
- Tested: Xvfb, empty profile, Vimium from AMO: `?` shows the help on http://127.0.0.1:8765/alpha.html, `f` shows hints on links.html (runs/fx10/s2.png, s9.png); uBlock Origin still blocks on ads.html with Orion's lists off (s8.png), on the merge 615a40e.
- Label: upstreamable (after feat/ext-compat-mode)

### `feat/ext-webrequest-blocking`

- Fix: Blocking `webRequest.onBeforeRequest` (cancel, redirectUrl) did not exist, so uBlock Origin blocked nothing and ClearURLs could not strip tracking parameters. The web process extension asks the UI process for a decision over a socket pair (no nested main loop, which stalled the parser on theguardian.com); details carry tabId, originUrl, documentUrl, initiator, thirdParty. uBO also needed two companion branches: `feat/ext-contentscripts-register` (Firefox `contentScripts.register`, plus content-script reconfiguration no longer drops in-flight calls of the background page, which hung uBO's start-up) and `fix/ext-request-idle-callback` (WebKit has no requestIdleCallback; uBO's tab binding threw).
- Tested: Xvfb, fresh profile and after restart: test extension cancels beta.html and strips utm_source; ClearURLs redirects example.com/?utm_source=x&a=1 to ?a=1; uBO (Orion filter lists off) redirects gpt.js and analytics.js to its stubs and cancels the googlesyndication image on ads.html; theguardian.com/uk loads and the uBO popup shows blocked 13 (10%). Requests made in the first 1 to 3 s after launch were not filtered; fixed later by `fix/ext-webrequest-early-requests`.
- Label: upstreamable (after feat/ext-webrequest, feat/ext-register-content-scripts)

### `feat/ext-compat-mode`

- Fix: Compatibility Mode for a website did not turn extensions off (Orion for Mac does). The runtime now tracks websites with the setting on and rebuilds every web view's user scripts when it changes; those sites go on the block list of all content scripts (manifest, registered, API bridge, page script shim) and scripting.executeScript/insertCSS refuse the tab. Applies on next load; toolbar buttons stay.
- Tested: Xvfb, empty profile + Dark Reader: 127.0.0.1/alpha.html dark; Compatibility Mode on + reload: light; example.com still dark; off + reload: dark again.
- Label: upstreamable (stacked on feat/ext-register-content-scripts)

### `fix/ext-webrequest-early-requests`

- Fix: a page opened at launch had 0 of 3 ad requests blocked, because the blocking listener did not exist yet. Tab requests now wait up to 6 s for an extension with a blocking listener.
- Tested: Xvfb, empty profile, uBO: 3 of 3 blocked after a restart (was 0 of 3).
- Label: upstreamable (after feat/ext-webrequest-blocking)

### `fix/ext-webrequest-promise-cap`

- Fix: a blocking listener that returns a pending Promise got only 1 s, so three timeouts disabled the extension for 30 s. After 150 ms the browser sends a "still working" frame and the web process allows 10 s for that request. Commit d4266f1.
- Tested: slow test extension (Promise after 3 s): before 3 timeouts and extension disabled; after 0 timeouts, 11 requests decided, wr.png cancelled. uBO live install and restart unchanged (3 of 3). No unit test for the new frame.
- Label: upstreamable (after feat/ext-webrequest-blocking)

### `feat/ext-fresh-install-hold`

- Fix: uBO does not suspend requests on its first run (it calls `unsuspend` on install), so a first run passed every request. Tab requests are now held 5 s after an extension's first run (install, or no `<file_path>.seen` marker). Commit 8f4b099.
- Tested: 3 fresh-profile first runs: 3 of 3 blocked (was 0 of 3); first page held about 4.1 s. Side effect: existing profiles get one 5 s hold once.
- Label: fork-only (a fixed 5 s guess, since uBO gives no ready signal)

### `fix/ext-sender-frame-id`

- Fix: for a content script in an iframe, `sender.frameId` was always 0 and `sender.url` was the tab URL. A shim adds frame id, parent id and frame URL to each call. Commit 123406a.
- Tested: Xvfb, MV3 and MV2: iframe frameId non-zero (stable per document), url is the frame URL; top frame still 0. CI smoke test checks it too.
- Label: upstreamable (after feat/ext-register-content-scripts)

### `fix/ext-startup-checks`

- Fix: uBO's content script called `requestIdleCallback`, which WebKit lacks. The polyfill now covers content scripts. Commit 9121745.
- Tested: native-call-failed rejections went from 1 to 0 on startup.
- Label: upstreamable

### `test/more-unit-tests`

- Fix: 12 unit cases for string, CSV, URI and number helpers in `util_tests.cpp` (commit b2b3ab1). No product change.
- Tested: `ctest` passes.
- Label: upstreamable

### `ci/coverage`

- Fix: `coverage.yml` builds Debug with `--coverage`, runs `ctest` and `gcovr`, and writes a per-directory table to the run summary. It never fails on low coverage. Commit 5f1d86e.
- Tested: green CI run (10m28s); first numbers 0.8% of `app/src` (796 of 98,453 lines).
- Label: fork-only (runs on our Namespace runner; needs a runner change to send upstream)

### `ci/ext-smoke`

- Fix: `ext-smoke.yml` starts Orion under Xvfb with an empty profile and two small extensions. It checks 3 of 3 ad requests handled, content-script messages from the top frame and an iframe with different frame ids, and no crash. Commit e10489c.
- Tested: green CI run (9m9s) and a local dry run.
- Label: fork-only (runner; depends on the extension branches)

### `ci/ext-smoke-flaky`

- Fix: makes the smoke test steady. The content-script check moves to its own phase, phase 3 starts with a new window so no restored tab competes with the ads page, and manual runs of one branch can run side by side. Merges `fix/launch-url-tab`. Commit ae52e5d.
- Tested: 10 of 10 CI runs passed on attempt 1 (before: 4 of 5 at 8506791 and 2 of 5 at e1d6743).
- Label: fork-only

### `fix/launch-url-tab`

- Fix: a tab created while a window's tabs were read at startup was saved but never shown, so a URL given on the command line sometimes never loaded. The tabs-change observer is now registered before the first read. Commits aaef677, 56891e9, ecc5bcb.
- Tested: smoke test 20 of 20 on 2 pinned CPUs under load; minimal variant 20 of 20. The old code never failed locally; the proof is the log ordering and CI.
- Label: upstreamable

### `test/core-db`

- Fix: 45 db tests plus 8 profiles_db tests (the existing self-tests, now run headless), behind option `ORION_BUILD_CORE_TESTS`. Commit 284068c. No product change.
- Tested: ctest 2 of 2 pass.
- Label: upstreamable

### `test/core-import`

- Fix: `orion_core_import_tests`: bookmark HTML import and export, browser import, filter list metadata, settings, form analyzer, toolbar names. Commit dfac795. No product change.
- Tested: 102 pass, 7 disabled tests reproduced real bugs (now enabled on `fix/core-bookmark-html`).
- Label: upstreamable

### `test/core-webext`

- Fix: `orion_core_webext_tests`: manifests MV2 and MV3, permissions, host patterns, locale, registered content scripts, zip loading. Commit 6cfd3d8. No product change.
- Tested: 87 pass; breaking `all_frames` and MV2 host patterns made 5 tests fail.
- Label: upstreamable

### `test/core-common-sync`

- Fix: `orion_common_logic_tests` and `orion_sync_payload_tests` (53 cases). Commit 3148f14. No product change.
- Tested: ctest 4 of 4 pass, 3 runs.
- Label: upstreamable

### `fix/core-db-bugs`

- Fix: four db bugs, one commit each: `DbTx::try_commit()` did not commit, `is_open()` true after a failed open, `DbStmt` move double finalize, null handle in `in_transaction()`.
- Tested: 45 tests pass, none disabled; ctest 4 of 4.
- Label: upstreamable (after test/core-db)

### `fix/core-bookmark-html`

- Fix: HTML escape and unescape are now inverses (shared `html_entities.h`); line breaks in names survive; lowercase tags and one-line files import; include guards for `form.h` and `form_field.h`. Export now writes `&amp;`, `&quot;` and `&#10;`.
- Tested: 113 tests pass, none disabled. Exported files not yet imported into real Firefox or Chrome.
- Label: upstreamable (after test/core-import)

### `fix/core-common-bugs`

- Fix: `unescape_json_char` state and `\u`, space after an unquoted value in `json_array_to_csv`, `CrossThreadQueue::wait_for_and_pop` callback (a queued libsoup request could be popped and never sent), uuid version and variant bits, `SingleThreadMap::remove()` compile, sync CSV and JSON conversion (ragged rows reported, only real literals unquoted, malformed JSON returns null). Eight commits, tip 0b5bd88.
- Tested: logic tests 45, payload tests 19, ctest 4 of 4. Seeded `generate_uuid_v4(seed)` not changed.
- Label: upstreamable (after test/core-common-sync)

### `fix/core-webext-locale`

- Fix: an exact region locale such as `fr_CA` beats its language file `fr` (ce0fde3). The store download banner no longer stays on "Downloading" when no downloader can be created (8f04f06).
- Tested: 88 webext tests pass. The download fix has no test (needs CoreApi).
- Label: upstreamable (after test/core-webext)

## Extension gaps (2026-12-19)

Fixed, in `daily`:

- Early-request blocking: `fix/ext-webrequest-early-requests`. A page opened at launch had 0 of 3 ad requests blocked; now 3 of 3. Tab requests wait up to 6 s for an extension with a blocking listener.
- First run of uBO: `feat/ext-fresh-install-hold`. uBO does not suspend requests on its first run, so it blocked 0 of 3. Tab requests are now held 5 s after an extension's first run: 3 of 3.
- Slow blocking listeners: `fix/ext-webrequest-promise-cap`. A pending Promise now gets up to 10 s instead of 1 s.
- `sender.frameId` and `sender.url` in iframes: `fix/ext-sender-frame-id`.
- uBlock Origin native-call-failed at startup: `fix/ext-startup-checks`. uBO's content script called `requestIdleCallback`, which WebKit lacks. The polyfill now covers content scripts. Rejections went from 1 to 0.
- Unit tests: `test/more-unit-tests`. 12 new cases in `util_tests.cpp`.

Not reproduced, no change made:

- Content-script registration dropping message handlers in open tabs. Tested on `daily` `3164f50`: MV2 `contentScripts.register`, MV3 `scripting.registerContentScripts`, two extensions with two open tabs, and a reload. Message handlers kept working in every case. Commit `59f0417` (in `daily`) already limits rebuilds to tab views. Not tested: iframes (`all_frames`), MAIN-world scripts, uBO itself. A tab opened before the call does not get the new script until it reloads; Chrome and Firefox do the same.
- ClearURLs rules lost after a very early restart. After a first run of 60 s, 6 s and 3 s, the next start redirected `?utm_source=x&a=1` to `?a=1` every time. After a 1 s first run, a page requested at launch was not redirected, but a later run was. That is the early-request timing above, not lost rules. Not tested: the 30 s save theory.

Still open:

- `tabs.sendMessage` ignores `frameId`, and delivery reaches the main frame only (being fixed on `fix/ext-frame-messaging`).
- `webNavigation.getAllFrames` returns only the main frame (same branch).
- A partial extension download can be reused.
- The frame id is per document, so it changes when an iframe navigates (Chrome keeps it).
- Without a "ready" signal from an extension, requests before its filters load are not held beyond the 5 s first-run hold.

Reports: `runs/cs2`, `runs/sc1`, `runs/eb1`, `runs/ut1`, `runs/edgeA`, `runs/edgeB`, `runs/fr1`, `runs/pc1`, `runs/fh1`, `runs/fid1`.

## Upstream PR plan

Nothing here is sent yet. The order comes from the testing Discussion (#14). It asks the maintainer first, because the contributing guide wants a talk before larger changes.

| # | PR | Size |
|---|---|---|
| 1 | Test targets and CMake wiring (tests only) | tests |
| 2 | `fix(db)` | about 120 lines |
| 3 | `fix(bookmarks)` | about 250 lines |
| 4 | `fix(common)`: JSON to CSV | about 60 lines |
| 5 | `fix(common)`: queue, uuid, map | about 70 lines |
| 6 | `fix(sync)`: payload conversion | about 50 lines |
| 7 | `fix(webextensions)`: locale order | about 35 lines |
| 8 | `fix(tabs)`: tabs created at startup | small |
| 9 | CI: coverage, then the extension smoke test | workflows |

The libsoup queue fix in PR 5 could go alone. The smoke test depends on the extension work from Discussion #13. Printing (PR #12) is already open.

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
- Typed-URL downloads first ask "Do you want to allow downloads on `<site>`?".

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

## Fixes from the VM tests (2026-12-20)

All four were tested on the Ubuntu 26.04 VM with the CI binary of the branch.

### fix/combined-camera-mic-prompt (PR #3, merged into daily)
- Bug: a combined camera and mic request used only the camera prompt and setting. Camera Always with mic Never still gave a live mic track.
- Fix: one combined prompt. A stored Never on either kind denies the whole request. Both Always allows with no prompt. Anything else shows one prompt. An unreadable setting counts as Ask. Always Allow and Never store both settings. Decision logic is in `core/user_media_decision.h`, with unit tests.
- Tested: VM, 6 of 6 cases (both unset, camera Always and mic Never, camera Never and mic Always, both Always, Always Allow then restart, single-kind requests).
- Not done: a camera and mic in-use indicator. The Websites settings page was not checked.

### fix/wayland-cold-start-url (PR #6, merged into daily)
- Bug: `oriongtk <url>` on headless Wayland leaves every tab blank. `insert_page` waits for `notify::is-active`, and a seat without a keyboard never activates the window.
- Fix: a web view that no window shows yet is attached even when the window is inactive. Activating another window still moves shared tabs there.
- Tested: VM, weston and sway at 60 Hz: the page loads, daily stays blank. X11 unchanged.
- Separate WebKit bug: a 0 Hz headless output crashes WebKitGTK 2.52.6 with SIGFPE. Not Orion's.

### fix/addressbar-icon-overlap (PR #4, merged into daily through PR #7)
- Bug: the zoom label, error badge and RSS icon were drawn over the URL text.
- Fix: the entry gets padding equal to the measured width of the visible buttons on each side. Hover-only buttons are not counted. The math is in `core/address_bar_layout.h`, with unit tests.
- Tested: VM, BBC and Hacker News at 125% zoom, focused and unfocused. The error badge and RSS icon were not on screen in the runs.

### fix/pdf-tab-title (PR #5, merged into daily through PR #7)
- Bug: PDF tabs had no title in the tab row, window title or History, and the PDF was recorded twice.
- Fix: the file name is the fallback title (pdf.js gives none). The second load-finished for the same PDF adds no History entry. Logic is in `core/document_title.h`, with unit tests.
- Tested: VM, `dummy.pdf` shows as tab and window title with one History entry.

### Second round (2026-12-20)

Tested on the VM with the CI binary of each branch. #8, #9 and #11 are merged into `daily` (CI green on `9bb0d3e`). #10 is open.

#### fix/addressbar-focus-after-enter (PR #8, merged)
- Bug: after Enter in the address bar the focus stayed there, so Page Down and zoom keys did nothing until a click.
- Fix: after Enter on a typed URL, a search or a picked suggestion, the page gets keyboard focus. The Start Page, `about:blank` and empty input keep the address bar focus. Load errors still focus the page.
- Tested: VM, Page Down scrolls on the branch and did nothing on daily. The Start Page and blank exceptions were checked by reading the code only.

#### fix/devtools-history-shortcuts (PR #9, merged)
- F12 already opened the Web Inspector. The earlier "no effect" came from xdotool, which sends F-keys with Alt held on this virtual display.
- Fix: Ctrl+H opens History (Ctrl+Y stays). It was bound to Hide Orion, which now has no shortcut but stays in the main menu. Needs a check on a real desktop.
- Shortcuts are fixed in `app/src/accel/accel.cpp`. Users cannot change them.

#### fix/downloads-prompt-and-panel (PR #11, merged)
- Bug: the per-site "Allow downloads on <site>?" prompt came back on the same site, and one second try saved no file.
- Fix: Allow now saves the site's Downloads setting, and the pending download continues before the setting is written. The Downloads panel falls back to the URL tail, then the host, then "Download" for an empty file name (`download_display_name.h`, tests in `download_display_name_tests.cpp`).
- Tested: VM, the second download showed no prompt and saved `1Mb(2).dat` (1,048,576 bytes). The panel label is covered by unit tests only, because no cancelled entry appeared.
- Not fixed: a URL sent to a running instance opens a blank popup titled "(null)" that carries the prompt. The exact cause of the missing Save dialog on that popup was not found.

#### feat/capture-indicator (PR #10, open)
- Camera and mic icons show in the address bar while a page captures, and the URL shrinks to make room. A click mutes the capture (mic level 0.0000, camera frozen). Four unit tests.
- Bug left: the camera icon stays after capture stops, even after a reload. WebKit keeps the camera state at active or muted. This may come from the fake system-memory camera. A real webcam would settle it.
- The tab-bar icon was not seen, because the VM uses vertical tabs.

### Not fixed (found on the VM)
- The blank popup titled "(null)" for a URL sent to a running instance (see PR #11).
- The camera indicator sticking after capture stops (PR #10 open).
- A second Orion in one D-Bus session exits at once. This is the single-instance rule, by design. Tests use `dbus-run-session`.
