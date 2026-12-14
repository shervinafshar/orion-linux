# Containers: design note

Goal: Orion-for-Mac style containers. Tabs in one profile that each use their
own cookie and storage jar, with a colored tab mark, site rules, "Reopen tab
in container", and per-container website data removal.

Source facts below come from a read of upstream/main on 2026-12-14
(paths relative to `app/src`).

## How it works today

- One `WebKitWebContext` and one `WebKitNetworkSession` per factory
  (`webextensions/webview_factory_host.cpp`, `sync_web_context` and
  `sync_network_session`).
- One factory per ProfileWorld; each profile has two worlds (normal, private)
  (`core_module/core/webkit_bridge/profile_bridge.cpp:22-29`).
- Session data lives in `<cache>/oriongtk/<profile_id>[/private]/{data,cache,cookies.sqlite}`.
- A web view's session is fixed when it is created. Popups (`related-view`)
  inherit the opener's session.
- User content managers, content scripts and content filters are per view,
  not per session. Extensions are not affected by adding sessions.

## Model

- A container belongs to a profile: `id`, `name`, `color`, `icon_name`, `seq_num`.
- Container 0 is the default jar (today's session). It is not stored.
- Each tab stores `container_id` (default 0).
- Defaults on first run, as on Mac: Shopping, Social media, Flights.
- Container session data lives in `<profile dir>/containers/<id>/{data,cache,cookies.sqlite}`.
- Private windows ignore containers (always 0).

## Slices

Each slice is its own branch, stacked on the one before.

| Slice | Branch | What |
|---|---|---|
| 1 | `feat/containers-core` | DB migration 0088 (`containers` table, `tabs.container_id`), DTOs, CRUD + change observable in CoreApi, live tab model + checkpoint + duplicate + recently closed carry `container_id`; factory keeps a map of sessions by container id; `web_view_for_content(container_id, ...)`; TLS exception and favicons use the view's own session |
| 2 | `feat/containers-ui` | "New Tab in Container" menu, colored mark on tabs (tab bar and sidebar), tab menu "Reopen in Container", Settings page to add/rename/recolor/delete |
| 3 | `feat/container-rules` | Site rules: host or `*.host` → container; most specific wins; enforced in `decide_policy_navigation` (main frame) and on address-bar loads; guards against loops; popups keep the opener's container |
| 4 | `feat/container-data` | Website data dialog gets a container picker; reset/clear loops over every container; deleting a container removes its folder |

## Rules for code

- `factory.network_session()` takes an explicit container id, so the compiler
  finds every caller. Kagi login and extension pages stay on container 0.
- Where a view exists, use `webkit_web_view_get_network_session(view)`.
- "Move" to another container is always: open a new tab in the target
  container with the same URL, then close the old one.
- Moving a tab to another profile resets `container_id` to 0.

## Risks

- One context with several sessions has not been used in this app. Slice 1
  starts with a test: two tabs in two containers, log in to a test page in
  one, the other stays logged out; restart keeps both.
- A missed copy of `container_id` (duplicate, undo, restore) silently puts a
  tab in the wrong jar. Slice 1 tests duplicate, restart and reopen-closed.

## Not in scope now

- Extension `cookieStoreId` (Firefox `contextualIdentities`). The IDLs already
  have the field; map later.
- Sync of containers.
