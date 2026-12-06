#!/usr/bin/env python3
"""Read-only schema & statistics inventory of the DSH GNC run archive.

Scratch exploration script: prints a long report to stdout. Nothing in the archive is executed.
"""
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
    rows = []
    with open(p, encoding='utf-8') as f:
        for line in f:
            if line.strip():
                rows.append(json.loads(line))
    return rows


def tname(v):
    if v is None:
        return 'null'
    if isinstance(v, bool):
        return 'bool'
    if isinstance(v, int):
        return 'int'
    if isinstance(v, float):
        return 'float'
    if isinstance(v, str):
        return 'str'
    if isinstance(v, list):
        return 'list'
    if isinstance(v, dict):
        return 'dict'
    return type(v).__name__


class Schema:
    def __init__(self):
        self.paths = {}
        self.n = 0

    def _slot(self, path):
        if path not in self.paths:
            self.paths[path] = {'n': 0, 'types': Counter(), 'ex': None, 'maxlen': 0, 'vals': Counter(), 'many': False}
        return self.paths[path]

    def add(self, obj):
        self.n += 1
        self._walk(obj, '')

    def _walk(self, v, path):
        s = self._slot(path or '$')
        s['n'] += 1
        s['types'][tname(v)] += 1
        if isinstance(v, dict):
            for k, x in v.items():
                self._walk(x, f'{path}.{k}' if path else k)
        elif isinstance(v, list):
            s['maxlen'] = max(s['maxlen'], len(v))
            for x in v:
                self._walk(x, path + '[]')
        else:
            if isinstance(v, str):
                s['maxlen'] = max(s['maxlen'], len(v))
            if s['ex'] is None and v not in (None, ''):
                s['ex'] = v
            if not s['many']:
                key = v if not isinstance(v, str) or len(v) <= 60 else None
                if key is None:
                    s['many'] = True
                    s['vals'].clear()
                else:
                    s['vals'][key] += 1
                    if len(s['vals']) > 14:
                        s['many'] = True
                        s['vals'].clear()

    def dump(self, title):
        print(f'\n--- schema: {title}  (records={self.n}) ---')
        for path in sorted(self.paths):
            s = self.paths[path]
            types = '|'.join(f'{k}' for k, _ in s['types'].most_common())
            ex = s['ex']
            if isinstance(ex, str):
                ex = ex.replace('\n', '\\n')
                if len(ex) > 70:
                    ex = ex[:70] + '…'
            extra = ''
            if s['maxlen']:
                extra += f' maxlen={s["maxlen"]}'
            if s['vals'] and not s['many'] and len(s['vals']) <= 14 and 'dict' not in s['types'] and 'list' not in s['types']:
                extra += ' vals=' + json.dumps({str(k): c for k, c in s['vals'].most_common()}, ensure_ascii=False)
            print(f'  {path:<70} {types:<16} n={s["n"]:<6}{extra}  ex={ex!r}')


def runs():
    return sorted(p for p in BASE.glob('deepseek-*') if p.is_dir())


def label(p):
    return 'Baseline' if 'baseline' in p.name else p.name.split('-')[1].upper()


def native_path(p):
    return next(p.glob('native/**/session.v4.jsonl'))


