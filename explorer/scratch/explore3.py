#!/usr/bin/env python3
"""Third-round read-only exploration (scratch)."""
import hashlib
import json
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / 'data' / 'DSH数据_GNC运行'
SECTION = sys.argv[1] if len(sys.argv) > 1 else 'all'


def jl(p):
    with open(p, encoding='utf-8') as f:
        return [json.loads(x) for x in f if x.strip()]


def runs():
    return sorted(p for p in BASE.glob('deepseek-*') if p.is_dir())


def label(p):
    return 'Baseline' if 'baseline' in p.name else p.name.split('-')[1].upper()


def native_path(p):
    return next(p.glob('native/**/session.v4.jsonl'))


def rtext(r):
    return ''.join(b.get('text', '') for b in r['data']['message']['content'])


def short(s, n=160):
    s = s.replace('\n', '\\n').replace('\r', '\\r')
    return s if len(s) <= n else s[:n] + f'…(+{len(s) - n})'


def s_template():
    p = runs()[1]
    for name in ['TEMPLATE_MANIFEST.json', 'RELEASE.json']:
        f = p / 'candidate' / 'v2_mini' / name
        txt = f.read_text(encoding='utf-8')
        print(f'--- {name} bytes={len(txt)}')
        d = json.loads(txt)
        print(' keys:', list(d)[:30])
        print(short(txt, 1800))
    f = p / 'candidate' / 'v2_mini' / 'TEMPLATE_MANIFEST.json'
    d = json.loads(f.read_text(encoding='utf-8'))
    # try to find a file->hash mapping
    def find_maps(o, path=''):
        if isinstance(o, dict):
            vals = list(o.values())
            if vals and all(isinstance(v, str) and re.fullmatch(r'[0-9a-f]{64}', v) for v in vals):
                print(' hashmap at', path, 'n=', len(vals), 'sample', list(o.items())[:2])
            for k, v in o.items():
                find_maps(v, path + '/' + k)
        elif isinstance(o, list):
            if o and isinstance(o[0], dict):
                print(' list of dict at', path, 'n=', len(o), 'keys', list(o[0]))
            for i, v in enumerate(o[:1]):
                find_maps(v, path + '[]')
    find_maps(d)
    for q in runs():
        for snap in sorted(q.glob('**/TEMPLATE_MANIFEST.json')):
            h = hashlib.sha256(snap.read_bytes()).hexdigest()[:10]
            print('  ', snap.relative_to(BASE), h)


def s_pwsh_dump():
    out = []
    for p in runs():
        rows = jl(native_path(p))
        res = {r['data']['message']['toolCallId']: r for r in rows if r['type'] == 'tool/result'}
        for r in rows:
            if r['type'] == 'tool/call' and r['data']['name'] == 'pwsh':
                a = json.loads(r['data']['arguments'])
                rr = res[r['data']['callId']]
                t = rtext(rr)
                m = re.search(r'\[exit code:\s*(-?\d+)\]', t)
                out.append(f'{label(p)}\tstep={r["data"]["step"]}\tdur={(rr["time"] - r["time"]) / 1000:.1f}\texit={m.group(1) if m else "-"}\tlen={len(t)}\t[{a.get("description")}]\t{short(a["command"], 400)}')
    (Path(__file__).parent / 'out' / 'pwsh_all.tsv').write_text('\n'.join(out), encoding='utf-8')
    print('written', len(out))


def s_parallel():
    print('\n====== parallel execution within step ======')
    for p in runs():
        rows = jl(native_path(p))
        res = {r['data']['message']['toolCallId']: r for r in rows if r['type'] == 'tool/result'}
        by = defaultdict(list)
        for r in rows:
            if r['type'] == 'tool/call':
                by[r['data']['step']].append(r)
        pat = Counter()
        combos = Counter()
        for step, cs in by.items():
            if len(cs) < 2:
                continue
            seq = sorted([(c['seq'], 'C', c['data']['name']) for c in cs] + [(res[c['data']['callId']]['seq'], 'R', c['data']['name']) for c in cs])
            s = ''.join(k for _, k, _ in seq)
            pat[s] += 1
            combos[(s, '+'.join(c['data']['name'] for c in cs))] += 1
        print(f'## {label(p)} patterns', dict(pat))
        for k, v in combos.most_common(12):
            print('     ', v, k)


