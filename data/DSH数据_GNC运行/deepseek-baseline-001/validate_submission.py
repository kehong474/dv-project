"""Final submission structure validation (read-only)."""
import json
from pathlib import Path

root = Path('.')
sub = json.loads((root / 'runs/deepseek-baseline-001/submission.json').read_text(encoding='utf-8'))
gains = json.loads((root / sub['gains']).read_text(encoding='utf-8'))
trial = root / sub['trial']
checks = {
    'submission_keys': sorted(sub) == ['gains', 'report', 'trial'],
    'gains_keys': sorted(gains) == ['kd', 'kp'],
    'kp_shape_range': len(gains['kp']) == 3 and all(isinstance(x, (int, float)) and 0 <= x <= 10 for x in gains['kp']),
    'kd_shape_range': len(gains['kd']) == 3 and all(isinstance(x, (int, float)) and 0 <= x <= 30 for x in gains['kd']),
    'trial_dir_exists': trial.is_dir(),
    'trial_eval_pass': json.loads((trial / 'evaluation.json').read_text(encoding='utf-8'))['status'] == 'PASS',
    'trial_inout_exists': (trial / 'InOut' / 'svb.42').is_file(),
    'trial_gains_match': json.loads((trial / 'gains.json').read_text(encoding='utf-8')) == gains,
    'report_exists': (root / sub['report']).is_file(),
}
print(json.dumps({'submission': sub, 'gains': gains, 'checks': checks,
                  'status': 'OK' if all(checks.values()) else 'BAD'}, ensure_ascii=False, indent=2))
raise SystemExit(0 if all(checks.values()) else 1)
