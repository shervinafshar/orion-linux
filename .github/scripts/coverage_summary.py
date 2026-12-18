#!/usr/bin/env python3
"""Turn a gcovr JSON report into a Markdown table (overall + per directory)."""
import collections
import json
import sys


def key(path):
    parts = path.split('/')
    if len(parts) > 4 and parts[2] == 'core_module':
        return '/'.join(parts[2:4])
    if len(parts) > 3:
        return parts[2]
    return '(top-level files)'


def main():
    data = json.load(open(sys.argv[1]))
    agg = collections.defaultdict(lambda: [0, 0, 0])
    tot = [0, 0, 0]
    for f in data['files']:
        lines = [x for x in f['lines'] if not x.get('gcovr/noncode')]
        n = len(lines)
        c = sum(1 for x in lines if x['count'] > 0)
        for a in (agg[key(f['file'])], tot):
            a[0] += 1
            a[1] += n
            a[2] += c

    def pct(c, n):
        return 100.0 * c / n if n else 0.0

    out = ['## Line coverage (app/src, first party)', '',
           '| Scope | Files | Lines | Covered | Percent |',
           '|---|---|---|---|---|']
    out.append('| **Overall** | %d | %d | %d | **%.1f%%** |'
               % (tot[0], tot[1], tot[2], pct(tot[2], tot[1])))
    for k in sorted(agg):
        a = agg[k]
        out.append('| %s | %d | %d | %d | %.1f%% |'
                   % (k, a[0], a[1], a[2], pct(a[2], a[1])))
    out += ['', 'Report only, no threshold. Excludes third_party, the build dir and system headers.']
    print('\n'.join(out))


main()
