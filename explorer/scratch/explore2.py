#!/usr/bin/env python3
"""Second-round read-only exploration (scratch)."""
import hashlib
import json
import re
import sys
import zipfile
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


def s_diffs():
    print('\n====== meta structure by tool ======')
    for p in runs():
        rows = jl(native_path(p))
        calls = {r['data']['callId']: r for r in rows if r['type'] == 'tool/call'}
        metakeys = defaultdict(Counter)
        ndiff = Counter()
        shown = Counter()
        for r in rows:
            if r['type'] != 'tool/result':
                continue
            c = calls[r['data']['message']['toolCallId']]
            name = c['data']['name']
            meta = r['data'].get('meta')
            metakeys[name][tuple(sorted(meta)) if meta else None] += 1
            if meta and 'diffs' in meta:
                ndiff[(name, meta.get('operation'), len(meta['diffs']))] += 1
                key = (name, meta.get('operation'))
                if shown[key] < 1 and label(p) in ('L3', 'Baseline'):
                    shown[key] += 1
                    args = json.loads(c['data']['arguments'])
                    print(f'  EX {label(p)} step={c["data"]["step"]} {name} op={meta.get("operation")} diffs={len(meta["diffs"])} path={args.get("file_path")}')
                    print('     result text:', short(rtext(r), 200))
                    for d in meta['diffs'][:2]:
                        print('     diff.path', d['path'], 'old', len(d['oldText']), 'new', len(d['newText']))
                        print('       old:', short(d['oldText'], 220))
                        print('       new:', short(d['newText'], 220))
                    if name == 'edit':
                        print('     arg old_string:', short(args['old_string'], 200))
                        print('     arg new_string:', short(args['new_string'], 200))
                        print('     replace_all:', args.get('replace_all'))
                    else:
                        print('     arg content len:', len(args['content']))
        print(f'\n## {label(p)}')
        for name, c in metakeys.items():
            print('   ', name, dict(c))
        print('    diffs (tool, op, n):', dict(ndiff))
    # read meta example
    p = runs()[0]
    rows = jl(native_path(p))
    for r in rows:
        if r['type'] == 'tool/result' and r['data'].get('meta', {}).get('lines'):
            m = r['data']['meta']
            print('\n read meta ex:', {k: (v if not isinstance(v, list) else f'list[{len(v)}]') for k, v in m.items()}, m['lines'][:2])
            print('  text head:', short(rtext(r), 200))
            print('  text tail:', short(rtext(r)[-120:], 200))
            break
    for r in rows:
        m = r['data'].get('meta') if r['type'] == 'tool/result' else None
        if m and m.get('shape'):
            print('\n grep/glob meta ex:', json.dumps(m, ensure_ascii=False)[:600])
            print('  text head:', short(rtext(r), 300))
            break


def s_vary():
    print('\n====== non-build varying paths across snapshots ======')
    for p in runs():
        snaps = {}
        roots = [('candidate', p / 'candidate'), ('dev', p / 'dev')] + [
            ('trial:' + t.name, (t / 'design') if (t / 'design').exists() else t) for t in sorted((p / 'trials').iterdir())]
        for name, root in roots:
            if root.exists():
                snaps[name] = {str(f.relative_to(root)): hashlib.sha256(f.read_bytes()).hexdigest()
                               for f in root.rglob('*') if f.is_file()}
        allp = set().union(*[set(s) for s in snaps.values()])
        print(f'\n## {label(p)} snapshots={list(snaps)}')
        cnt = Counter()
        for rp in sorted(allp):
            hs = [s.get(rp) for s in snaps.values()]
            if len(set(hs)) > 1:
                top = '/'.join(rp.split('/')[:3]) if 'build' in rp else None
                if top:
                    cnt[top] += 1
                    continue
                print('   ', rp, ['-' if h is None else h[:6] for h in hs])
        print('    (build dirs varying):', dict(cnt))


