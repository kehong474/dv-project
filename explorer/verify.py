#!/usr/bin/env python3
"""Check the generated browser bundles against source records and evidence files."""
import json
from pathlib import Path
from collections import Counter

HERE=Path(__file__).resolve().parent
BASE=HERE.parent/'data'/'DSH数据_GNC运行'
checks=0

def verify(ok,message):
    global checks
    if not ok:raise AssertionError(message)
    checks+=1

index=json.loads((HERE/'data'/'summary.json').read_text())
for summary in index['runs']:
    text=(HERE/'data'/(summary['id']+'.js')).read_text()
    bundle=json.loads(text.split(']=',1)[1].removesuffix(';\n'))
    p=BASE/summary['id']
    native=[json.loads(s) for s in next(p.glob('native/**/session.v4.jsonl')).read_text().splitlines() if s.strip()]
    events=[json.loads(s) for s in (p/'events.jsonl').read_text().splitlines() if s.strip()]
    verify(native==bundle['native'],summary['label']+' native field loss')
    verify(events==bundle['events'],summary['label']+' events field loss')
    seq={r['seq']:r for r in native if 'seq' in r}
    for call in bundle['calls']:
        c=seq[call['seq']];r=seq[call['resultSeq']]
        verify(c['type']=='tool/call' and r['type']=='tool/result','bad linked event types')
        verify(c['data']['callId']==r['data']['message']['toolCallId']==call['id'],'call pair mismatch')
        verify(call['start']<=call['end'] and call['duration']==(r['time']-c['time'])/1000,'bad duration')
    for step in bundle['steps']:
        verify(step['start']<=step['response']<=step['end'],'invalid step interval')
        verify(step['context']==step['usage']['inputTokens']+step['usage']['cacheReadTokens'],'cache semantics')
        original=seq[step['seq']]['data']['message']['content']
        message_calls=[b for b in original if b['type']=='tool-call']
        verify([b['id'] for b in message_calls]==step['callIds'],'assistant/call projection mismatch')
        for block in message_calls:
            call=next(c for c in bundle['calls'] if c['id']==block['id'])
            verify(block['arguments']==seq[call['seq']]['data']['arguments'],'assistant/call argument mismatch')
    for evaluation in bundle['evaluations']:
        if evaluation['kind']=='formal':
            verify(evaluation['evaluation']==json.loads((p/evaluation['source']).read_text()),'altered formal evaluation')
            verify(evaluation['launchSeq'] in seq and evaluation['seq'] in seq,'unlinked evaluation')
        else:
            verify(evaluation['seq'] in seq,'unlinked development evaluation')
            if evaluation.get('gatesPartial'):verify(evaluation['evaluation']['gates']=={},'partial gates convention')
    for change in bundle['diffs']:
        verify(change['before']!=change['after'] and change['patch'],'empty change')
    if summary['label']=='L1':
        verify(len(bundle['jobs'])==2,'missing asynchronous jobs')
        verify(all(j['start']<j['end'] for j in bundle['jobs']),'invalid asynchronous interval')
    if summary['label']=='L3':verify([sum(v is False for v in e['evaluation']['gates'].values()) for e in bundle['evaluations']]==[12,12,3,0],'wrong repair sequence')
    if summary['label']=='L4':verify([e['kind'] for e in bundle['evaluations']]==['development','development','formal'],'hidden development work')
verify(sum(r['stepCount'] for r in index['runs'])==498,'step total')
verify(sum(r['callCount'] for r in index['runs'])==588,'call total')
verify(all(c['ok'] for c in index['checks']),'build check failure')
print(f'PASS: {checks} generated-data checks; {len(index["checks"])} build checks. Raw records, streams, calls, snapshots and evaluations verified.')
