# Security policy

## Reporting a vulnerability

Please do not open a public issue for a security problem.

Report it privately with a GitHub security advisory:
[Report a vulnerability](https://github.com/DoublOne-Studios/orion-linux/security/advisories/new).
Include the version, how you installed it (Flatpak or script), the steps to
reproduce and what an attacker gains.

We aim to acknowledge a report within 7 days. This is a small volunteer
project in beta, so this is a target and not a guarantee. We will tell you
when a fix is planned and credit you in the release notes unless you prefer
otherwise.

## Which project owns the bug

- A bug in the web engine itself (page rendering, JavaScript, the web
  process sandbox) belongs to [WebKit](https://webkit.org/reporting-bugs/).
  Report it there, and tell us if Orion needs to ship a newer WebKitGTK.
- A bug in Orion's own code (UI, extensions engine, storage, packaging)
  belongs here.
- Bugs in Kagi services or the other Orion apps go to Kagi support at
  [help.kagi.com](https://help.kagi.com/).

## Supported versions

See [Support policy](README.md#support-policy). Only the latest release
receives fixes while Orion is in beta.
