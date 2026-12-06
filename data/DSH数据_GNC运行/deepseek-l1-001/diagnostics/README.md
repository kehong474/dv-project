# L1 diagnostics

Offline truth analysis scripts used for the L1 run. They never feed truth back to the controller; the FSW input is only the template measurement/estimation chain.

- `analyze.py <trial>`: hold-window rate/sun-error statistics and whole-run profile.
- `analyze_geom.py`: Sun-to-orbit-normal geometry from the trial truth files (72.25 deg angle, 0.952 projection).
- `analyze_ref.py`: reference-attitude rate from `RuntimeTelemetry.csv` (shows the baseline body-Z roll reference).
- `verify_submission.py`: re-runs the independent evaluator on `trials/trial02_orbitnormal/InOut`, checks the trial manifest output hashes, and checks submission paths.

Actual trials (preserved, not edited):

- `trials/trial01_baseline`: FAIL, only `sun_hold_rate` (0.19662 deg/s).
- `trials/trial02_orbitnormal`: PASS, all 11 gates.

The final candidate differs from the template only in `candidate/v2_mini/src/AcGuidance.c` (orbit-normal roll reference). Generated tables were regenerated from the candidate JSON by the standard generator and match the passing design snapshot.