def s_bytes():
    print('\n====== unique bytes by ext / area ======')
    seen = {}
    by_ext = defaultdict(lambda: [0, 0, 0, 0])
    by_area = defaultdict(lambda: [0, 0, 0, 0])
    for f in sorted(BASE.rglob('*')):
        if not f.is_file():
            continue
        b = f.read_bytes()
        h = hashlib.sha256(b).hexdigest()
        rel = f.relative_to(BASE)
        ext = f.suffix.lower() or '(none)'
        parts = rel.parts
        if 'build' in parts:
            area = 'build'
        elif 'native' in parts:
            area = 'native'
        elif 'InOut' in parts:
            area = 'InOut'
        elif 'TaskAlgorithms' in parts:
            area = 'TaskAlgorithms'
        elif 'v2_mini' in parts:
            area = 'v2_mini/' + (parts[parts.index('v2_mini') + 1] if len(parts) > parts.index('v2_mini') + 2 else '(file)')
        elif 'harness_snapshot' in parts:
            area = 'harness_snapshot'
        elif len(parts) == 2:
            area = 'run-root:' + (ext if ext != '.jsonl' else 'events.jsonl')
        elif 'trials' in parts:
            area = 'trial-root'
        else:
            area = 'other:' + (parts[1] if len(parts) > 1 else parts[0])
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
            print(f'   {k:<34} {v[0]:>5} {v[1]:>10} {v[2]:>5} {v[3]:>10}')
    print(' total unique', len(seen))


def s_zip():
    print('\n====== zip vs dir ======')
    z = next((ROOT / 'data').glob('*.zip'))
    with zipfile.ZipFile(z) as zf:
        infos = [i for i in zf.infolist() if not i.is_dir()]
        print(' zip entries:', len(infos), 'uncompressed:', sum(i.file_size for i in infos))
        names = {}
        for i in infos:
            n = i.filename
            try:
                n = n.encode('cp437').decode('utf-8')
            except Exception:
                try:
                    n = n.encode('cp437').decode('gbk')
                except Exception:
                    pass
            names[n] = i
        print(' sample names:', list(names)[:3])
        disk = {str(f.relative_to(BASE.parent)): f for f in BASE.rglob('*') if f.is_file()}
        zs = set(names)
        ds = set(disk)
        print(' only in zip:', len(zs - ds), sorted(zs - ds)[:8])
        print(' only on disk:', len(ds - zs), sorted(ds - zs)[:8])
        diff = 0
        import zlib
        for n in zs & ds:
            if zlib.crc32(disk[n].read_bytes()) & 0xffffffff != names[n].CRC:
                diff += 1
        print(' common:', len(zs & ds), 'crc mismatches:', diff)


def s_pptx():
    print('\n====== pptx text ======')
    z = next((ROOT / 'doc').glob('*.pptx'))
    with zipfile.ZipFile(z) as zf:
        slides = sorted((n for n in zf.namelist() if re.match(r'ppt/slides/slide\d+\.xml$', n)), key=lambda n: int(re.findall(r'\d+', n)[-1]))
        for n in slides:
            xml = zf.read(n).decode('utf-8')
            paras = re.findall(r'<a:p>(.*?)</a:p>', xml, flags=re.S)
            lines = []
            for para in paras:
                t = ''.join(re.findall(r'<a:t>(.*?)</a:t>', para, flags=re.S))
                if t.strip():
                    lines.append(t.strip())
            print(f'\n--- {n} ---')
            for line in lines:
                print('  ', line)


