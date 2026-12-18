#!/usr/bin/env python3
"""Live check (read-only): the published installer offers the newest released firmware for every panel.
Exit 0 when it does, 1 when it doesn't, 77 (skip) when the site or GitHub isn't reachable from here (or nothing
has been released yet)."""
import json
import subprocess
import sys
import urllib.error
import urllib.request

SITE = "https://legal-copy7045.github.io/E-reader/{}/manifest.json"
PANELS = ["epd420-4c", "epd420-3c", "epd420-bw"]

tags = subprocess.run(["git", "ls-remote", "--tags", "--sort=-v:refname", "origin", "refs/tags/v*"],
                      capture_output=True, text=True).stdout.split()
latest = next((t.rsplit("/", 1)[1][1:] for t in tags if t.startswith("refs/tags/v") and not t.endswith("^{}")), None)
if latest is None:
    print("no release tag reachable")
    sys.exit(77)
bad = 0
for panel in PANELS:
    try:
        with urllib.request.urlopen(SITE.format(panel), timeout=15) as r:
            offered = json.loads(r.read())["version"]
    except (urllib.error.URLError, OSError, ValueError, KeyError) as e:
        print(f"installer not reachable: {e}")
        sys.exit(77)
    print(f"{panel}: installer offers {offered}; newest release {latest}")
    bad += offered != latest
sys.exit(1 if bad else 0)