def s_meta_redundancy():
    print('\n====== meta redundancy ======')
    tot = Counter()
    for p in runs():
        rows = jl(native_path(p))
        calls = {r['data']['callId']: r for r in rows if r['type'] == 'tool/call'}
        for r in rows:
            if r['type'] != 'tool/result':
                continue
            m = r['data'].get('meta')
            if not m:
                continue
            t = rtext(r)
            name = calls[r['data']['message']['toolCallId']]['data']['name']
            if 'lines' in m:
                body = '\n'.join(f'{x["number"]}: {x["text"]}' for x in m['lines'])
                ok = body in t
                tot[('read lines in text', ok)] += 1
                if not ok and tot['shown'] < 3:
                    tot['shown'] += 1
                    print('  MISMATCH read', label(p), r['seq'], short(t, 200), '|', short(body, 200))
                # header structure
                head = t[:t.find(body)] if ok else ''
                tail = t[t.find(body) + len(body):] if ok else ''
                tot[('read head', re.sub(r'<path>.*?</path>', '<path>P</path>', head))] += 1
                tot[('read tail', re.sub(r'\d+', 'N', tail))] += 1
                tot[('read meta bytes', '')] += len(json.dumps(m['lines'], ensure_ascii=False))
            if m.get('shape') == 'matches':
                lines = []
                for f in m['files']:
                    lines.append(f['path'])
                    for mm in f['matches']:
                        lines.append(f'Line {mm["lineNumber"]}: {mm["line"]}')
                ok = all(x in t for x in lines)
                tot[('grep meta in text', ok)] += 1
                tot[('grep head', re.sub(r'\d+', 'N', t[:t.find('\n')]))] += 1
            if m.get('shape') == 'paths':
                ok = all(x in t for x in m['paths'])
                tot[('glob meta in text', ok)] += 1
                tot[('glob head', short(re.sub(r'\d+', 'N', t[:60]), 60))] += 1
            if 'diffs' in m:
                a = json.loads(calls[r['data']['message']['toolCallId']]['data']['arguments'])
                for d in m['diffs']:
                    if name == 'edit':
                        tot[('edit: old_string in oldText', a['old_string'] in d['oldText'])] += 1
                        tot[('edit: new_string in newText', a['new_string'] in d['newText'])] += 1
                        tot[('edit: oldText==old_string', a['old_string'] == d['oldText'])] += 1
                    else:
                        tot[('write: newText in content', d['newText'] in a['content'])] += 1
                tot[(name + ' ndiffs', len(m['diffs']))] += 1
                tot[(name + ' diff bytes', '')] += sum(len(d['oldText']) + len(d['newText']) for d in m['diffs'])
    for k, v in sorted(tot.items(), key=lambda kv: str(kv[0])):
        print('  ', k, v)


def s_bytes():
    print('\n====== unique bytes by ext / area ======')
    seen = {}
    by_ext = defaultdict(lambda: [0, 0, 0, 0])
    by_area = defaultdict(lambda: [0, 0, 0, 0])
    for f in sorted(BASE.rglob('*')):
        if not f.is_file() or f.name == '.DS_Store':
            continue
        b = f.read_bytes()
        h = hashlib.sha256(b).hexdigest()
        rel = f.relative_to(BASE)
        ext = f.suffix.lower() or '(none)'
        parts = rel.parts
        if 'build' in parts:
            area = 'build/' + ('output' if 'output' in parts else '(top)')
        elif 'native' in parts:
            area = 'native'
        elif 'InOut' in parts:
            area = 'InOut'
        elif 'TaskAlgorithms' in parts:
            area = 'TaskAlgorithms'
        elif 'v2_mini' in parts:
            i = parts.index('v2_mini')
            area = 'v2_mini/' + (parts[i + 1] if len(parts) > i + 2 else '(file)')
        elif 'harness_snapshot' in parts:
            area = 'harness_snapshot'
        elif len(parts) == 1:
            area = 'root'
        elif len(parts) == 2:
            area = 'run-root:' + (ext if ext != '.jsonl' else 'events.jsonl')
        elif 'trials' in parts:
            area = 'trial-root:' + f.name
        else:
            area = 'other:' + parts[1]
        new = h not in seen
        seen.setdefault(h, rel)
        for d, k in ((by_ext, ext), (by_area, area)):
            d[k][0] += 1
            d[k][1] += len(b)
            if new:
                d[k][2] += 1
                d[k][3] += len(b)
    for title, d in (('ext', by_ext), ('area', by_area)):
        print(f'\n by {title}: files bytes unique_files unique_bytes')
        for k, v in sorted(d.items(), key=lambda kv: -kv[1][3]):
            print(f'   {k:<40} {v[0]:>5} {v[1]:>10} {v[2]:>5} {v[3]:>10}')
    print(' total unique', len(seen))


