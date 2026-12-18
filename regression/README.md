# Regression

Follows the project standard (STANDARD.md section 3); the global `/regression` and `/full-check` skills drive it.

    python3 regression/run.py check              ci + unit: before a pull request is ready
    python3 regression/run.py                    every stage: ci, unit (dashboard logic), device (every panel's
                                                 build, every screen drawn), live, manual
    python3 regression/run.py full-check-due     whether a release needs a full check first
    python3 regression/run.py manual "<key>" pass --note "..."   record a check on the real board

Needs `pip install pyyaml` and PlatformIO (`pip install platformio==6.2.0`) for the unit and device stages, which are
skipped without it; the screen drawings need g++ and the libraries PlatformIO downloads on the first build.

- `profile.yaml` stages and material paths; `catalogue/` features -> checks; `claims.yaml` security claims;
  `manual.yaml` the checks only a person with the board can do; `ids/` stable check IDs (append-only).
- Results go to `regression/out/` (not committed); the drawn screens to `regression/out/screens/`.
