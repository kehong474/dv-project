# v2_mini validation

## Current production baseline

- Root release: `aignc-2026.10-r1`
- Runtime template: `v2_mini` 2.4.1
- GNC_Corelib: `gnc-corelib-v7.0.2`
- Verification stimulus ABI: `gnc_runtime_stimulus_env/2.0`
- Root release validation: all controlled files must match `AIGNC_RELEASE.json`
- GNC workflow regression: 327 tests passed, 33 environment-dependent tests skipped

The root release manifest is the only compatibility authority. This document
does not authorize mixing a template, Corelib, simulator, runner, evaluator, or
Agent bundle from different releases.

Release validation covers the complete `gnc_skills`, `v2_mini`, and
`GNC_Corelib` trees, plus the 42 source and include trees. The `doctor` action
also verifies that these resources and the root release manifest are read-only
before a case may enter design.

The runtime template supports ordered mode commands, repeated source-mode
occurrence selection, and ordered wheel-feedback fault injection through the
versioned stimulus environment ABI. Verification plans must pass the Stage 06
capability preflight before build.

The reference framework run demonstrates the template execution path. It does
not replace task-specific closed-loop performance acceptance.