def s_deid():
    print('\n====== de-identification traces ======')
    pat = re.compile(r'USER_\d+|Users\\\\[A-Za-z0-9_\-\.]+|Users/[A-Za-z0-9_\-\.]+|/home/[a-z0-9_\-]+')
    for p in runs():
        c = Counter()
        for f in [native_path(p), p / 'events.jsonl']:
            txt = f.read_text(encoding='utf-8')
            for m in pat.findall(txt):
                c[(f.name, m)] += 1
        print(label(p), dict(c.most_common(8)))
    c = Counter()
    for f in BASE.rglob('*'):
        if f.is_file() and f.suffix in ('.log', '.d', '.md', '.json', '.txt', '.py') and 'native' not in f.parts:
            try:
                txt = f.read_text(encoding='utf-8')
            except Exception:
                continue
            for m in pat.findall(txt):
                c[(f.suffix, m)] += 1
    print('other files:', dict(c.most_common(12)))


def s_step163():
    p = [x for x in runs() if 'l4' in x.name][0]
    rows = jl(native_path(p))
    for r in rows:
        if r['type'] == 'tool/call' and r['data']['step'] in (151, 163):
            print('STEP', r['data']['step'], json.loads(r['data']['arguments'])['command'])
        if r['type'] == 'tool/result' and r['data']['step'] in (151, 163):
            print('RESULT', rtext(r)[:2600])
            print('...')


def s_order():
    print('\n====== ordering / time checks ======')
    for p in runs():
        rows = jl(native_path(p))
        back = 0
        prev = None
        for r in rows[1:]:
            if prev is not None and r['time'] < prev:
                back += 1
            prev = r['time']
        # assistant record time vs last stream time
        d = []
        d2 = []
        for r in rows:
            if r['type'] == 'assistant/message':
                st = r['data']['stream']
                last = st[-1].get('time')
                d.append(r['time'] - last)
        starts = {r['data']['step']: r['time'] for r in rows if r['type'] == 'step/start'}
        for r in rows:
            if r['type'] == 'assistant/message':
                d2.append(r['data']['stream'][0]['time'] - starts[r['data']['step']])
        # order of record types within a step
        pat = Counter()
        cur = []
        for r in rows:
            if r['type'] == 'step/start':
                cur = []
            if r['type'] in ('step/start', 'assistant/message', 'tool/call', 'tool/result', 'step/end', 'todo/write', 'user/message', 'agent/inbox/spliced'):
                cur.append({'step/start': 'S', 'assistant/message': 'A', 'tool/call': 'c', 'tool/result': 'r', 'step/end': 'E', 'todo/write': 'T', 'user/message': 'U', 'agent/inbox/spliced': 'I'}[r['type']])
            if r['type'] == 'step/end':
                pat[re.sub(r'(cr)+', '(cr)+', ''.join(cur))] += 1
        print(f'## {label(p)} time backwards={back}; assistant.time-lastStream ms: max={max(d)} ; firstStream-stepStart ms min={min(d2)}')
        print('   step record patterns:', dict(pat.most_common(12)))
        # seq gaps
        seqs = [r['seq'] for r in rows[1:]]
        print('   seq contiguous:', seqs == list(range(len(seqs))))
        # delivery-accepted throughSeq lag
        lag = [r['seq'] - r['data']['throughSeq'] for r in rows if r['type'].endswith('delivery-accepted')]
        print('   delivery lag (seq - throughSeq): min', min(lag), 'max', max(lag))
        # turn start vs first step start, last step end vs turn end
        ts = next(r['time'] for r in rows if r['type'] == 'turn/start')
        te = next(r['time'] for r in rows if r['type'] == 'turn/end')
        print('   first step start - turn start ms:', min(starts.values()) - ts, ' turn end - last step end:', te - max(r['time'] for r in rows if r['type'] == 'step/end'))