# ----------------------------------------------------------------------------
def section_files():
    print('\n================ FILE INVENTORY ================')
    allf = [f for f in BASE.rglob('*') if f.is_file()]
    print('total files under unpacked dir:', len(allf), 'bytes:', sum(f.stat().st_size for f in allf))
    for z in (ROOT / 'data').glob('*.zip'):
        print('zip:', z.name, z.stat().st_size)
    ext_all = Counter()
    hashes = defaultdict(list)
    for p in runs():
        files = [f for f in p.rglob('*') if f.is_file()]
        print(f'\n## {p.name}: files={len(files)} bytes={sum(f.stat().st_size for f in files)}')
        top = defaultdict(lambda: [0, 0])
        for f in files:
            rel = f.relative_to(p)
            k = rel.parts[0] if len(rel.parts) > 1 else '(root) ' + rel.name
            top[k][0] += 1
            top[k][1] += f.stat().st_size
        for k in sorted(top):
            print(f'   {k:<48} files={top[k][0]:<5} bytes={top[k][1]}')
        ext = Counter()
        for f in files:
            ext[f.suffix.lower() or '(none)'] += 1
            ext_all[f.suffix.lower() or '(none)'] += 1
        print('   ext:', dict(ext.most_common()))
        big = sorted(files, key=lambda f: -f.stat().st_size)[:8]
        for f in big:
            print(f'   big: {f.stat().st_size:>10}  {f.relative_to(p)}')
        for f in files:
            if f.stat().st_size < 3_000_000:
                hashes[hashlib.sha256(f.read_bytes()).hexdigest()].append(f)
        # trials listing
        for t in sorted((p / 'trials').iterdir()) if (p / 'trials').exists() else []:
            sub = sorted(x.name for x in t.iterdir())
            n = sum(1 for x in t.rglob('*') if x.is_file())
            print(f'   trial {t.name}: entries={sub} files={n}')
    print('\next overall:', dict(ext_all.most_common()))
    uniq_bytes = sum(v[0].stat().st_size for v in hashes.values())
    tot_bytes = sum(f.stat().st_size for v in hashes.values() for f in v)
    print(f'content dedupe (<3MB files): files={sum(len(v) for v in hashes.values())} unique={len(hashes)} bytes={tot_bytes} unique_bytes={uniq_bytes}')
    # binary detection
    nontext = Counter()
    textbytes = 0
    for h, v in hashes.items():
        b = v[0].read_bytes()
        try:
            b.decode('utf-8')
            textbytes += len(b)
        except UnicodeDecodeError:
            nontext[v[0].suffix.lower() or '(none)'] += 1
    print('unique utf8-text bytes:', textbytes, ' non-utf8 unique files by ext:', dict(nontext))
    # which relative paths differ across snapshots
    print('\n## files that vary across design snapshots (by relative path inside candidate/design/dev)')
    for p in runs():
        snaps = {}
        for name, root in [('candidate', p / 'candidate'), ('dev', p / 'dev')] + [
            ('trial:' + t.name, (t / 'design') if (t / 'design').exists() else t) for t in sorted((p / 'trials').iterdir())]:
            if root.exists():
                snaps[name] = {str(f.relative_to(root)): hashlib.sha256(f.read_bytes()).hexdigest()
                               for f in root.rglob('*') if f.is_file() and f.stat().st_size < 3_000_000}
        allpaths = set().union(*[set(s) for s in snaps.values()]) if snaps else set()
        vary = []
        for rp in sorted(allpaths):
            hs = [s.get(rp) for s in snaps.values()]
            if len(set(hs)) > 1:
                vary.append((rp, ['-' if h is None else h[:6] for h in hs]))
        print(f'\n{p.name}: snapshots={list(snaps)} sizes={[len(s) for s in snaps.values()]} varying_paths={len(vary)}')
        for rp, hs in vary[:80]:
            print('   ', rp, hs)
        if len(vary) > 80:
            print('    ... +', len(vary) - 80)


# ----------------------------------------------------------------------------
def section_native_schema():
    print('\n================ NATIVE SESSION SCHEMA ================')
    by_type = defaultdict(Schema)
    arg_schema = defaultdict(Schema)
    counts = {}
    for p in runs():
        rows = jl(native_path(p))
        counts[label(p)] = Counter(r['type'] for r in rows)
        for r in rows:
            by_type[r['type']].add(r)
            if r['type'] == 'tool/call':
                try:
                    arg_schema[r['data']['name']].add(json.loads(r['data']['arguments']))
                except Exception as e:  # noqa
                    print('ARG PARSE FAIL', label(p), r['seq'], e)
    types = sorted(by_type)
    print('type counts per run:')
    labs = list(counts)
    print('  ' + f'{"type":<44}' + ''.join(f'{x:>10}' for x in labs))
    for t in types:
        print('  ' + f'{t:<44}' + ''.join(f'{counts[x].get(t, 0):>10}' for x in labs))
    for t in types:
        by_type[t].dump(t)
    for t in sorted(arg_schema):
        arg_schema[t].dump('tool/call arguments (parsed) for tool=' + t)


def section_events_schema():
    print('\n================ events.jsonl SCHEMA ================')
    by_type = defaultdict(Schema)
    for p in runs():
        for r in jl(p / 'events.jsonl'):
            key = r['type'] + (':' + r['phase'] if r['type'] == 'status' else '')
            by_type[key].add(r)
    for t in sorted(by_type):
        by_type[t].dump(t)


