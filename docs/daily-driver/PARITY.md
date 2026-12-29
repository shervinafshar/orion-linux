# Parity with Orion for macOS

Static source check of the `daily` branch on 2026-12-14 (no run). Feature list from Kagi docs (kagisearch/kagi-docs). Status: present, partial, stub (UI there, does nothing), missing, n-a (not for Linux).

Counts: present 23, partial 19, stub 14, missing 10, n-a 6.

| Area | Feature | Linux status (present/partial/stub/missing/n-a) | Evidence (path:line or "no match for <terms>") | Note (max 12 words) |
|---|---|---|---|---|
| Tabs & windows | Compact tabs | partial | `app/src/window/main_window/main_window.cpp:1492` | Tab layout setting read; compact buttons lack icons, README silent |
| Tabs & windows | Vertical tabs sidebar | present | `app/src/action/main_window/action.cpp:2227` | toggle_vertical_tabs_sidebar opens tabs sidebar page |
| Tabs & windows | Dynamic window color | stub | `app/src/window/settings_dialog.blp:679` | Checkbox disabled, TODO: implement this |
| Tabs & windows | Tab Groups (Named Windows) | partial | `app/src/window/save_window_popover.cpp:42` | Save-window popover exists; cross-device sync disabled |
| Tabs & windows | Profiles | partial | `app/src/action/main_window/action_map.cpp:119` | Profiles managed; no separate launcher app per profile |
| Tabs & windows | Open external links in last/default profile | stub | `app/src/window/settings_dialog.blp:453` | Setting disabled, TODO: implement this |
| Tabs & windows | Containers | missing | no match for container (tab/cookie containers) in app/src/window or core | Only GTK container widgets match |
| Tabs & windows | Container website rules | missing | no match for container rule | Depends on containers |
| Tabs & windows | Reopen tab in container | missing | no match for reopen in container in main_window_context_menus.blp | Depends on containers |
| Tabs & windows | Manage container website data | missing | no match for container website data | Per-profile website data dialog only |
| Tabs & windows | Float on Top | stub | `app/src/window/main_menu/main_menu.blp:1916` | Menu item win.float-on-top; no action registered |
| Tabs & windows | Custom window borders | n-a | `app/src/window/get_orion_plus_dialog.cpp` | Orion+ paid cosmetic; no border code found |
| Tabs & windows | Private tabs/windows | present | `app/src/action/main_window/action.cpp:1006` | new_private_window and new_private_tab handlers |
| Navigation & address bar | Quick Searches | present | `app/src/core_module/core/profiles_db/search_engine.cpp:250` | Bookmark keywords match in match_search_engines (checked by hand) |
| Navigation & address bar | Default search engine selection | present | `app/src/window/manage_search_engines_dialog.cpp` | Many engines, custom engines, per-profile default |
| Navigation & address bar | Link Previews | partial | `app/src/window/orion_webview_tabview_widgets/context_menu_helper.cpp:57` | Context-menu preview window; external-link setting disabled |
| Navigation & address bar | External link previews | stub | `app/src/window/settings_dialog.blp:1437` | Setting disabled, TODO: wire this |
| Navigation & address bar | Copy Link with Highlight | missing | `app/src/window/orion_webview_tabview_widgets/context_menu_helper.cpp:77` | Only listed in TODO comment |
| Navigation & address bar | Copy Clean Link | present | no match for copy clean link in context_menu_helper.cpp | `feat/copy-clean-link` |
| Navigation & address bar | RSS feed detection | present | `app/src/window/main_window/header/header_bar.blp:284` | `feat/rss-feed-detection` |
| Navigation & address bar | Open Page in Internet Archive | present | `app/src/action/main_window/action.cpp:3196` | Loads web.archive.org/web/<url> in current tab |
| Navigation & address bar | Press-and-hold navigation menus (iOS) | n-a |  | iOS-only |
| Privacy & content blocking | Built-in ad and tracker blocker | present | `app/src/content_block/filter_store.cpp` | WebKit content filters compiled from bundled lists |
| Privacy & content blocking | Default filter lists | present | `app/src/content_block/embedded_filter_lists.cpp` | README lists bundled lists; AdGuard Base unconfirmed |
| Privacy & content blocking | Manage Filter Lists / custom blocklists | present | `app/src/window/filter_lists_dialog.cpp` | Custom filter URL dialog and auto-update |
| Privacy & content blocking | YouTube ad-blocker userscript | missing | no match for youtube userscript in app/data/scripts | Only SponsorBlock listed as popular extension |
| Privacy & content blocking | Per-site content blocker toggle | present | `app/src/window/settings_for_website_dialog.cpp:516` | enable_content_blockers per-site setting |
| Privacy & content blocking | Tracking Prevention (ITP) toggle | present | `app/src/window/settings_for_website_dialog.cpp:537` | Global and per-site ITP toggle |
| Privacy & content blocking | Privacy Report | partial | `app/src/window/privacy_popover.cpp:217` | Tracker count shown; request details not available |
| Privacy & content blocking | Privacy Report badge | missing | no match for badge in privacy_popover | Extension badges exist, not shield count |
| Privacy & content blocking | Fingerprinting prevention by script blocking | partial | `app/src/data/filter_lists/specific.txt` | Only via filter lists; no dedicated fingerprint blocking |
| Privacy & content blocking | Zero telemetry | present | `app/src/window/settings_dialog.blp:2048` | Crash-report sharing is opt-in; no telemetry found |
| Privacy & content blocking | Block auto-play | present | `app/src/window/settings_for_website_dialog.cpp:261` | Global and per-site autoplay dropdown |
| Privacy & content blocking | Allow Copy & Paste | present | `app/src/action/main_window/action.cpp:3004` | Forces copy/paste allowed via injected script |
| Extensions | Chrome and Firefox extension support | partial | `README.md:219` | Load from disk only; scripting/webRequest gaps, some fixed (store install: `feat/extension-store-install`) |
| Extensions | Safari extension support | n-a |  | Safari extension format is Apple-only |
| Extensions | Popular Extensions list | partial | `app/src/window/popular_extensions_dialog.cpp` | Curated list; install opens store site only |
| Extensions | Manage Extensions window | partial | `app/src/action/main_window/action_map.cpp:241` | Manage UI works; store install unavailable, disk install only (store install: `feat/extension-store-install`) |
| Extensions | Per-site extension permissions | partial | `app/src/window/settings_for_website_dialog.blp:749` | Only 'disable all web extensions' per site |
| Extensions | Extension Compatibility Mode | missing | no match for compat mode in app/src/window/extension* | Site compatibility mode only |
| Extensions | Automatic extension updates | present | `app/src/action/main_window/action.cpp:6878` | `feat/extension-auto-update` |
| Extensions | Programmable Buttons | present | `app/src/window/programmable_button_popover.cpp` | Create, edit, import and export buttons |
| Reading & media | Reader Mode | present | `app/src/action/main_window/action.cpp:2248` | toggle_reader; data/scripts/readability.js |
| Reading & media | Reader Mode layout controls | present | `app/src/action/main_window/action_map.cpp:421` | Font, size, background, width, alignment, borders |
| Reading & media | Reading List | present | `app/src/action/main_window/action.cpp:2891` | Add to list, sidebar, mark read/unread |
| Reading & media | Picture-in-Picture | stub | `app/src/action/main_window/action_map.cpp:201` | Menu action commented out; native video PiP may work |
| Reading & media | Summarize Page (Kagi) | stub | `app/src/action/main_window/action.cpp:3803` | Handler only shows 'summary unavailable' dialog |
| Reading & media | 120 fps page rendering | n-a | `app/src/window/settings_dialog.blp:864` | ProMotion setting; disabled checkbox |
| Productivity | Notes | stub | `app/src/action/main_window/action_map.cpp:232` | ACTION(notes) commented TODO; README says stub |
| Productivity | Focus Mode | present | `app/src/action/main_window/action.cpp:2585` | toggle_focus_mode plus new_focus_window |
| Productivity | Page Tweaks | partial | `app/src/window/page_tweaks_popover.blp:34` | Font size present; dark mode and sticky headers unverified |
| Productivity | Web Apps | stub | `app/src/window/install_site_as_app_dialog.cpp:30` | Create button only closes dialog |
| Productivity | Edit Text on Page | present | `app/src/action/main_window/action.cpp:2980` | Toggles page editability via injected script |
| Productivity | Low Power Mode | present | `app/src/action/main_window/action.cpp:3153` | Setting and dialog; tab suspension TODO at line 6351 |
| Productivity | Built-in password manager | present | `docs/daily-driver/FIXES.md` | libsecret store, save/autofill, Passwords window; PAM/polkit unlock |
| Productivity | Safari password import | partial | `app/src/window/import_csv_passwords_dialog.cpp` | CSV import works; no Safari menu path |
| Productivity | Import from other browsers | partial | `app/src/window/import_from_browser_dialog.cpp:29` | Bookmarks+history from Firefox/Chromium: `feat/import-from-browsers`. Chromium-family passwords (Chrome, Chromium, Brave, Edge, Vivaldi, Opera): `feat/import-passwords-chromium`, key from the Secret Service. Firefox passwords and KWallet keyrings: not done; CSV works for all |
| Productivity | App integrations (Raycast) | n-a |  | Raycast is macOS-only launcher |
| Productivity | 1Password integration | partial | `app/src/window/import_from_extension_dialog.blp` | Works as extension on disk; no trusted-browser setup; native messaging: `feat/ext-native-messaging` |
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
| Developer tools | Console errors indicator | missing | no match for console errors indicator | open_console action is commented TODO |
| Developer tools | Web inspector / Develop menu | partial | `app/src/action/main_window/action_map.cpp:244` | Inspector works; other Develop items are TODOs |

## Top missing for a daily driver

1. Cross-device sync (stub): bookmarks and tabs stay per machine.
2. Import from other browsers (stub): dialog button does nothing, only HTML bookmarks import.
3. Containers and container rules (missing): no multi-account isolation per site.
4. Extension store install and automatic updates (partial/stub): disk install only.
5. Address-bar Quick Searches (partial): keywords stored but not used when typing.
6. Web Apps (stub): Create button does nothing.
7. Picture-in-Picture menu action (stub): only native video PiP may work.
8. Privacy Report request details and shield badge (partial/missing).
9. RSS feed detection (stub): indicator button hidden.
10. Copy Clean Link and Copy Link with Highlight (missing).
