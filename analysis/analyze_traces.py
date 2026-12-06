"""Read-only analysis of the supplied archive; no archived code is executed.

Run from any directory with Python 3. Outputs are regenerated beside this script.
The canonical counting unit is a native tool/call, joined by (run, callId).
"""
from pathlib import Path
from collections import Counter
from datetime import datetime
import json
import re
import hashlib
import statistics

OUT = Path(__file__).resolve().parent
BASE = OUT.parent / 'data' / 'DSH数据_GNC运行'

def read_json(p):
    return json.loads(p.read_text(encoding='utf-8'))

def read_jsonl(p):
    return [json.loads(s) for s in p.read_text(encoding='utf-8').splitlines() if s.strip()]

def texts(message):
    return '\n'.join(b.get('text', '') for b in message.get('content', []) if b.get('type') == 'text')

def union_ms(intervals):
    end = None
    total = 0
    for a, b in sorted(intervals):
        total += max(0, b - max(a, end if end is not None else a))
        end = max(b, end if end is not None else b)
    return total

summary, calls_all, trials_all, steps_all, changes_all, development_evaluations = [], [], [], [], [], []
for p in sorted(BASE.glob('deepseek-*')):
    native = next(p.glob('native/**/session.v4.jsonl'))
    ns, es = read_jsonl(native), read_jsonl(p/'events.jsonl')
    run, ev = read_json(p/'run.json'), read_json(p/'evaluation.json')
    label = 'Baseline' if 'baseline' in p.name else run['level']
    seqs = [r['seq'] for r in ns if 'seq' in r]
    assert len(set(seqs)) == len(seqs)
    assert seqs == sorted(seqs)
    assert all(a.get('time', 0) <= b.get('time', 0) for a,b in zip(ns[1:],ns[2:]))
    nc = [r for r in ns if r['type'] == 'tool/call']
    nr = {r['data']['message']['toolCallId']: r for r in ns if r['type'] == 'tool/result'}
    ec = [r for r in es if r['type'] == 'tool_call']
    er = {r['callId']:r for r in es if r['type'] == 'tool_result'}
    assert len(nc) == len(nr) == len(ec) == len(er)
    assert [r['data']['callId'] for r in nc] == [r['callId'] for r in ec]
    argument_mismatches = []
    for a,b in zip(nc,ec):
        assert a['data']['name'] == b['tool']
        if json.loads(a['data']['arguments']) != b['input']:
            argument_mismatches.append(a['data']['callId'])
    start = next(r['time'] for r in ns if r['type'] == 'turn/start')
    end = next(r['time'] for r in ns if r['type'] == 'turn/end')
    starts = {r['data']['step']:r for r in ns if r['type']=='step/start'}
    ends = {r['data']['step']:r for r in ns if r['type']=='step/end'}
    messages = [r for r in ns if r['type']=='assistant/message']
    calls = []
    for c in nc:
        d = c['data']; args = json.loads(d['arguments']); result = nr[d['callId']]
        m = result['data']['message']; txt = texts(m)
        # Only explicit exit-code footer, never arbitrary 'error' words in source code.
        match = re.search(r'\[exit code:\s*(-?\d+)\]\s*$', txt)
        exit_code = int(match.group(1)) if match else None
        t = d['name']
        category = ('读取与搜索' if t in ['read','grep','glob'] else
                    '直接写入与编辑' if t in ['write','edit'] else
                    'Shell 命令' if t=='pwsh' else '后台结果轮询' if t=='job_output' else '技能与计划')
        call = dict(run=label, seq=c['seq'], result_seq=result['seq'], step=d['step'], call_id=d['callId'],
                    tool=t, category=category, start_s=(c['time']-start)/1000,
                    end_s=(result['time']-start)/1000, duration_s=(result['time']-c['time'])/1000,
                    is_error=m.get('isError',False), event_status=er[d['callId']].get('status'),
                    explicit_exit_code=exit_code, arguments=args,
                    result_chars=len(txt), result_excerpt=txt[:350], result_tail=txt[-650:])
        calls.append(call)
        command=args.get('command','')
        if 'from difficulty import evaluate' in command and '/dev/' in command:
            parsed=json.loads(txt)
            development_evaluations.append(dict(run=label,step=d['step'],call_seq=c['seq'],result_seq=result['seq'],
                source=str(native.relative_to(OUT.parent)),status=parsed['status'],
                failed_gates=[k for k,v in parsed.get('gates',{}).items() if v is False],
                metrics=parsed.get('metrics',{}),command=command))
    for r in messages:
        d = r['data']; u=d.get('usage',{}); step=d['step']
        assert u['totalTokens'] == u['inputTokens']+u['cacheReadTokens']+u['outputTokens']
        steps_all.append(dict(run=label, step=step, seq=r['seq'], elapsed_s=(r['time']-start)/1000,
                              input_tokens=u['inputTokens'], cached_tokens=u['cacheReadTokens'],
                              context_tokens=u['inputTokens']+u['cacheReadTokens'], output_tokens=u['outputTokens'],
                              response_wait_s=(r['time']-starts[step]['time'])/1000,
                              total_step_s=(ends[step]['time']-starts[step]['time'])/1000))
    trials=[]
    for f in sorted((p/'trials').glob('*/evaluation.json')):
        e=read_json(f); manifest=read_json(f.parent/'manifest.json')
        trial=dict(run=label, trial=f.parent.name,status=e['status'],gates=e['gates'],
                   failed_gates=[k for k,v in e['gates'].items() if v is False], metrics=e['metrics'],
                   elapsed_wall_s=manifest.get('elapsed_wall_s'), source=str(f.relative_to(OUT.parent)))
        trials.append(trial)
    # Compare preserved source/config snapshots, excluding build/generated artifacts.
    snapshots=[]
    for trial in trials:
        t=p/'trials'/trial['trial']; root=t/'design' if (t/'design').exists() else t
        files={}
        for f in root.rglob('*'):
            if not f.is_file(): continue
            rel=f.relative_to(root)
            if f.suffix not in ['.c','.h','.json']: continue
            if 'build' in rel.parts or 'TaskAlgorithms' in rel.parts or '.generated.' in f.name: continue
            if not ('src' in rel.parts or 'include' in rel.parts or 'config' in rel.parts or f.name in ['roles.json','gains.json']):continue
            files[str(rel)]=hashlib.sha256(f.read_bytes()).hexdigest()
        snapshots.append((trial['trial'],files))
    for (a,fa),(b,fb) in zip(snapshots,snapshots[1:]):
        changes_all.append(dict(run=label,from_trial=a,to_trial=b,
            changed=sorted(k for k in fa.keys() & fb.keys() if fa[k]!=fb[k]),
            added=sorted(fb.keys()-fa.keys()), removed=sorted(fa.keys()-fb.keys())))
    ss=[r for r in steps_all if r['run']==label]
    reasoning=[b.get('text','') for r in messages for b in r['data']['message']['content'] if b['type']=='reasoning']
    user=[r for r in ns if r['type']=='user/message']
    usage={k:sum(r['data'].get('usage',{}).get(k,0) for r in messages) for k in ['inputTokens','cacheReadTokens','outputTokens','totalTokens']}
    summary.append(dict(run=label,directory=p.name,native_source=str(native.relative_to(OUT.parent)),
        native_rows=len(ns),event_rows=len(es),native_types=dict(Counter(r['type'] for r in ns)),
        event_types=dict(Counter(r['type'] for r in es)), tool_counts=dict(Counter(c['tool'] for c in calls)),
        category_counts=dict(Counter(c['category'] for c in calls)),tool_calls=len(calls),steps=len(messages),
        user_records=len(user),turns=sum(r['type']=='turn/start' for r in ns),
        session_wall_s=(end-start)/1000,run_wall_s=(datetime.fromisoformat(run['finished_at'])-datetime.fromisoformat(run['started_at'])).total_seconds(),
        response_wait_s=sum(s['response_wait_s'] for s in ss),
        tool_span_union_s=union_ms([(c['start_s'],c['end_s']) for c in calls]),
        tool_duration_median_s=statistics.median(c['duration_s'] for c in calls),
        tool_is_error=sum(c['is_error'] for c in calls),
        explicit_nonzero_exit=sum(c['explicit_exit_code'] not in [None,0] for c in calls),
        nonzero_exit_but_not_error=sum(c['explicit_exit_code'] not in [None,0] and not c['is_error'] for c in calls),
        usage=usage,first_context=ss[0]['context_tokens'],last_context=ss[-1]['context_tokens'],max_context=max(s['context_tokens'] for s in ss),
        reasoning_blocks=len(reasoning),empty_reasoning_blocks=sum(not x for x in reasoning),
        formal_trials=len(trials), failed_formal_trials=sum(t['status']=='FAIL' for t in trials),
        final_status=ev['status'],gate_count=len(ev['gates']), final_metrics=ev['metrics'],
        curve_points=len(ev.get('curves',[])),archive_recovered=run.get('archive_recovered',False),
        dsh_exit_code=run.get('dsh_exit_code'),verified_call_id_order_match=True,
        simplified_argument_mismatches=argument_mismatches))
    calls_all.extend(calls);trials_all.extend(trials)

for name,obj in [('summary',summary),('calls',calls_all),('steps',steps_all),('trials',trials_all),('snapshot_changes',changes_all),('development_evaluations',development_evaluations)]:
    (OUT/f'{name}.json').write_text(json.dumps(obj,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps([{k:r[k] for k in ['run','native_rows','event_rows','steps','tool_calls','session_wall_s','tool_is_error','explicit_nonzero_exit','nonzero_exit_but_not_error','first_context','last_context','formal_trials','failed_formal_trials']} for r in summary],ensure_ascii=False,indent=2))
print('Snapshot changes:',json.dumps(changes_all,ensure_ascii=False))