# ----------------------------------------------------------------------------
def section_misc():
    print('\n================ MISC RECORDS ================')
    for p in runs():
        rows = jl(native_path(p))
        print(f'\n##### {label(p)}  rows={len(rows)}')
        print('session header:', json.dumps(rows[0], ensure_ascii=False))
        for r in rows:
            t = r['type']
            if t in ('permission/preset', 'sandbox/mode', 'approval/policy', 'request/context', 'session/title', 'turn/start', 'turn/end', 'todo/write'):
                print(' ', t, r.get('seq'), json.dumps(r['data'], ensure_ascii=False)[:1500])
            if t == 'agent/inbox/spliced':
                d = r['data']
                print('  inbox seq', r['seq'], {k: v for k, v in d.items() if k != 'inserted'}, 'inserted=', len(d.get('inserted', [])))
                for m in d.get('inserted', []):
                    txt = ''.join(b.get('text', '') for b in m.get('content', []))
                    print('     ', m.get('role'), m.get('source'), repr(txt[:300]))
            if t == 'user/message':
                d = r['data']
                txt = ''.join(b.get('text', '') for b in d.get('content', []))
                src = d.get('source', {})
                print('  user/message seq', r['seq'], 'source.kind=', src.get('kind'), 'form=', src.get('form'), 'chars=', len(txt), 'keys=', sorted(d), 'srckeys=', sorted(src))
                print('       ', repr(txt[:260]))
            if t == 'system/message':
                txt = ''.join(b.get('text', '') for b in r['data']['message']['content'])
                print('  system/message chars=', len(txt), 'sha=', hashlib.sha256(txt.encode()).hexdigest()[:12])
            if t == 'request/header':
                h = r['data']['header']
                print('  request/header reason=', r['data'].get('reason'), 'config=', h.get('config'), 'adapterDefaults=', h.get('adapterDefaults'),
                      'tools=', [x['name'] for x in h.get('tools', [])], 'chars=', len(json.dumps(h, ensure_ascii=False)))
            if t == 'session/title-llm-request':
                print('  title-llm-request keys', sorted(r['data']))
        # extra top-level keys
        tk = Counter()
        for r in rows:
            for k in r:
                tk[k] += 1
        print('  top-level keys:', dict(tk))
        so = Counter((r['type'], r.get('surfaceOp')) for r in rows if 'surfaceOp' in r)
        print('  surfaceOp:', dict(so))
        se = Counter(r['type'] for r in rows if 'sourceEventSeqs' in r)
        print('  sourceEventSeqs on:', dict(se))
        da = [r for r in rows if r['type'] == 'session-log-deepseek/delivery-accepted']
        print('  delivery-accepted example:', json.dumps(da[0]['data']), 'n=', len(da))


