#!/usr/bin/env python3
"""Build the offline D3 explorer using only the standard library.

ART1422: python explorer/build.py [--check]
No archived code is executed. Native records are retained without truncation.
"""
import argparse
import json
from pathlib import Path
from pipeline.common import BASE, OUT, CHECKS, check, read_jsonl, run_dirs, native_file, dumps
from pipeline.session import derive
from pipeline.artifacts import collect
from pipeline.rounds import segment


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--check',action='store_true')
    args=parser.parse_args(); bundles=[]; summaries=[]
    for p in run_dirs():
        native=read_jsonl(native_file(p)); events=read_jsonl(p/'events.jsonl')
        session=derive(p.name,native,events); artifacts=collect(p,session,native); rounds=segment(session,artifacts)
        payload=dict(**session,**artifacts,**rounds,native=native,events=events,
                     nativePath=str(native_file(p).relative_to(BASE.parent.parent)))
        # JSON round-trip checks all raw fields, including streaming chunks and diff metadata.
        check(session['label'],'原始 native 无损 JSON 往返',json.loads(dumps(native))==native)
        bundles.append(payload)
        calls=session['calls'];steps=session['steps']
        summaries.append(dict(id=p.name,label=session['label'],duration=session['duration'],startTime=session['startTime'],endTime=session['endTime'],
            stepCount=len(steps),callCount=len(calls),nativeCount=len(native),eventCount=len(events),
            toolCounts=dict(__import__('collections').Counter(c['tool'] for c in calls)),
            categoryCounts=dict(__import__('collections').Counter(c['category'] for c in calls)),
            context=[dict(step=s['step'],time=s['response'],context=s['context']) for s in steps],
            firstContext=steps[0]['context'],lastContext=steps[-1]['context'],
            errorCount=sum(c['error'] for c in calls),nonzeroExitCount=sum(c['exitCode'] not in (None,0) for c in calls),
            resultDifferenceCount=sum(c['resultDiffer'] for c in session['comparisons']),
            argumentDifferenceCount=sum(c['argsDiffer'] for c in session['comparisons']),
            evaluations=[{k:v for k,v in e.items() if k!='manifest'} for e in artifacts['evaluations']],
            archiveStatus=dict(__import__('collections').Counter(r['status'] for r in artifacts['hashRows'])),
            fileCount=len(artifacts['files']),fileBytes=sum(f['bytes'] for f in artifacts['files']),
            finalComparison=artifacts['finalComparison'],rounds=rounds['rounds'],tail=rounds['tail'],archiveRecovered=bool(artifacts['recovery'])))
    failures=[c for c in CHECKS if not c['ok']]
    index=dict(schema='dsh-explorer/1',runs=summaries,checks=CHECKS,
               methodology='native is canonical; events is compared, never added; chars and stream chunks are not provider tokens')
    if not args.check:
        OUT.mkdir(exist_ok=True)
        for bundle in bundles:
            encoded=dumps(bundle).replace('\u2028','\\u2028').replace('\u2029','\\u2029')
            (OUT/(bundle['id']+'.js')).write_text('window.DSH_RUNS=window.DSH_RUNS||{};window.DSH_RUNS['+json.dumps(bundle['id'])+']='+encoded+';\n',encoding='utf-8')
        (OUT/'index.js').write_text('window.DSH_INDEX='+dumps(index)+';\n',encoding='utf-8')
        (OUT/'summary.json').write_text(json.dumps(index,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps(dict(runs=len(bundles),steps=sum(r['stepCount'] for r in summaries),calls=sum(r['callCount'] for r in summaries),
        evaluations=sum(len(r['evaluations']) for r in summaries),checks=len(CHECKS),failures=failures,written=not args.check),ensure_ascii=False,indent=2))
    if failures:raise SystemExit(1)

if __name__=='__main__':main()
