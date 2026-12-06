"""Build offline evidence bundles without rerunning semantic clustering.

python3 code/orbit/build.py [--check]
Semantic recomputation is an explicit separate step: semantic_build.py.
"""
import argparse
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'explorer'))
from pipeline.common import CHECKS, read_jsonl, run_dirs, native_file, dumps
from pipeline.session import derive
from pipeline.artifacts import collect
from pipeline.rounds import segment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    orbit = json.loads((HERE / 'data.js').read_text().removeprefix('window.ORBIT = ').rstrip(';\n'))
    annotations = json.loads((HERE / 'annotations.json').read_text())
    bundles = []
    for path in run_dirs():
        native = read_jsonl(native_file(path))
        events = read_jsonl(path / 'events.jsonl')
        session = derive(path.name, native, events)
        artifacts = collect(path, session, native)
        rounds = segment(session, artifacts)
        semantic = next(r for r in orbit['runs'] if r['id'] == path.name)
        assert [s['step'] for s in semantic['steps']] == [s['step'] for s in session['steps']]
        payload = dict(**session, **artifacts, **rounds, native=native,
                       nativePath=str(native_file(path).relative_to(ROOT)))
        bundles.append(payload)
    failures = [c for c in CHECKS if not c['ok']]
    assert not failures, failures
    cache_path = HERE / 'llm_cache.json'
    if cache_path.exists():
        cache = json.loads(cache_path.read_text(encoding='utf-8'))
        by_label = {b['label']: b for b in bundles}
        for rule in cache.get('rules') or []:
            if rule.get('run'):
                assert rule['run'] in by_label, f"invalid rule run {rule['run']}"
            for ref in rule.get('evidenceRefs') or []:
                if ref.get('run') in by_label and ref.get('step') is not None:
                    assert any(s['step'] == ref['step'] for s in by_label[ref['run']]['steps']), f"invalid rule ref step {ref}"
    if not args.check:
        out = HERE / 'evidence'
        out.mkdir(exist_ok=True)
        for bundle in bundles:
            encoded = dumps(bundle).replace('\u2028', '\\u2028').replace('\u2029', '\\u2029')
            (out / (bundle['id'] + '.js')).write_text(
                'window.ORBIT_EVIDENCE=window.ORBIT_EVIDENCE||{};window.ORBIT_EVIDENCE['
                + json.dumps(bundle['label']) + ']=' + encoded + ';\n')
        (HERE / 'annotations.js').write_text('window.ORBIT_ANNOTATIONS=' + dumps(annotations) + ';\n')
    print(f'PASS: {len(bundles)} runs, {sum(len(b["steps"]) for b in bundles)} steps, '
          f'{sum(len(b["calls"]) for b in bundles)} calls, {len(CHECKS)} checks; written={not args.check}')


if __name__ == '__main__':
    main()