# ----------------------------------------------------------------------------
def section_stream():
    print('\n================ STREAM / TIMING ================')
    for p in runs():
        rows = jl(native_path(p))
        lab = label(p)
        t0 = next(r['time'] for r in rows if r['type'] == 'turn/start')
        tend = next(r['time'] for r in rows if r['type'] == 'turn/end')
        created = rows[0]['createdAt']
        print(f'\n##### {lab}: createdAt={created} first.time={rows[1]["time"]} turn/start={t0} turn/end={tend} dur={(tend - t0) / 1000:.1f}s last.time={rows[-1]["time"]}')
        chunk_types = Counter()
        sub_types = Counter()
        finish = Counter()
        mism = 0
        blk = Counter()
        tot = defaultdict(float)
        ntok = Counter()
        ttft = []
        gaps = []
        steps = {}
        for r in rows:
            if r['type'] == 'step/start':
                steps[r['data']['step']] = {'start': r['time']}
            if r['type'] == 'step/end':
                steps[r['data']['step']]['end'] = r['time']
            if r['type'] != 'assistant/message':
                continue
            d = r['data']
            st = d.get('stream', [])
            content = d['message']['content']
            for b in content:
                blk[b['type']] += 1
            step = steps[d['step']]
            step['msg'] = r['time']
            first = st[0]['time'] if st and 'time' in st[0] else None
            if first is not None:
                ttft.append((first - step['start']) / 1000)
            cur = {}
            texts = defaultdict(list)
            for c in st:
                chunk_types[c['type']] += 1
                if c['type'] == 'chunk':
                    ch = c['chunk']
                    sub_types[ch['type']] += 1
                    if ch['type'] == 'block-start':
                        cur[ch['index']] = (ch['blockType'], c['time'])
                    elif ch['type'] == 'block-end':
                        bt, ts = cur[ch['index']]
                        tot[bt] += (c['time'] - ts) / 1000
                        blkc = ch['block']
                        full = blkc.get('text') if bt in ('reasoning', 'text') else blkc.get('arguments')
                        joined = ''.join(texts[ch['index']])
                        if full != joined:
                            mism += 1
                            if mism <= 3:
                                print('   MISMATCH', lab, r['seq'], bt, repr(full[:80]), '|', repr(joined[:80]))
                    elif ch['type'] == 'finish':
                        finish[json.dumps(ch.get('reason'))] += 1
                else:
                    key = 'texts' if 'texts' in c else 'args'
                    arr = c.get(key, [])
                    texts[c['index']].extend(arr)
                    ntok[c['type']] += len(arr)
                    # dt length relation
                    gaps.append(len(arr) - len(c.get('dt', [])))
        print('  stream item types:', dict(chunk_types))
        print('  chunk subtypes:', dict(sub_types))
        print('  finish reasons:', dict(finish))
        print('  content block types:', dict(blk))
        print('  block text != joined stream chunks:', mism)
        print('  len(texts)-len(dt) distribution:', dict(Counter(gaps)))
        print('  streamed chunk counts:', dict(ntok))
        print('  stream seconds by block type:', {k: round(v, 1) for k, v in tot.items()})
        if ttft:
            s = sorted(ttft)
            print(f'  step/start→first stream item: median={s[len(s) // 2]:.2f}s p90={s[int(len(s) * .9)]:.2f}s max={s[-1]:.2f}s sum={sum(s):.1f}s')
        gen = [(v['msg'] - v['start']) / 1000 for v in steps.values() if 'msg' in v]
        tool = [(v['end'] - v['msg']) / 1000 for v in steps.values() if 'msg' in v and 'end' in v]
        idle = []
        ks = sorted(steps)
        for a, b in zip(ks, ks[1:]):
            idle.append((steps[b]['start'] - steps[a]['end']) / 1000)
        print(f'  sum(step start→assistant msg)={sum(gen):.1f}s  sum(assistant msg→step end)={sum(tool):.1f}s  sum(step end→next step start)={sum(idle):.1f}s max idle={max(idle) if idle else 0:.1f}s')
        print('  before turn/start:', (t0 - rows[1]['time']) / 1000, 's; steps', len(steps))
        # top slowest steps
        slow = sorted(((v['end'] - v['start']) / 1000, k) for k, v in steps.items() if 'end' in v)[-6:]
        print('  slowest steps (s, step):', [(round(a, 1), b) for a, b in slow])


