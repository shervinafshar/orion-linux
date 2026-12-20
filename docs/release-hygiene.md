# Release hygiene: i18n, lint and WebKit versions

Status notes for issue #32. Facts below were checked in the repo at the time
of writing. Proposals are marked as such.

## CI that now exists

| Workflow | What it does | Gates PRs? |
|---|---|---|
| `lint.yml` | `desktop-file-validate` on the rendered desktop file | yes |
| `lint.yml` | `appstreamcli validate` on the rendered metainfo, `cppcheck` on `app/src` | no, report-only |
| `webkit-canary.yml` | monthly build and tests against the newest WebKitGTK in Ubuntu's development release | no |
| `reuse.yml` | `reuse lint` (see `REUSE.toml`) | no, report-only |

Not done:

- **Canary against WebKit `main`.** It needs a full WebKit build that takes
  hours. The monthly canary above catches API breaks that reach a distro, not
  ones still in WebKit's tree.
- **`flatpak-builder-lint`.** It needs the built Flatpak. Proposal: run it as a
  report-only step in `flatpak.yml` after the bundle is built.
- **Pedantic AppStream validation.** The call in `cmake/flatpak.cmake` stays
  commented out until the metainfo errors are fixed.
- **clang-tidy.** It needs a compile database from a full build.
  `cppcheck` is the lighter stand-in.

## Translations (proposal, no code changed)

What is in the repo today:

- Blueprint files use `_("...")`. C++ files use a `_()` macro and `ngettext`.
- There is no `po/` directory. No `bindtextdomain` or `textdomain` call was
  found in `app/src`, so a translation catalogue would not be loaded.
- The README lists language switching as disabled.

Minimal plan, in order. Each step is its own PR and touches app code, so it
belongs with the app maintainers:

1. Call `setlocale`, `bindtextdomain` and `textdomain` at startup, with the
   locale directory set by CMake (`/app/share/locale` in the Flatpak).
2. Add `po/POTFILES.in` listing every file with translatable strings, and a
   CMake target that runs `xgettext` on the C++ files and the `.blp` files.
   (Whether `xgettext` reads `.blp` directly is untested; check first.)
3. Add a CI check that fails when a file with `_("` is missing from
   `POTFILES.in`.
4. Install compiled `.mo` files and enable the language setting.

Open question: how many strings the first catalogue holds and who translates
them. Count them with the xgettext target from step 2 before committing to
languages.

## WebKitGTK minimum version

`app/src/core_module/cmake/gtk/WebKit.cmake` only checks that `webkitgtk-6.0`
exists through `pkg-config`, with no version bound. `Development.md` gives the
tested versions: GTK 4.18 or newer, libadwaita 1.7 or newer, WebKitGTK 2.52 on
Ubuntu 26.04.

Proposal: find the oldest WebKitGTK 6.0 release that builds and passes the
tests, then add `webkitgtk-6.0 >= <that version>` to `pkg_check_modules` and
state it in `Development.md`. This repo has not tested any version older than
2.52, so no minimum is claimed here.

The Flatpak uses the WebKitGTK of the GNOME 51 runtime, so the runtime version
in `Manifest.cmake` already sets the version for Flatpak users.

## Metainfo

`cmake/app.metainfo.xml.in` has no `<requires>` or `<recommends>`. Proposal:
add them after the WebKit minimum above is known, since a display-size or
control requirement would be a store-facing promise.