def s_stream():
    print('\n====== stream monotonic / tokens / hidden reasoning ======')
    for p in runs():
        rows = jl(native_path(p))
        lab = label(p)
        nonmono = 0
        out_tok = vis_chars = 0
        rs_tok = 0
        empties = []
        ratio = []
        langs = Counter()
        rlen = []
        for r in rows:
            if r['type'] != 'assistant/message':
                continue
            d = r['data']
            last = None
            ntok = 0
            for c in d['stream']:
                t = c.get('time', c.get('time0'))
                if last is not None and t < last:
                    nonmono += 1
                last = t
                if c['type'] != 'chunk':
                    ntok += len(c.get('texts', c.get('args', [])))
            content = d['message']['content']
            chars = sum(len(b.get('text', '') or b.get('arguments', '')) for b in content)
            reasoning = ''.join(b['text'] for b in content if b['type'] == 'reasoning')
            rlen.append(len(reasoning))
            u = d['usage']
            out_tok += u['outputTokens']
            vis_chars += chars
            rs_tok += ntok
            ratio.append((u['outputTokens'], ntok, chars, len(reasoning), d['step']))
            if reasoning:
                cjk = sum(1 for ch in reasoning if '\u4e00' <= ch <= '\u9fff')
                langs['zh' if cjk > len(reasoning) * 0.2 else 'en'] += 1
            else:
                empties.append((d['step'], u['outputTokens'], ntok))
        print(f'\n## {lab}: nonmonotonic stream times={nonmono} outputTokens={out_tok} streamed_chunks={rs_tok} visible_chars={vis_chars}')
        print('   reasoning language:', dict(langs), 'empty reasoning steps:', len(empties))
        print('   empty-reasoning (step, outputTokens, streamed chunks) first 12:', empties[:12])
        big = sorted(((o - n, o, n, c, s) for o, n, c, rl, s in ratio), reverse=True)[:5]
        print('   largest outputTokens - streamedChunks (diff, out, chunks, chars, step):', big)
        d = [o - n for o, n, c, rl, s in ratio]
        print('   sum(out - chunks)=', sum(d), 'min', min(d), 'max', max(d))
        rl = sorted(rlen)
        print('   reasoning chars: total', sum(rl), 'median', rl[len(rl) // 2], 'max', rl[-1])


def s_context():
    print('\n====== context growth attribution ======')
    for p in runs():
        rows = jl(native_path(p))
        lab = label(p)
        msgs = [r for r in rows if r['type'] == 'assistant/message']
        res_by_step = defaultdict(int)
        res_cjk = defaultdict(int)
        calls = {r['data']['callId']: r for r in rows if r['type'] == 'tool/call'}
        for r in rows:
            if r['type'] == 'tool/result':
                t = rtext(r)
                res_by_step[r['data']['step']] += len(t)
        ctx = [(m['data']['step'], m['data']['usage']['inputTokens'] + m['data']['usage']['cacheReadTokens'], m['data']['usage']) for m in msgs]
        X = []
        Y = []
        neg = 0
        for (s0, c0, u0), (s1, c1, u1) in zip(ctx, ctx[1:]):
            dy = c1 - c0
            if dy < 0:
                neg += 1
            X.append((u0['outputTokens'], res_by_step[s0]))
            Y.append(dy)
        # least squares for dy = a*out + b*chars
        import math
        sxx = sum(a * a for a, b in X)
        sxy = sum(a * b for a, b in X)
        syy = sum(b * b for a, b in X)
        sx1 = sum(a * y for (a, b), y in zip(X, Y))
        sx2 = sum(b * y for (a, b), y in zip(X, Y))
        det = sxx * syy - sxy * sxy
        a = (sx1 * syy - sx2 * sxy) / det
        b = (sx2 * sxx - sx1 * sxy) / det
        resid = [y - (a * x1 + b * x2) for (x1, x2), y in zip(X, Y)]
        sst = sum((y - sum(Y) / len(Y)) ** 2 for y in Y)
        r2 = 1 - sum(e * e for e in resid) / sst
        print(f'\n## {lab}: steps={len(ctx)} first={ctx[0][1]} last={ctx[-1][1]} decreases={neg}')
        print(f'   fit Δctx = {a:.3f}*outputTokens + {b:.4f}*resultChars   R2={r2:.4f}  (chars/token≈{1 / b:.2f})')
        print('   sum Δctx', sum(Y), 'sum out', sum(x for x, _ in X), 'sum result chars', sum(c for _, c in X))
        worst = sorted(zip((abs(e) for e in resid), resid, Y, X, (s for s, _, _ in ctx)), reverse=True)[:4]
        print('   worst residuals (resid, dy, (out, chars), step):', [(round(r), y, x, s) for _, r, y, x, s in worst])
        cache = [(u['cacheReadTokens'], u['inputTokens']) for _, _, u in ctx]
        low = [(s, u['cacheReadTokens'], u['inputTokens']) for s, c, u in ctx if u['cacheReadTokens'] < 0.5 * c]
        print('   steps with cache hit < 50%:', low[:10], 'count', len(low))
        print('   cache multiple-of-64?', all(c % 64 == 0 for c, _ in cache), 'max uncached input:', max(i for _, i in cache))
        biggest = sorted(((len(rtext(r)), r['data']['step'], calls[r['data']['message']['toolCallId']]['data']['name']) for r in rows if r['type'] == 'tool/result'), reverse=True)[:5]
        print('   biggest results (chars, step, tool):', biggest)


def s_pwsh():
    print('\n====== pwsh taxonomy ======')
    heads = Counter()
    progs = Counter()
    samples = defaultdict(list)
    for p in runs():
        rows = jl(native_path(p))
        for r in rows:
            if r['type'] == 'tool/call' and r['data']['name'] == 'pwsh':
                cmd = json.loads(r['data']['arguments'])['command']
                c = cmd.strip()
                c2 = re.sub(r'^cd\s+[^;]+;\s*', '', c)
                c2 = re.sub(r"^\$\w+\s*=\s*[^;]+;\s*", '', c2)
                m = re.match(r"[@'\"\(\$]*([A-Za-z_\-\.]+)", c2)
                head = m.group(1) if m else c2[:12]
                heads[head] += 1
                for tok in re.findall(r'\b(python3?|wsl|Get-Content|Select-String|Get-ChildItem|Copy-Item|Remove-Item|New-Item|Get-FileHash|Test-Path|Set-Content|Out-File|Measure-Command|Get-Item|Get-Date|bash|make|gcc|git|Compare-Object|ConvertFrom-Json|Import-Csv|Move-Item|Start-Sleep|Get-Process|Stop-Process|Rename-Item|Add-Content|Select-Object|Where-Object|ForEach-Object|Sort-Object|Format-Table|Write-Output|echo|findstr|type|dir|ls|cat|head|tail|grep|sed|awk|ln|rm|mkdir|cp|time)\b', c):
                    progs[tok] += 1
                if len(samples[head]) < 2:
                    samples[head].append(short(c, 150))
    print(' heads:', dict(heads.most_common()))
    print(' progs:', dict(progs.most_common()))
    for h, s in samples.items():
        for x in s:
            print(f'   [{h}] {x}')


def s_paths():
    print('\n====== paths touched ======')
    for p in runs():
        rows = jl(native_path(p))
        lab = label(p)
        areas = Counter()
        files = defaultdict(Counter)
        exist = Counter()
        for r in rows:
            if r['type'] != 'tool/call':
                continue
            a = json.loads(r['data']['arguments'])
            fp = a.get('file_path') or a.get('path')
            if not fp:
                continue
            n = fp.replace('\\', '/')
            n = re.sub(r'^[A-Za-z]:/Codes/gnc-bench/?', '', n)
            files[n][r['data']['name']] += 1
            seg = n.split('/')
            area = '/'.join(seg[:3]) if seg[0] in ('runs', 'runtime', 'data') else '/'.join(seg[:2])
            areas[(area, r['data']['name'])] += 1
            if n.startswith('runs/'):
                local = BASE / n[len('runs/'):]
                exist[(r['data']['name'], local.exists())] += 1
        print(f'\n## {lab}: distinct paths={len(files)}')
        agg = defaultdict(Counter)
        for (area, tool), c in areas.items():
            agg[area][tool] += c
        for area, c in sorted(agg.items(), key=lambda kv: -sum(kv[1].values())):
            print(f'   {area:<50} {dict(c)}')
        print('   runs/* path exists in archive:', {f'{k[0]}:{k[1]}': v for k, v in exist.items()})
        rep = sorted(((sum(c.values()), n, dict(c)) for n, c in files.items()), reverse=True)[:8]
        for tot, n, c in rep:
            print('   top', tot, n, c)


def s_artifacts():
    print('\n====== run.json artifacts vs archive ======')
    for p in runs():
        run = json.loads((p / 'run.json').read_text(encoding='utf-8'))
        arts = run.get('artifacts_sha256', {})
        present = match = 0
        missing = Counter()
        mism = []
        for rel, h in arts.items():
            f = p / rel.replace('\\', '/')
            if f.exists():
                present += 1
                if hashlib.sha256(f.read_bytes()).hexdigest() == h:
                    match += 1
                else:
                    mism.append(rel)
            else:
                parts = rel.replace('\\', '/').split('/')
                missing['/'.join(parts[:3]) if parts[0] == 'trials' and len(parts) > 3 else rel if len(parts) == 1 else parts[0]] += 1
        print(f'\n## {label(p)}: listed={len(arts)} present={present} hash_match={match}')
        print('   mismatched:', mism)
        print('   missing by group:', dict(missing.most_common(12)))
        listed = {r.replace('\\', '/') for r in arts}
        extra = [str(f.relative_to(p)) for f in p.rglob('*') if f.is_file() and str(f.relative_to(p)) not in listed]
        ex = Counter(x.split('/')[0] if '/' in x else x for x in extra)
        print('   files in archive but not listed:', len(extra), dict(ex.most_common(12)))
        ph = run.get('protected_hashes', {})
        print('   protected_hashes:', len(ph))
        # manifest check
        for t in sorted((p / 'trials').iterdir()):
            m = json.loads((t / 'manifest.json').read_text(encoding='utf-8'))
            oh = m.get('output_hashes', {})
            ch = m.get('candidate_sha256', {})
            root = (t / 'design') if (t / 'design').exists() else t
            okc = sum(1 for rel, h in ch.items() if (root / rel).exists() and hashlib.sha256((root / rel).read_bytes()).hexdigest() == h)
            exc = sum(1 for rel in ch if (root / rel).exists())
            exo = sum(1 for rel in oh if (t / rel).exists())
            print(f'   trial {t.name}: output_hashes={len(oh)} present={exo}; candidate_sha256={len(ch)} present={exc} match={okc}')


def s_evals():
    print('\n====== evaluation JSON found in tool results ======')
    dec = json.JSONDecoder()
    for p in runs():
        rows = jl(native_path(p))
        calls = {r['data']['callId']: r for r in rows if r['type'] == 'tool/call'}
        print(f'\n## {label(p)}')
        for r in rows:
            if r['type'] != 'tool/result':
                continue
            t = rtext(r)
            if '"gates"' not in t:
                continue
            c = calls[r['data']['message']['toolCallId']]
            found = []
            i = 0
            while True:
                i = t.find('{', i)
                if i < 0:
                    break
                try:
                    obj, end = dec.raw_decode(t[i:])
                except Exception:
                    i += 1
                    continue
                if isinstance(obj, dict) and 'gates' in obj:
                    found.append(obj)
                    i += end
                else:
                    i += 1
            args = json.loads(c['data']['arguments'])
            desc = args.get('command') or args.get('file_path') or args.get('job_id') or ''
            print(f'   step={c["data"]["step"]:<4} {c["data"]["name"]:<10} parsed={len(found)} len={len(t)} :: {short(desc, 110)}')
            for o in found:
                failed = [k for k, v in o.get('gates', {}).items() if v is False]
                print(f'        status={o.get("status")} schema={o.get("schema")} gates={len(o.get("gates", {}))} failed={failed} curves={len(o.get("curves", []))}')


SECTIONS = {'diffs': s_diffs, 'vary': s_vary, 'bytes': s_bytes, 'zip': s_zip, 'pptx': s_pptx, 'stream': s_stream,
            'context': s_context, 'pwsh': s_pwsh, 'paths': s_paths, 'artifacts': s_artifacts, 'evals': s_evals}

if __name__ == '__main__':
    for s in (list(SECTIONS) if SECTION == 'all' else SECTION.split(',')):
        SECTIONS[s]()