# ----------------------------------------------------------------------------
def section_tools():
    print('\n================ TOOLS ================')
    for p in runs():
        rows = jl(native_path(p))
        lab = label(p)
        res = {r['data']['message']['toolCallId']: r for r in rows if r['type'] == 'tool/result'}
        calls = [r for r in rows if r['type'] == 'tool/call']
        print(f'\n##### {lab}: calls={len(calls)}')
        per = defaultdict(lambda: {'n': 0, 'dur': 0.0, 'chars': 0, 'argchars': 0, 'err': 0, 'maxdur': 0.0})
        blocks = Counter()
        par = Counter()
        bystep = Counter(c['data']['step'] for c in calls)
        par.update(bystep.values())
        exit_codes = Counter()
        bg = []
        trunc = 0
        for c in calls:
            d = c['data']
            r = res[d['callId']]
            m = r['data']['message']
            for b in m['content']:
                blocks[b['type']] += 1
            txt = ''.join(b.get('text', '') for b in m['content'])
            a = per[d['name']]
            a['n'] += 1
            dur = (r['time'] - c['time']) / 1000
            a['dur'] += dur
            a['maxdur'] = max(a['maxdur'], dur)
            a['chars'] += len(txt)
            a['argchars'] += len(d['arguments'])
            a['err'] += bool(m.get('isError'))
            mm = re.search(r'\[exit code:\s*(-?\d+)\]', txt)
            if mm:
                exit_codes[(d['name'], int(mm.group(1)))] += 1
            args = json.loads(d['arguments'])
            if args.get('run_in_background') or d['name'] in ('job_output', 'job_kill', 'job_list'):
                bg.append((d['step'], c['seq'], d['name'], json.dumps(args, ensure_ascii=False)[:200], repr(txt[:300])))
            if 'truncat' in txt.lower() or 'saved to' in txt.lower():
                trunc += 1
        for k, a in sorted(per.items(), key=lambda kv: -kv[1]['n']):
            print(f'   {k:<12} n={a["n"]:<4} sum_dur={a["dur"]:>8.1f}s max_dur={a["maxdur"]:>7.1f}s result_chars={a["chars"]:>9} arg_chars={a["argchars"]:>8} isError={a["err"]}')
        print('   result content block types:', dict(blocks))
        print('   tool calls per step distribution (n_calls: n_steps):', dict(sorted(par.items())), ' steps without calls:', sum(1 for r in rows if r['type'] == 'assistant/message') - len(bystep))
        print('   exit codes:', {f'{k[0]}:{k[1]}': v for k, v in exit_codes.items()})
        print('   results mentioning truncation/saved-to:', trunc)
        for b in bg:
            print('   BG', b)
        # errors
        for c in calls:
            d = c['data']
            m = res[d['callId']]['data']['message']
            if m.get('isError'):
                txt = ''.join(b.get('text', '') for b in m['content'])
                print('   ERR step', d['step'], d['name'], repr(d['arguments'][:160]), '->', repr(txt[:240]))
        # extra keys on results
        rk = Counter()
        for r in res.values():
            for k in r['data']:
                rk['data.' + k] += 1
            for k in r['data']['message']:
                rk['msg.' + k] += 1
        print('   result keys:', dict(rk))
        # ordering: are tool calls of a step emitted before results; interleaving
        order_issue = 0
        for c in calls:
            if res[c['data']['callId']]['seq'] < c['seq']:
                order_issue += 1
        print('   results before calls:', order_issue)
        # trial commands
        for c in calls:
            d = c['data']
            if d['name'] != 'pwsh':
                continue
            cmd = json.loads(d['arguments']).get('command', '')
            if re.search(r'(difficulty_trial|trial)\.py', cmd) or 'evaluate' in cmd or '42' in cmd and ('build' in cmd.lower() or 'case' in cmd.lower()):
                r = res[d['callId']]
                txt = ''.join(b.get('text', '') for b in r['data']['message']['content'])
                print(f'   SIM? step={d["step"]} seq={c["seq"]} dur={(r["time"] - c["time"]) / 1000:.1f}s cmd={cmd[:230]!r} -> tail={txt[-160:]!r}')


# ----------------------------------------------------------------------------
def section_compare():
    print('\n================ native vs events.jsonl ================')
    for p in runs():
        ns = jl(native_path(p))
        es = jl(p / 'events.jsonl')
        lab = label(p)
        print(f'\n##### {lab}: native={len(ns)} events={len(es)}')
        # thinking/text/tool sequences
        n_seq = []
        for r in ns:
            if r['type'] == 'assistant/message':
                for b in r['data']['message']['content']:
                    if b['type'] == 'reasoning':
                        n_seq.append(('thinking', b['text']))
                    elif b['type'] == 'text':
                        n_seq.append(('text', b['text']))
                    elif b['type'] == 'tool-call':
                        n_seq.append(('tool_call', b['id']))
            elif r['type'] == 'tool/result':
                n_seq.append(('tool_result', r['data']['message']['toolCallId']))
        e_seq = []
        for r in es:
            if r['type'] == 'thinking':
                e_seq.append(('thinking', r['text']))
            elif r['type'] == 'text':
                e_seq.append(('text', r['text']))
            elif r['type'] == 'tool_call':
                e_seq.append(('tool_call', r['callId']))
            elif r['type'] == 'tool_result':
                e_seq.append(('tool_result', r['callId']))
        print('  same kind sequence:', [k for k, _ in n_seq] == [k for k, _ in e_seq], len(n_seq), len(e_seq))
        diffs = [(i, a[0], b[0]) for i, (a, b) in enumerate(zip(n_seq, e_seq)) if a != b]
        print('  differing items:', len(diffs), diffs[:5])
        if diffs:
            i = diffs[0][0]
            print('    native:', repr(str(n_seq[i][1])[:200]))
            print('    events:', repr(str(e_seq[i][1])[:200]))
        # result text equality
        nres = {r['data']['message']['toolCallId']: ''.join(b.get('text', '') for b in r['data']['message']['content']) for r in ns if r['type'] == 'tool/result'}
        eres = {r['callId']: r for r in es if r['type'] == 'tool_result'}
        neq = 0
        rtypes = Counter()
        est = Counter()
        for k, v in nres.items():
            er = eres[k]
            rtypes[tname(er.get('result'))] += 1
            est[er.get('status')] += 1
            if er.get('result') != v:
                neq += 1
                if neq <= 2:
                    print('    RESULT DIFF', k, len(v), len(str(er.get('result'))), repr(v[:120]), '|', repr(str(er.get('result'))[:120]))
        print('  result text unequal:', neq, 'event result types:', dict(rtypes), 'status:', dict(est))
        # args
        ncall = {r['data']['callId']: json.loads(r['data']['arguments']) for r in ns if r['type'] == 'tool/call'}
        for r in es:
            if r['type'] == 'tool_call' and ncall[r['callId']] != r['input']:
                a, b = ncall[r['callId']], r['input']
                for k in set(a) | set(b):
                    if a.get(k) != b.get(k):
                        print('    ARG DIFF', r['tool'], k, len(str(a.get(k))), len(str(b.get(k))), repr(str(b.get(k))[-80:]))
        # usage equality
        nu = [r['data'].get('usage') for r in ns if r['type'] == 'assistant/message']
        eu = [r.get('usage') for r in es if r['type'] == 'status' and r['phase'] == 'step_end']
        print('  usage equal:', nu == eu)
        fin = [r for r in es if r['type'] == 'final']
        print('  final keys:', [sorted(r) for r in fin])
        # tool call ids unique? duplicates across steps
        ids = [r['data']['callId'] for r in ns if r['type'] == 'tool/call']
        print('  callIds unique:', len(ids) == len(set(ids)))


