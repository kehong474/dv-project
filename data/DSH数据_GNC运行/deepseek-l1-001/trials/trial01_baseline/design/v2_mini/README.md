# v2_mini: three-mode ADCS Agent template

`v2_mini` is a compact, standalone, executable ADCS learning template. It
exposes only three work modes:

| ID | Mode | Purpose |
| --- | --- | --- |
| 1 | Magnetic detumble | Use B-dot speed damping to reduce body rate |
| 2 | Sun pointing | Use vector-frame guidance and wheel PD to point the body Z axis to the Sun |
| 3 | Safe magnetic | Use the safe magnetic law when a fault or attitude timeout occurs |

The runtime is adapted to `GNC_Corelib` v7.0.1. Corelib supplies leaf
algorithms with typed interfaces; the template owns the FSW types, mode
orchestration, 42 bridge, telemetry, and input/output adaptation. Copied
`TaskAlgorithms/` files are generated from the Corelib release and must not be
edited by hand.

## Core chain

```text
42
 -> AcFswManager
    -> AcSensorIngest
    -> AcMissionMode
    -> AcWorkMode
    -> AcDetermination
    -> AcGuidance
    -> AcControlMode
    -> AcControlCalc
    -> AcActuatorAllocate
    -> AcActuatorCommit
    -> AcTelemetryPublish
 -> 42
```

## Build

Run from `v2_mini`:

```sh
python3 tools/build_42_template.py --42-root ../42 --headless \
  --jobs 4 --force-rebuild
python3 -m unittest discover -s tests -v
```

The build reads `../GNC_Corelib`, resolves the canonical implementation for
each required algorithm, and materializes that closure in `TaskAlgorithms/`.

## Run

```sh
python3 tools/run_reference_case.py --duration 120
```

The runner writes `build/mini_runs/reference/InOut/FswModeWords.csv`,
`FswSensorTelemetry.csv`, and `AcTruth*.csv`.
Its immutable input fixture is stored under `reference/InOut`; runtime output
alone belongs under `build/`.

## Agent guides

- [Runtime template contract](TEMPLATE_MANIFEST.json)
- [Agent work entry](Agent.md)
- [Development guide](docs/DEVELOPMENT.md)
- [Reading map](docs/READING_MAP.md)
- [Build pipeline](docs/BUILD_PIPELINE.md)
- [Corelib adaptation](docs/CORELIB_ADAPTATION.md)
- [Agent usage guide](docs/AGENT_USAGE.md)
- [Configuration field contract](docs/CONFIG_CONTRACT.md)
- [Validation record](docs/VALIDATION.md)

## Boundary

This is an educational and Agent-orientation template. It is not a replacement
for a task-specific flight design, and it does not claim multi-spacecraft,
multi-rate, orbit-control, or autonomous performance-closure capability.
