# AppArmor profile (experimental)

`scripts/apparmor/oriongtk` is an optional AppArmor profile for Orion builds
that are **not** installed as a Flatpak: a self-built `oriongtk` in
`/usr/bin` or `/usr/local/bin`. The Flatpak build already runs in Flatpak's own
sandbox and does not need it. The daily-binary tarball runs from an unpacked
folder, so you must edit the binary path in the profile first.

Status: best effort, experimental. It was written for this project and checked
only with `apparmor_parser` for syntax. It was never run against a live
browser session. It ships in complain mode, so it logs and blocks nothing.

## Try it in complain mode

```
sudo cp scripts/apparmor/oriongtk /etc/apparmor.d/oriongtk
sudo apparmor_parser -r /etc/apparmor.d/oriongtk
sudo aa-status | grep oriongtk
```

Use the browser normally for a while, then read what the profile would have
denied:

```
sudo journalctl -k | grep 'apparmor="ALLOWED"' | grep oriongtk
```

Each `ALLOWED` line is something the profile does not yet permit. Send those
lines to the project, or add rules for them.

To remove it: `sudo apparmor_parser -R /etc/apparmor.d/oriongtk && sudo rm /etc/apparmor.d/oriongtk`.

## Limits

- **Do not switch to enforce mode** (remove `flags=(complain)`) until the logs
  from daily use are clean. A browser touches many paths; an incomplete
  profile breaks downloads, file pickers or video.
- The profile is one profile for the browser and all WebKit helper processes.
  It does not split the web process, network process and bubblewrap into
  separate, tighter profiles. That is the main thing left to do.
- The home directory is readable so file uploads work. This is wide.
- The helper path is a list of the common Debian, Fedora and Arch locations
  for WebKitGTK 6.0. It is unverified outside Ubuntu.
- `abi <abi/4.0>` needs AppArmor 4.0 or later. For older versions, delete that
  line.
- On Ubuntu 24.04 and later, bubblewrap may need the `userns,` rule once the
  profile is enforced. See the comment in the profile.
- No CI test: AppArmor policy cannot be loaded inside the containers used by
  the distro smoke test, so the profile is not exercised there.