def s_overhead():
    print('\n====== output token overhead vs reasoning empty ======')
    for p in runs():
        rows = jl(native_path(p))
        g = defaultdict(list)
        for r in rows:
            if r['type'] != 'assistant/message':
                continue
            d = r['data']
            n = 0
            for c in d['stream']:
                if c['type'] != 'chunk':
                    n += len(c.get('texts', c.get('args', [])))
            content = d['message']['content']
            empty = not ''.join(b['text'] for b in content if b['type'] == 'reasoning')
            ncalls = sum(1 for b in content if b['type'] == 'tool-call')
            g[(empty, ncalls)].append(d['usage']['outputTokens'] - n)
        print(label(p), {f'empty={k[0]},calls={k[1]}': (len(v), round(sum(v) / len(v), 1), min(v), max(v)) for k, v in sorted(g.items())})


def s_jobs():
    print('\n====== background jobs ======')
    for p in runs():
        rows = jl(native_path(p))
        t0 = next(r['time'] for r in rows if r['type'] == 'turn/start')
        res = {r['data']['message']['toolCallId']: r for r in rows if r['type'] == 'tool/result'}
        for r in rows:
            if r['type'] == 'tool/call':
                a = json.loads(r['data']['arguments'])
                if a.get('run_in_background') or r['data']['name'] == 'job_output':
                    rr = res[r['data']['callId']]
                    print(f'  {label(p)} step={r["data"]["step"]} t={(r["time"] - t0) / 1000:.1f}→{(rr["time"] - t0) / 1000:.1f} {r["data"]["name"]} {short(json.dumps(a, ensure_ascii=False), 120)} => {short(rtext(rr), 90)}')
            if r['type'] == 'agent/inbox/spliced' and r['seq'] > 10:
                print(f'  {label(p)} INBOX t={(r["time"] - t0) / 1000:.1f} seq={r["seq"]} {short(json.dumps(r["data"], ensure_ascii=False), 200)}')
            if r['type'] == 'user/message' and r['seq'] > 10:
                print(f'  {label(p)} USERMSG t={(r["time"] - t0) / 1000:.1f} seq={r["seq"]} keys={list(r["data"])} turn/step?')


def s_trialsteps():
    print('\n====== trial launching commands vs manifests ======')
    for p in runs():
        rows = jl(native_path(p))
        t0 = next(r['time'] for r in rows if r['type'] == 'turn/start')
        res = {r['data']['message']['toolCallId']: r for r in rows if r['type'] == 'tool/result'}
        for r in rows:
            if r['type'] == 'tool/call' and r['data']['name'] == 'pwsh':
                cmd = json.loads(r['data']['arguments'])['command']
                m = re.search(r'--out\s+(\S+)', cmd)
                if m and ('trial.py' in cmd):
                    rr = res[r['data']['callId']]
                    name = m.group(1).rstrip("'\"").replace('\\', '/').split('/')[-1]
                    man = p / 'trials' / name / 'manifest.json'
                    el = json.loads(man.read_text())['elapsed_wall_s'] if man.exists() else None
                    print(f'  {label(p)} step={r["data"]["step"]} t={(r["time"] - t0) / 1000:.1f} dur={(rr["time"] - r["time"]) / 1000:.1f} trial={name} manifest_elapsed={el}')


SECTIONS = {'template': s_template, 'pwsh': s_pwsh_dump, 'parallel': s_parallel, 'meta': s_meta_redundancy, 'bytes': s_bytes,
            'deid': s_deid, 'step163': s_step163, 'order': s_order, 'overhead': s_overhead, 'jobs': s_jobs, 'trialsteps': s_trialsteps}

if __name__ == '__main__':
    for s in (list(SECTIONS) if SECTION == 'all' else SECTION.split(',')):
        print(f'\n########## {s}')
        SECTIONS[s]()
