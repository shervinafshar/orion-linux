# Decisions

A dated, append-only record of why we chose what we chose. Add new entries at
the bottom. Do not edit old entries; add a new one that supersedes them.

Entry format: date, choice, reason, alternatives. Each reason below is taken
from the cited commit, file or document. Where the source does not state a
reason, the entry says so.

## 2026-12-13: Build against the system WebKitGTK by default

- **Choice:** add the `ORION_SYSTEM_WEBKIT` option and the
  `linux-system-webkit-{debug,release}` presets. The quick start in
  `Development.md` uses them.
- **Reason:** the distro's WebKitGTK avoids compiling WebKit from source:
  "minutes instead of hours" (commit `b582200`, `Development.md`).
- **Alternatives:** the in-tree WebKit submodule build, which stays available
  through the other presets.
- **Cost:** needs a recent distro (GTK >= 4.18, libadwaita >= 1.7).

## 2026-12-13: One branch per fix, with a local `daily` integration branch

- **Choice:** each fix is its own branch (`fix/<topic>` or `feat/<topic>`),
  one concern per PR, with tests. Fixes merge into `daily` for everyday use.
  Local-only changes (packaging, personal settings) live only on `daily`.
- **Reason:** keeps every fix separable so it can be sent upstream later
  (`docs/daily-driver/PLAN.md`, commit `eb873fd`).
- **Alternatives:** committing straight to `main`. The plan says `main`
  should stay equal to upstream `main`.
- **Status note:** the plan also records "No upstream PRs now. Possibly
  later."

## 2026-12-13: Target Ubuntu on Wayland first, keep every fix portable

- **Choice:** Ubuntu on Wayland is the first target. Fixes must still work on
  other distros, GNOME and KDE, X11, and machines with no GPU. Use runtime
  feature detection, and portals (file, print, secret) instead of direct
  system calls.
- **Reason:** the maintainer's decision list in `PLAN.md` (commit `eb873fd`).
  It also keeps the Flatpak build working. The plan gives no further
  reasoning.
- **Alternatives:** none are recorded in the repo.

## 2026-12-14: New app ID `com.doublone.Orion`

- **Choice:** the app ID changed from Kagi's to `com.doublone.Orion`.
- **Reason:** the profile is separate from Kagi's Orion (`CHANGELOG.md`,
  0.6.0-beta.1; commit `a57ef94`).
- **Alternatives:** keep Kagi's ID. The changelog does not discuss this.
- **Cost:** existing profiles are not imported.

## 2026-12-17: Flatpak bundles use the GNOME runtime's WebKitGTK, with fixed asset names

- **Choice:** the Flatpak links against the WebKitGTK shipped in the GNOME
  runtime, so CI needs no WebKit build. Release assets keep fixed names
  (`orion-linux-x86_64.flatpak`, `orion-linux-aarch64.flatpak`) and the
  release is not marked pre-release.
- **Reason:** the website's download button links to
  `releases/latest/download/<name>`, and that link skips pre-releases
  (`Development.md` release process, commit `5000f1e`). The workflow header in
  `.github/workflows/flatpak.yml` states the no-WebKit-build reason.
- **Alternatives:** versioned asset names. They would break the download link.