# ----------------------------------------------------------------------------
def section_trials():
    print('\n================ TRIALS / EVALUATIONS ================')
    for p in runs():
        lab = label(p)
        print(f'\n##### {lab}')
        ev = json.loads((p / 'evaluation.json').read_text(encoding='utf-8'))
        print('  run evaluation keys:', sorted(ev), 'status', ev.get('status'), 'gates', len(ev.get('gates', {})), 'curves', len(ev.get('curves', [])), 'curve keys', sorted(ev['curves'][0]) if ev.get('curves') else None)
        print('  metrics keys:', sorted(ev.get('metrics', {})))
        run = json.loads((p / 'run.json').read_text(encoding='utf-8'))
        print('  run.json keys:', sorted(run))
        print('  run.json scalar:', {k: v for k, v in run.items() if not isinstance(v, (dict, list))})
        for t in sorted((p / 'trials').iterdir()):
            e = json.loads((t / 'evaluation.json').read_text(encoding='utf-8'))
            m = json.loads((t / 'manifest.json').read_text(encoding='utf-8'))
            failed = [k for k, v in e.get('gates', {}).items() if v is False]
            print(f'  trial {t.name}: status={e.get("status")} keys={sorted(e)} gates={len(e.get("gates", {}))} failed={failed} curves={len(e.get("curves", []))} manifest_keys={sorted(m)} elapsed={m.get("elapsed_wall_s")} started={m.get("started_unix")}')
            print('      curve keys:', sorted(e['curves'][0]) if e.get('curves') else None, ' same as run eval:', e == ev)
            for lg in ['build.log', 'run.log', 'error.log']:
                f = t / lg
                if f.exists():
                    txt = f.read_text(encoding='utf-8', errors='replace')
                    print(f'      {lg}: bytes={f.stat().st_size} lines={txt.count(chr(10))} head={txt[:100]!r}')
        for name in ['gains.json', 't02_recheck_evaluation.json', 'raw_verification_t02.json', 'integrity_check_t02.json', 'task.json', 'physics_facts.json', 'submission.json', 'archival_recovery.json']:
            f = p / name
            if f.exists():
                txt = f.read_text(encoding='utf-8')
                print(f'  {name}: bytes={len(txt)} head={txt[:300]!r}')
        for name in ['prompt.md', 'report.md', 'requirements.md', '任务方案_文档正文提取.txt', 'stderr.log']:
            f = p / name
            if f.exists():
                txt = f.read_text(encoding='utf-8', errors='replace')
                print(f'  {name}: chars={len(txt)} lines={txt.count(chr(10))}')


SECTIONS = {
    'files': section_files,
    'native': section_native_schema,
    'events': section_events_schema,
    'misc': section_misc,
    'stream': section_stream,
    'tools': section_tools,
    'compare': section_compare,
    'trials': section_trials,
}

if __name__ == '__main__':
    todo = list(SECTIONS) if SECTION == 'all' else SECTION.split(',')
    for s in todo:
        SECTIONS[s]()
