#!/usr/bin/env python3
"""Fourth-round read-only exploration (scratch): result formats, exits, isolation, eval diffs."""
import json
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / 'data' / 'DSH数据_GNC运行'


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


print('##### result formats by tool')
heads = defaultdict(Counter)
tails = defaultdict(Counter)
for p in runs():
    rows = jl(native_path(p))
    calls = {r['data']['callId']: r for r in rows if r['type'] == 'tool/call'}
    for r in rows:
        if r['type'] != 'tool/result':
            continue
        name = calls[r['data']['message']['toolCallId']]['data']['name']
        t = rtext(r)
        h = re.sub(r'[A-Za-z]:\\[^<\n]*', 'PATH', t[:70])
        h = re.sub(r'\d+', 'N', h)
        heads[name][short(h, 70)] += 1
        tl = re.sub(r'\d+', 'N', t[-60:])
        tails[name][short(tl, 60)] += 1
for name in heads:
    print(' ', name)
    for k, v in heads[name].most_common(6):
        print('     head', v, repr(k))
    for k, v in tails[name].most_common(6):
        print('     tail', v, repr(k))

print('\n##### markers in pwsh/job results')
for p in runs():
    rows = jl(native_path(p))
    calls = {r['data']['callId']: r for r in rows if r['type'] == 'tool/call'}
    c = Counter()
    for r in rows:
        if r['type'] != 'tool/result':
            continue
        call = calls[r['data']['message']['toolCallId']]
        name = call['data']['name']
        t = rtext(r)
        if name in ('pwsh', 'job_output'):
            for m in re.findall(r'\[(stderr|exit code: -?\d+|status: [^\]]+|sandbox[^\]]*|output truncated[^\]]*|[a-z ]+: [^\]]{0,40})\]', t):
                key = re.sub(r'\d+', 'N', m)
                if key.startswith(('stderr', 'exit', 'status', 'sandbox', 'output')):
                    c[key] += 1
            if 'spill' in t or 'truncat' in t.lower():
                i = max(t.find('spill'), 0)
                print('   SPILL', label(p), 'step', call['data']['step'], 'len', len(t), repr(t[:140]), '...', repr(t[-330:]))
            if '[stderr]' in t and c['shown'] < 2:
                c['shown'] += 1
                i = t.find('[stderr]')
                print('   STDERR ex', label(p), call['data']['step'], repr(t[max(0, i - 80):i + 160]))
    print('  ', label(p), dict(c))

print('\n##### nonzero exits and isError with next step')
for p in runs():
    rows = jl(native_path(p))
    calls = {r['data']['callId']: r for r in rows if r['type'] == 'tool/call'}
    bystep = defaultdict(list)
    for r in rows:
        if r['type'] == 'tool/call':
            bystep[r['data']['step']].append(r)
    for r in rows:
        if r['type'] != 'tool/result':
            continue
        call = calls[r['data']['message']['toolCallId']]
        t = rtext(r)
        m = re.search(r'\[exit code:\s*(-?\d+)\]\s*$', t)
        err = r['data']['message'].get('isError')
        if (m and m.group(1) != '0') or err:
            a = json.loads(call['data']['arguments'])
            step = call['data']['step']
            nxt = [(c['data']['name'], short(json.loads(c['data']['arguments']).get('description') or json.loads(c['data']['arguments']).get('file_path') or '', 50)) for c in bystep.get(step + 1, [])]
            print(f'  {label(p)} step={step} {call["data"]["name"]} err={err} code={r["data"].get("error")} exit={m.group(1) if m else None}')
            print('      cmd:', short(a.get('command') or a.get('file_path') or '', 130))
            print('      out:', short(t[-230:], 230))
            print('      next:', nxt)

