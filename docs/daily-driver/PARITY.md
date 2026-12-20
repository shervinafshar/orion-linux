# Parity with Orion for macOS

Static source check of the `daily` branch, first run 2026-12-14 and refreshed 2026-12-17 from the merged branches (no run). Feature list from Kagi docs (kagisearch/kagi-docs). Status: present, partial, stub (UI there, does nothing), missing, n-a (not for Linux).

Counts: present 45, partial 15, stub 6, missing 0, n-a 6.

| Area | Feature | Linux status (present/partial/stub/missing/n-a) | Evidence (path:line or "no match for <terms>") | Note (max 12 words) |
|---|---|---|---|---|
| Tabs & windows | Compact tabs | partial | `app/src/window/main_window/main_window.cpp:1492` | Tab layout setting read; compact buttons lack icons, README silent |
| Tabs & windows | Vertical tabs sidebar | present | `app/src/action/main_window/action.cpp:2227` | toggle_vertical_tabs_sidebar opens tabs sidebar page |
| Tabs & windows | Dynamic window color | present | `feat/dynamic-window-color` | Header takes page theme-color in compact and vertical layouts |
| Tabs & windows | Tab Groups (Named Windows) | present | `feat/tab-groups` | Shortcut on a group opens it; sync deferred |
| Tabs & windows | Profiles | partial | `app/src/action/main_window/action_map.cpp:119` | Profiles managed; no separate launcher app per profile |
| Tabs & windows | Open external links in last/default profile | present | `fix/external-links-profile` | Last active or default profile |
| Tabs & windows | Containers | present | `feat/containers-core` | Own cookie and storage jar per container |
| Tabs & windows | Container website rules | present | `feat/container-rules` | Site always opens in its container |
| Tabs & windows | Reopen tab in container | present | `feat/containers-ui` | Tab menu Reopen in Container |
| Tabs & windows | Manage container website data | present | `feat/container-data` | Container picker in Manage Website Data |
| Tabs & windows | Float on Top | stub | `app/src/window/main_menu/main_menu.blp:1916` | Menu item win.float-on-top; no action registered |
| Tabs & windows | Custom window borders | n-a | `app/src/window/get_orion_plus_dialog.cpp` | Orion+ paid cosmetic; no border code found |
| Tabs & windows | Private tabs/windows | present | `app/src/action/main_window/action.cpp:1006` | new_private_window and new_private_tab handlers |
| Navigation & address bar | Quick Searches | present | `app/src/core_module/core/profiles_db/search_engine.cpp:250` | Bookmark keywords match in match_search_engines (checked by hand) |
| Navigation & address bar | Default search engine selection | present | `app/src/window/manage_search_engines_dialog.cpp` | Many engines, custom engines, per-profile default |
| Navigation & address bar | Link Previews | partial | `app/src/window/orion_webview_tabview_widgets/context_menu_helper.cpp:57` | Context-menu preview window; external-link setting disabled |
| Navigation & address bar | External link previews | present | `feat/external-link-previews` | Preview Window for one external link |
| Navigation & address bar | Copy Link with Highlight | present | `feat/copy-link-highlight` | Copies URL#:~:text= fragment |
| Navigation & address bar | Copy Clean Link | present | no match for copy clean link in context_menu_helper.cpp | `feat/copy-clean-link` |
| Navigation & address bar | RSS feed detection | present | `app/src/window/main_window/header/header_bar.blp:284` | `feat/rss-feed-detection` |
| Navigation & address bar | Open Page in Internet Archive | present | `app/src/action/main_window/action.cpp:3196` | Loads web.archive.org/web/<url> in current tab |
| Navigation & address bar | Press-and-hold navigation menus (iOS) | n-a |  | iOS-only |
| Privacy & content blocking | Built-in ad and tracker blocker | present | `app/src/content_block/filter_store.cpp` | WebKit content filters compiled from bundled lists |
| Privacy & content blocking | Default filter lists | present | `app/src/content_block/embedded_filter_lists.cpp` | README lists bundled lists; AdGuard Base unconfirmed |
| Privacy & content blocking | Manage Filter Lists / custom blocklists | present | `app/src/window/filter_lists_dialog.cpp` | Custom filter URL dialog and auto-update |
| Privacy & content blocking | YouTube ad-blocker userscript | present | `feat/youtube-adblock` | Setting in Privacy, default on |
| Privacy & content blocking | Per-site content blocker toggle | present | `app/src/window/settings_for_website_dialog.cpp:516` | enable_content_blockers per-site setting |
| Privacy & content blocking | Tracking Prevention (ITP) toggle | present | `app/src/window/settings_for_website_dialog.cpp:537` | Global and per-site ITP toggle |
| Privacy & content blocking | Privacy Report | partial | `app/src/window/privacy_popover.cpp:217` | Tracker count shown; request details not available |
| Privacy & content blocking | Privacy Report badge | present | `feat/privacy-badge` | Tracker count on the shield |
| Privacy & content blocking | Fingerprinting prevention by script blocking | partial | `app/src/data/filter_lists/specific.txt` | Only via filter lists; no dedicated fingerprint blocking |
| Privacy & content blocking | Zero telemetry | present | `app/src/window/settings_dialog.blp:2048` | Crash-report sharing is opt-in; no telemetry found |
| Privacy & content blocking | Block auto-play | present | `app/src/window/settings_for_website_dialog.cpp:261` | Global and per-site autoplay dropdown |
| Privacy & content blocking | Allow Copy & Paste | present | `app/src/action/main_window/action.cpp:3004` | Forces copy/paste allowed via injected script |
| Extensions | Chrome and Firefox extension support | partial | `README.md:219` | About 14 real extensions work; blocking covers launch and first-run requests |
| Extensions | Safari extension support | n-a |  | Safari extension format is Apple-only |
| Extensions | Popular Extensions list | partial | `app/src/window/popular_extensions_dialog.cpp` | Curated list; install opens store site only |
| Extensions | Manage Extensions window | present | `feat/extension-store-install` | Store install from Chrome Web Store and AMO |
| Extensions | Per-site extension permissions | present | `feat/ext-compat-mode` | Compatibility Mode turns extensions off per site |
| Extensions | Extension Compatibility Mode | present | `feat/ext-compat-mode` | Turns extensions off per site, like Mac |
| Extensions | Automatic extension updates | present | `app/src/action/main_window/action.cpp:6878` | `feat/extension-auto-update` |
| Extensions | Programmable Buttons | present | `app/src/window/programmable_button_popover.cpp` | Create, edit, import and export buttons |
| Reading & media | Reader Mode | present | `app/src/action/main_window/action.cpp:2248` | toggle_reader; data/scripts/readability.js |
| Reading & media | Reader Mode layout controls | present | `app/src/action/main_window/action_map.cpp:421` | Font, size, background, width, alignment, borders |
| Reading & media | Reading List | present | `app/src/action/main_window/action.cpp:2891` | Add to list, sidebar, mark read/unread |
| Reading & media | Picture-in-Picture | stub | `app/src/action/main_window/action_map.cpp:201` | Menu action commented out; native video PiP may work |
| Reading & media | Summarize Page (Kagi) | stub | `app/src/action/main_window/action.cpp:3803` | Handler only shows 'summary unavailable' dialog |
| Reading & media | 120 fps page rendering | n-a | `app/src/window/settings_dialog.blp:864` | ProMotion setting; disabled checkbox |
| Productivity | Notes | present | `feat/notes` | orion://notes; no Markdown preview or history |
| Productivity | Focus Mode | present | `app/src/action/main_window/action.cpp:2585` | toggle_focus_mode plus new_focus_window |
| Productivity | Page Tweaks | partial | `app/src/window/page_tweaks_popover.blp:34` | Font size present; dark mode and sticky headers unverified |
| Productivity | Web Apps | present | `feat/web-apps` | Writes launcher; app windows share Orion's taskbar icon |
| Productivity | Edit Text on Page | present | `app/src/action/main_window/action.cpp:2980` | Toggles page editability via injected script |
| Productivity | Low Power Mode | present | `app/src/action/main_window/action.cpp:3153` | Setting and dialog; tab suspension TODO at line 6351 |
| Productivity | Built-in password manager | present | `docs/daily-driver/FIXES.md` | libsecret store, save/autofill, Passwords window; PAM/polkit unlock |
| Productivity | Safari password import | partial | `app/src/window/import_csv_passwords_dialog.cpp` | CSV import works; no Safari menu path |
| Productivity | Import from other browsers | present | `feat/import-from-browsers` | Bookmarks and history; passwords via CSV |
| Productivity | App integrations (Raycast) | n-a |  | Raycast is macOS-only launcher |
| Productivity | 1Password integration | partial | `fix/ext-action-set-popup` | No Orion bug left; signed-in test needs Shervin's machine |
| Sync & accounts | Cross-device sync | stub | `app/src/window/settings_dialog.blp:1646` | Checkbox disabled until sync implemented; README confirms |
| Sync & accounts | Password sync via Orion keychain | n-a | `app/src/window/settings_dialog.blp:1765` | Apple keychain; iCloud sync row hidden on Linux |
| Sync & accounts | Kagi integration | partial | `app/src/window/log_in_to_kagi_dialog.cpp` | Kagi engine and login dialog; summarizer unavailable |
| Sync & accounts | Orion+ subscription | stub | `app/src/window/get_orion_plus_dialog.cpp` | Dialog present; no entitlement-gated features |
| Settings | Per-website settings | present | `app/src/window/settings_for_website_dialog.blp` | Zoom, UA, JS, cookies, autoplay, ITP, blockers |
| Settings | Per-site permissions | partial | `app/src/window/settings_for_website_dialog.blp:486` | Camera etc. dropdowns; README: persistent grants unfinished |
| Settings | Per-site user agent | present | `app/src/window/settings_for_website_dialog.cpp:16` | user_agent per-site dropdown |
| Settings | App icon selection | stub | `app/src/window/settings_dialog.blp:905` | Icon buttons have TODO: get icons |
| Settings | Appearance settings | partial | `app/src/window/settings_dialog.blp:864` | Themes work; site color and fps options disabled |
| Settings | Customizable toolbar | present | `app/src/window/customize_toolbar_dialog.cpp` | Customize dialog and reset_toolbar action |
| Settings | Custom keyboard shortcuts | partial | `app/src/window/extensions_keyboard_shortcuts_dialog.cpp` | About 99 fixed accels; no menu-command rebinding found |
| Developer tools | Console errors indicator | present | `feat/console-errors-indicator` | Error count in address bar opens inspector |
| Developer tools | Web inspector / Develop menu | partial | `app/src/action/main_window/action_map.cpp:244` | Inspector works; other Develop items are TODOs |

## What is left (2026-12-17)

Not possible on Linux: Picture-in-Picture and Float on Top (WebKitGTK and Wayland), Summarize Page (needs a Kagi login), Orion+ (paid).

Deferred: cross-device sync.

Needs Shervin's machine: a real Wayland desktop (GPU and focus), a real webcam, Bitwarden and 1Password logins and autofill, video and audio playback, dogfooding. The VM tests of 2026-12-19/20 are in "VM tests" in [PLAN.md](PLAN.md). Known platform gaps: no WebRTC in Ubuntu's WebKitGTK, v4l2 cameras give no frames (WebKit bug), no camera or mic indicator.

Open extension gaps: see "Extension gaps" in [FIXES.md](FIXES.md).

Small stubs left: app icon selection.
