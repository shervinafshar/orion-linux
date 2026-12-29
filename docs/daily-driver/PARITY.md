# Parity with Orion for macOS

Static source check of the `daily` branch (origin/daily at commit 1325e15), no run. Feature list from Kagi docs (kagisearch/kagi-docs). Status: present, partial, stub (UI there, does nothing), missing, n-a (not for Linux).

Checked: 2026-12-28 (previous check: 2026-12-14).

Counts: present 45, partial 16, stub 5, missing 0, n-a 6.

| Area | Feature | Linux status (present/partial/stub/missing/n-a) | Evidence (path:line or "no match for <terms>") | Note (max 12 words) |
|---|---|---|---|---|
| Tabs & windows | Compact tabs | partial | `app/src/window/main_window/main_window.cpp:1871` | Layout switch works; compact button icons not re-verified |
| Tabs & windows | Vertical tabs sidebar | present | `app/src/action/main_window/action_edit_view.cpp:386` | toggle_vertical_tabs_sidebar opens tabs sidebar page |
| Tabs & windows | Dynamic window color | present | `app/src/util/website_color.cpp:104` | Toolbar takes page theme-color; compact and vertical layouts only |
| Tabs & windows | Tab Groups (Named Windows) | partial | `app/src/window/save_window_popover.cpp:36` | Save-window popover exists; cross-device sync disabled |
| Tabs & windows | Profiles | partial | `app/src/action/main_window/action_map.cpp:119` | Profiles managed; no separate launcher app per profile |
| Tabs & windows | Open external links in last/default profile | present | `app/src/app.cpp:1750` | Setting read when opening links from other apps |
| Tabs & windows | Containers | present | `app/src/action/main_window/action_new_close_open.cpp:122` | Manage Containers dialog; per-container cookie jars and colors |
| Tabs & windows | Container website rules | present | `app/src/action/main_window/action_new_close_open.cpp:105` | toggle_site_container_rule; navigation applies rules |
| Tabs & windows | Reopen tab in container | present | `app/src/util/tab_context_menu.cpp:295` | Tab menu action reopens page in another container |
| Tabs & windows | Manage container website data | present | `app/src/window/manage_website_data_dialog.cpp:287` | Website data dialog has a container picker |
| Tabs & windows | Float on Top | partial | `app/src/action/main_window/action_windows.cpp` (`float_on_top`), `app/src/util/float_on_top.cpp` | Works on X11 (`_NET_WM_STATE_ABOVE`). Wayland has no client API: shows a message, item greyed out |
| Tabs & windows | Custom window borders | n-a | `app/src/window/get_orion_plus_dialog.cpp` | Orion+ paid cosmetic; no border code found |
| Tabs & windows | Private tabs/windows | present | `app/src/action/main_window/action_new_close_open.cpp:143` | new_private_window and new_private_tab handlers |
| Navigation & address bar | Quick Searches | present | `app/src/window/orion_webview_tabview_widgets/orion_address_entry.cpp:304` | Address entry calls match_search_engines for keywords |
| Navigation & address bar | Search engine suggestions | present | `app/src/window/orion_webview_tabview_widgets/orion_address_entry.cpp` | Built-in engines only (not custom ones yet); typed text goes to the default engine after a 150 ms pause; off in private windows; setting `autocomplete_search_engines` turns it off. Not run against a display yet |
| Navigation & address bar | Default search engine selection | present | `app/src/window/manage_search_engines_dialog.cpp` | Many engines, custom engines, per-profile default |
| Navigation & address bar | Link Previews | present | `app/src/window/orion_webview_tabview_widgets/context_menu_helper.cpp:58` | Context-menu Open Link in Preview Window |
| Navigation & address bar | External link previews | present | `app/src/app.cpp:1715` | Setting open_external_links_in_preview opens Link Preview |
| Navigation & address bar | Copy Link with Highlight | present | `app/src/action/main_window/action_open_uri.cpp:175` | Copies page URL with a text fragment |
| Navigation & address bar | Copy Clean Link | present | `app/src/window/orion_webview_tabview_widgets/context_menu_helper.cpp:68` | Link context menu copies the cleaned URL |
| Navigation & address bar | RSS feed detection | present | `app/src/window/main_window/header/header_bar.blp:313` | Button shown by main_window_update_rss_feeds_button |
| Navigation & address bar | Open Page in Internet Archive | present | `app/src/action/main_window/action_page_tools.cpp:386` | Loads web.archive.org/web/<url> in current tab |
| Navigation & address bar | Press-and-hold navigation menus (iOS) | n-a |  | iOS-only |
| Privacy & content blocking | Built-in ad and tracker blocker | present | `app/src/content_block/filter_store.cpp` | WebKit content filters compiled from bundled lists |
| Privacy & content blocking | Default filter lists | present | `app/src/content_block/embedded_filter_lists.cpp` | README lists EasyList, EasyPrivacy, AdGuard rules and more |
| Privacy & content blocking | Manage Filter Lists / custom blocklists | present | `app/src/window/filter_lists_dialog.cpp` | Custom filter URL dialog and auto-update |
| Privacy & content blocking | YouTube ad-blocker userscript | present | `app/src/util/youtube_adblock.cpp:113` | Script injected on YouTube; Settings > Privacy toggle |
| Privacy & content blocking | Per-site content blocker toggle | present | `app/src/window/settings_for_website_dialog.cpp:516` | enable_content_blockers per-site setting |
| Privacy & content blocking | Tracking Prevention (ITP) toggle | present | `app/src/window/settings_for_website_dialog.cpp:537` | Global and per-site ITP toggle |
| Privacy & content blocking | Privacy Report | partial | `app/src/window/privacy_popover.cpp:217` | Tracker count shown; request details not available |
| Privacy & content blocking | Privacy Report badge | present | `app/src/util/privacy_badge.cpp:138` | Tracker count badge on the toolbar privacy shield |
| Privacy & content blocking | Fingerprinting prevention by script blocking | partial | `app/data/filter_lists/specific.txt` | Only via filter lists; no dedicated fingerprint blocking |
| Privacy & content blocking | Zero telemetry | present | `app/src/core_module/core/settings.h:120` | Crash reports only after asking for approval |
| Privacy & content blocking | Block auto-play | present | `app/src/window/settings_for_website_dialog.cpp:261` | Global and per-site autoplay dropdown |
| Privacy & content blocking | Allow Copy & Paste | present | `app/src/action/main_window/action_page_tools.cpp:175` | Forces copy/paste allowed via injected script |
| Extensions | Chrome and Firefox extension support | partial | `app/src/window/main_window/main_window.cpp:4175` | Store install, updates, native messaging; API gaps remain |
| Extensions | Safari extension support | n-a |  | Safari extension format is Apple-only |
| Extensions | Popular Extensions list | present | `app/src/window/popular_extensions_dialog.cpp:31` | Curated list; installs in app via fetch_extension |
| Extensions | Manage Extensions window | present | `app/src/action/main_window/action_page_tools.cpp:374` | Manage UI; store install; per-extension update opt-out |
| Extensions | Per-site extension permissions | partial | `app/src/window/settings_for_website_dialog.blp:752` | Only 'disable all web extensions' per site |
| Extensions | Extension Compatibility Mode | present | `app/src/core_module/core/webextensions/runtime.cpp:1163` | Content scripts blocked on Compatibility Mode sites |
| Extensions | Automatic extension updates | present | `app/src/util/extension_updater.cpp:306` | Store-installed extensions checked at startup, then daily |
| Extensions | Programmable Buttons | present | `app/src/window/programmable_button_popover.cpp` | Create, edit, import and export buttons |
| Reading & media | Reader Mode | present | `app/src/action/main_window/action_edit_view.cpp:407` | toggle_reader; data/scripts/readability.js |
| Reading & media | Reader Mode layout controls | present | `app/src/action/main_window/action_map.cpp:430` | Font, size, background, width, alignment, borders |
| Reading & media | Reading List | present | `app/src/action/main_window/action_reader_navigation.cpp:448` | Add to list, sidebar, mark read/unread |
| Reading & media | Picture-in-Picture | partial | `app/src/action/main_window/action_reader_navigation.cpp:211` | Action registered; picks the playing/largest `<video>` and calls `requestPictureInPicture()`. WebKitGTK has no PiP API (not verified in a running session; the handler detects the API at run time), so it shows an "unsupported" message |
| Reading & media | Summarize Page (Kagi) | stub | `app/src/action/main_window/action_tab_groups_toolbar.cpp:455` | Handler only shows 'summary unavailable' dialog |
| Reading & media | 120 fps page rendering | n-a | `app/src/window/settings_dialog.blp:862` | ProMotion setting; disabled checkbox |
| Productivity | Notes | present | `app/src/window/notes_view.cpp:424` | orion://notes page in a tab; local only |
| Productivity | Focus Mode | present | `app/src/action/main_window/action_reader_navigation.cpp:142` | toggle_focus_mode plus new_focus_window |
| Productivity | Page Tweaks | present | `app/src/window/page_tweaks_popover.cpp:35` | Font size, theme, font, sticky headers, erase elements |
| Productivity | Web Apps | present | `app/src/window/install_site_as_app_dialog.cpp:121` | Create writes .desktop launcher; --web-app opens it |
| Productivity | Edit Text on Page | present | `app/src/action/main_window/action_page_tools.cpp:151` | Toggles page editability via injected script |
| Productivity | Low Power Mode | present | `app/src/window/main_window/main_window.cpp:2712` | Setting, dialog, timer suspending inactive unpinned tabs |
| Productivity | Built-in password manager | present | `app/src/app_password_storage.cpp:24` | libsecret store, save/autofill, Passwords window; PAM/polkit unlock |
| Productivity | Safari password import | partial | `app/src/window/import_csv_passwords_dialog.cpp` | CSV import works; no Safari menu path |
| Productivity | Import from other browsers | partial | `app/src/window/import_from_browser_dialog.cpp:29` | Bookmarks+history from Firefox/Chromium: `feat/import-from-browsers`. Passwords read directly from the Chromium family (Chrome, Chromium, Brave, Edge, Vivaldi, Opera; key from the Secret Service) and from Firefox (libnss3 via dlopen, primary password supported): `feat/import-passwords-browsers`. KWallet keyrings not done; CSV works for all |
| Productivity | App integrations (Raycast) | n-a |  | Raycast is macOS-only launcher |
| Productivity | 1Password integration | partial | `app/src/app_native_messaging.cpp` | Extension plus native messaging hosts; end-to-end not tested |
| Sync & accounts | Cross-device sync | stub | `app/src/window/settings_dialog.blp:1666` | Checkbox disabled until sync implemented; README confirms |
| Sync & accounts | Password sync via Orion keychain | n-a | `app/src/window/settings_dialog.blp:1784` | Apple keychain; iCloud sync row hidden on Linux |
| Sync & accounts | Kagi integration | partial | `app/src/window/log_in_to_kagi_dialog.cpp` | Kagi engine and login dialog; summarizer unavailable |
| Sync & accounts | Orion+ subscription | stub | `app/src/window/get_orion_plus_dialog.blp:21` | Dialog placeholder label; no entitlement-gated features |
| Settings | Per-website settings | present | `app/src/window/settings_for_website_dialog.blp` | Zoom, UA, JS, cookies, autoplay, ITP, blockers |
| Settings | Per-site permissions | partial | `app/src/window/settings_for_website_dialog.blp:489` | Camera etc. dropdowns; README: persistent grants unfinished |
| Settings | Per-site user agent | present | `app/src/window/settings_for_website_dialog.cpp:16` | user_agent per-site dropdown |
| Settings | App icon selection | stub | `app/src/window/settings_dialog.blp:902` | Icon buttons have TODO: get icons |
| Settings | Appearance settings | partial | `app/src/window/settings_dialog.blp:862` | Themes and site color work; fps option disabled |
| Settings | Customizable toolbar | present | `app/src/window/customize_toolbar_dialog.cpp` | Customize dialog and reset_toolbar action |
| Settings | Custom keyboard shortcuts | partial | `app/src/window/extensions_keyboard_shortcuts_dialog.cpp` | Fixed accelerators in accel.cpp; only extension shortcuts editable |
| Developer tools | Console errors indicator | present | `app/src/window/main_window/header/header_bar.cpp:3224` | Header indicator shows page errors; open_console shows inspector |
| Developer tools | Web inspector / Develop menu | partial | `app/src/action/main_window/action_page_tools.cpp:424` | Inspector works; other Develop items are TODOs |

## Top missing for a daily driver

1. Cross-device sync (stub): bookmarks and tabs stay per machine.
2. Import from other browsers (partial): passwords are now read directly from the Chromium family and Firefox (`feat/import-passwords-browsers`); KWallet keyrings are not handled.
3. Picture-in-Picture (partial): action wired, but WebKitGTK has no PiP window, so it only reports "unsupported".
4. Summarize Page (stub): Kagi summarizer is not wired.
5. Float on Top (stub): menu item has no action.
6. Privacy Report request details (partial): only tracker counts.
7. Per-site extension permissions (partial): only a disable-all switch.
8. App icon selection and Orion+ (stub): UI placeholders only.
9. Develop menu items beyond the inspector (partial): TODO actions.
10. Custom keyboard shortcuts (partial): browser commands cannot be rebound.
