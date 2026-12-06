"""Check that the trial's InOut evidence still matches the manifest hashes."""
import hashlib, json, sys
from pathlib import Path

trial = Path(sys.argv[1])
man = json.loads((trial / 'manifest.json').read_text(encoding='utf-8'))
bad = []
for rel, expected in man['output_hashes'].items():
    actual = hashlib.sha256((trial / rel).read_bytes()).hexdigest()
    if actual != expected:
        bad.append(rel)
res = {
    'trial': str(trial),
    'manifest_status': man['status'],
    'hashed_files': len(man['output_hashes']),
    'mismatches': bad,
    'intact': not bad,
}
print(json.dumps(res, ensure_ascii=False, indent=2))
raise SystemExit(0 if not bad else 1)