print('\n##### run-level evaluation vs submitted trial evaluation')
for p in runs():
    ev = json.loads((p / 'evaluation.json').read_text(encoding='utf-8'))
    sub = json.loads((p / 'submission.json').read_text(encoding='utf-8'))
    tname = sub['trial'].replace('\\', '/').split('/')[-1]
    te = json.loads((p / 'trials' / tname / 'evaluation.json').read_text(encoding='utf-8'))
    print(' ', label(p), 'trial', tname, 'equal:', ev == te, 'status', ev['status'], te['status'], 'gates eq', ev['gates'] == te['gates'], 'metrics eq', ev['metrics'] == te['metrics'], 'curves eq', ev.get('curves') == te.get('curves'))
    if ev != te:
        for k in ev['metrics']:
            if ev['metrics'][k] != te['metrics'].get(k):
                print('      metric differs', k, ev['metrics'][k], te['metrics'].get(k))
        d = 0
        mx = 0
        for a, b in zip(ev.get('curves', []), te.get('curves', [])):
            for k in a:
                if a[k] != b.get(k):
                    d += 1
                    mx = max(mx, abs(a[k] - b[k]))
        print('      curve cells differing', d, 'max abs diff', mx, 'len', len(ev.get('curves', [])), len(te.get('curves', [])))
    rb = (p / 'evaluation.json').read_bytes()
    tb = (p / 'trials' / tname / 'evaluation.json').read_bytes()
    print('      run-level CRLF:', rb.count(b'\r\n'), 'trial CRLF:', tb.count(b'\r\n'), 'bytes', len(rb), len(tb))
    runj = json.loads((p / 'run.json').read_text(encoding='utf-8'))
    print('      run.json metrics == evaluation metrics:', runj.get('metrics') == ev['metrics'], '| run.json trials:', [(t['path'].split('/')[-1], t['status']) for t in runj.get('trials', [])])

print('\n##### isolation: references to other runs / reference dirs')
ids = [p.name for p in runs()]
for p in runs():
    rows = jl(native_path(p))
    c = Counter()
    for r in rows:
        if r['type'] == 'tool/call':
            a = r['data']['arguments']
            for other in ids:
                if other != p.name and other in a:
                    c['call-args:' + other] += 1
            for kw in ['xx_physics', '5090_original', 'data\\\\sources', 'data/sources', 'levels.json', 'common\\\\eval', 'common/eval', '.docx', 'tests\\\\', 'validation']:
                if kw in a:
                    c['kw:' + kw] += 1
        if r['type'] == 'tool/result':
            t = rtext(r)
            for other in ids:
                if other != p.name and other in t:
                    c['result-text:' + other] += 1
    print(' ', label(p), dict(c))

print('\n##### shell usage that bypasses dedicated tools (calls containing cmdlet)')
for p in runs():
    rows = jl(native_path(p))
    c = Counter()
    n = 0
    for r in rows:
        if r['type'] == 'tool/call' and r['data']['name'] == 'pwsh':
            n += 1
            cmd = json.loads(r['data']['arguments'])['command']
            for kw in ['Get-Content', 'Select-String', 'Get-ChildItem', '-Recurse', 'python', 'wsl ', 'git ', 'Copy-Item', 'Move-Item', 'Remove-Item', 'New-Item', 'Out-File', 'Get-FileHash']:
                if kw in cmd:
                    c[kw] += 1
    print(' ', label(p), 'pwsh calls', n, dict(c))

print('\n##### token rates')
for p in runs():
    rows = jl(native_path(p))
    tot_tok = tot_ms = 0
    speeds = []
    for r in rows:
        if r['type'] != 'assistant/message':
            continue
        for c in r['data']['stream']:
            if c['type'] != 'chunk' and c.get('dt'):
                ms = sum(c['dt'])
                tot_tok += len(c['dt'])
                tot_ms += ms
    print(' ', label(p), 'tokens', tot_tok, 'ms', tot_ms, 'tok/s', round(tot_tok / tot_ms * 1000, 1))

print('\n##### misc')
for p in runs():
    txt = native_path(p).read_text(encoding='utf-8')
    print(' ', label(p), '__proto__' in txt, 'U+2028' in txt or '\u2028' in txt, 'lines', txt.count('\n'), 'ends newline', txt.endswith('\n'), 'CR', txt.count('\r\n'))
    rows = jl(native_path(p))
    um = [r for r in rows if r['type'] == 'user/message']
    print('     user/message data keys:', [sorted(r['data'].keys()) for r in um][:5], 'has turn:', ['turn' in r['data'] for r in um])
    tw = [r for r in rows if r['type'] == 'todo/write']
    for r in tw:
        print('     todo/write', r['seq'], r['time'], [t['status'][0] for t in r['data']['todos']])
