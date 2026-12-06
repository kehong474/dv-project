"""Derive linked steps/calls from native records, preserving the originals verbatim."""
import json
import re
from collections import Counter
from .common import check, msg_text, norm_path, path_area, run_label


def derive(run_id, rows, events):
    label = run_label(run_id)
    indexed = {r['seq']: r for r in rows if 'seq' in r}
    seqs = list(indexed)
    check(label, 'native seq 连续且唯一', len(seqs) == len(rows)-1 and seqs == list(range(len(rows)-1)))
    timed = [r['time'] for r in rows if 'time' in r]
    check(label, 'native 时间非递减', timed == sorted(timed))
    t0 = next(r['time'] for r in rows if r['type'] == 'turn/start')
    t1 = next(r['time'] for r in rows if r['type'] == 'turn/end')
    starts = {r['data']['step']: r for r in rows if r['type'] == 'step/start'}
    ends = {r['data']['step']: r for r in rows if r['type'] == 'step/end'}
    results = {r['data']['message']['toolCallId']: r for r in rows if r['type'] == 'tool/result'}
    event_calls = {r['callId']: r for r in events if r['type'] == 'tool_call'}
    event_results = {r['callId']: r for r in events if r['type'] == 'tool_result'}
    native_calls = [r for r in rows if r['type'] == 'tool/call']
    check(label, '调用 ID 与简化日志一致', set(event_calls) == set(results) == {r['data']['callId'] for r in native_calls})
    check(label, '调用结果全部配对', len(results) == len(native_calls) == len(event_results))
    calls, comparisons, steps, jobs = [], [], [], []
    for r in native_calls:
        d = r['data']; a = json.loads(d['arguments']); rr = results[d['callId']]
        text = msg_text(rr['data']['message']); tool = d['name']
        tail = re.search(r'\[exit code:\s*(-?\d+)\]\s*$', text)
        ec = int(tail.group(1)) if tail else None
        category = ('read' if tool in ('read', 'grep', 'glob') else 'change' if tool in ('edit', 'write')
                    else 'shell' if tool == 'pwsh' else 'job' if tool == 'job_output' else 'skill')
        path = norm_path(a.get('file_path') or a.get('path') or '')
        result_meta = rr['data'].get('meta', {})
        paths = [path] if path else []
        paths.extend(norm_path(f['path']) for f in result_meta.get('files', []) if 'path' in f)
        paths.extend(norm_path(x) for x in result_meta.get('paths', []))
        paths = sorted(set(paths))
        calls.append(dict(id=d['callId'], seq=r['seq'], resultSeq=rr['seq'], step=d['step'], tool=tool,
                          category=category, start=(r['time']-t0)/1000, end=(rr['time']-t0)/1000,
                          duration=(rr['time']-r['time'])/1000, error=rr['data']['message'].get('isError', False),
                          exitCode=ec, path=path, paths=paths, areas=dict(Counter(path_area(x, run_id) for x in paths)),
                          resultChars=len(text), description=a.get('description') or path or a.get('job_id') or a.get('name') or tool))
        ea = event_calls[d['callId']]['input']; et = event_results[d['callId']].get('result', '')
        if a != ea or text != et:
            comparisons.append(dict(callId=d['callId'], seq=r['seq'], resultSeq=rr['seq'], step=d['step'],
                                    argsDiffer=a != ea, resultDiffer=text != et,
                                    nativeChars=len(text), eventChars=len(et) if isinstance(et,str) else None,
                                    eventResultIsPrefix=isinstance(et,str) and text.startswith(et)))
    for r in rows:
        if r['type'] != 'assistant/message':
            continue
        d=r['data']; step=d['step']; usage=d['usage']; stream=d.get('stream', [])
        content=d['message']['content']; phases=[]; buffers={}; stream_ok=True; chunks=0
        for c in stream:
            if c['type']=='chunk':
                chunk=c['chunk']
                if chunk['type']=='block-start':
                    buffers.setdefault(chunk['index'], '')
                elif chunk['type']=='block-end':
                    block=chunk['block']; original=block.get('text', block.get('arguments', ''))
                    stream_ok &= buffers.get(chunk['index'], '')==original
            else:
                pieces=c.get('texts',c.get('args',[])); buffers[c['index']]=buffers.get(c['index'],'')+''.join(pieces)
                chunks += len(pieces)
                phases.append(dict(kind=c['type'], start=(c['time0']-t0)/1000,
                                   end=(c['time0']+sum(c.get('dt',[]))-t0)/1000, count=len(pieces)))
        check(label, f'step {step} 流式文本可还原', stream_ok)
        check(label, f'step {step} 流式增量数一致',all(len(c.get('dt',[]))==len(c.get('texts',c.get('args',[])))-1 for c in stream if c['type']!='chunk'))
        check(label, f'step {step} token 分项一致', usage['totalTokens']==usage['inputTokens']+usage.get('cacheReadTokens',0)+usage['outputTokens'])
        reasoning=''.join(b.get('text','') for b in content if b['type']=='reasoning')
        steps.append(dict(step=step, seq=r['seq'], startSeq=starts[step]['seq'], endSeq=ends[step]['seq'],
                          start=(starts[step]['time']-t0)/1000, response=(r['time']-t0)/1000,
                          end=(ends[step]['time']-t0)/1000, usage=usage,
                          context=usage['inputTokens']+usage.get('cacheReadTokens',0),
                          resultChars=sum(c['resultChars'] for c in calls if c['step']==step),
                          callIds=[c['id'] for c in calls if c['step']==step],reasoningChars=len(reasoning),
                          streamChunks=chunks, phases=phases))
    for call in calls:
        command=json.loads(indexed[call['seq']]['data']['arguments'])
        if not command.get('run_in_background'):continue
        text=msg_text(indexed[call['resultSeq']]['data']['message'])
        match=re.search(r'started background job (\S+)',text)
        if not match:continue
        job_id=match.group(1);polls=[c for c in calls if c['tool']=='job_output' and json.loads(indexed[c['seq']]['data']['arguments']).get('job_id')==job_id]
        completed=[c for c in polls if '[status: completed' in msg_text(indexed[c['resultSeq']]['data']['message'])]
        notices=[r for r in rows if r['type']=='agent/inbox/spliced' and ('background job '+job_id+' ') in json.dumps(r,ensure_ascii=False)]
        end_time=(notices[0]['time']-t0)/1000 if notices else completed[0]['end'] if completed else None
        jobs.append(dict(id=job_id,start=call['start'],end=end_time,launchSeq=call['seq'],step=call['step'],
            completionSeq=notices[0]['seq'] if notices else completed[0]['resultSeq'] if completed else None,
            endMeaning='完成通知写入时间' if notices else '首次取到完成结果时间' if completed else '未观察到完成',pollSeqs=[c['seq'] for c in polls]))
    return dict(label=label,id=run_id,startTime=t0,endTime=t1,duration=(t1-t0)/1000,
                steps=steps,calls=calls,jobs=jobs,comparisons=comparisons,
                nativeTypes=dict(Counter(r['type'] for r in rows)),eventTypes=dict(Counter(r['type'] for r in events)))
