"""Evaluation evidence, snapshot differences, file inventory and archive checks."""
import difflib
import json
import re
from collections import Counter
from .common import check, read_json, sha256, msg_text, norm_path


def json_objects(text):
    dec=json.JSONDecoder(); i=0
    while i<len(text):
        i=text.find('{',i)
        if i<0: break
        try: obj,n=dec.raw_decode(text[i:])
        except ValueError: i+=1; continue
        if isinstance(obj,dict): yield obj
        i+=n


def collect(p, session, rows):
    run=read_json(p/'run.json'); evaluations=[]; snapshots=[]; diffs=[]
    by_seq={r.get('seq'):r for r in rows if 'seq' in r}
    # Every official evaluation is tied to the launch call or to a subsequent job result.
    for f in sorted((p/'trials').glob('*/evaluation.json')):
        t=f.parent; e=read_json(f); name=t.name; manifest=read_json(t/'manifest.json')
        launches=[c for c in session['calls'] if c['tool']=='pwsh'
                  and 'trial.py' in by_seq[c['seq']]['data']['arguments']
                  and re.search(r'--out\s+[^\r\n]*'+re.escape(name),json.loads(by_seq[c['seq']]['data']['arguments']).get('command',''))]
        launch=launches[0] if launches else None
        feedback=[]
        for c in session['calls']:
            if launch and c['start']<launch['start']: continue
            if c['tool'] not in ('pwsh','job_output'): continue
            for obj in json_objects(msg_text(by_seq[c['resultSeq']]['data']['message'])):
                if obj.get('status')==e['status'] and obj.get('gates')==e['gates']:
                    feedback.append(c);break
        result=feedback[0] if feedback else launch
        evaluations.append(dict(name=name,kind='formal',evaluation=e,manifest=manifest,
            seq=result['resultSeq'] if result else None, launchSeq=launch['seq'] if launch else None,
            step=result['step'] if result else None,start=launch['start'] if launch else None,
            end=result['end'] if result else None,source=str(f.relative_to(p))))
        root=t/'design' if (t/'design').exists() else t
        files={}
        for x in root.rglob('*'):
            if not x.is_file():continue
            rel=str(x.relative_to(root))
            if x.suffix not in ('.c','.h','.json') or '/build/' in '/'+rel or 'TaskAlgorithms/' in rel or '.generated.' in rel:continue
            if not any(q in '/'+rel for q in ['/src/','/include/','/config/']) and x.name not in ('roles.json','gains.json'):continue
            files[rel]=x.read_text(encoding='utf-8-sig')
        snapshots.append((name,files))
        hashes=manifest.get('candidate_sha256',{})
        present={k:v for k,v in hashes.items() if (root/k).is_file()}
        matches=sum(sha256((root/k).read_bytes())==v for k,v in present.items())
        check(session['label'],f'{name} 现存候选快照哈希', matches==len(present),f'{matches}/{len(present)} 现存，清单 {len(hashes)}')
    for c in session['calls']:
        if c['tool']!='pwsh':continue
        args=json.loads(by_seq[c['seq']]['data']['arguments']);cmd=args.get('command','')
        if 'from difficulty import evaluate' not in cmd or '/dev/' not in cmd:continue
        for e in json_objects(msg_text(by_seq[c['resultSeq']]['data']['message'])):
            if 'gates' in e and e.get('status') in ('PASS','FAIL'):
                evaluations.append(dict(name='dev/case2' if '/case2' in cmd else 'dev/case',kind='development',
                    evaluation=e,seq=c['resultSeq'],launchSeq=c['seq'],step=c['step'],
                    start=c['start'],end=c['end'],source='native tool/result',
                    gatesPartial=not bool(e.get('schema'))))
    evaluations.sort(key=lambda e:(e['start'] if e['start'] is not None else float('inf')))
    for (old,fa),(new,fb) in zip(snapshots,snapshots[1:]):
        for path in sorted(fa.keys()|fb.keys()):
            a=fa.get(path,''); b=fb.get(path,'')
            if a==b:continue
            patch=list(difflib.unified_diff(a.splitlines(),b.splitlines(),fromfile=old+'/'+path,tofile=new+'/'+path,lineterm='',n=4))
            diffs.append(dict(old=old,new=new,path=path,patch='\n'.join(patch),before=a,after=b))
    files=[]
    for f in sorted(p.rglob('*')):
        if not f.is_file() or f.name=='.DS_Store': continue
        data=f.read_bytes(); rel=str(f.relative_to(p)); h=sha256(data)
        files.append(dict(path=rel,bytes=len(data),sha256=h,extension=f.suffix or '(none)'))
    inventory={f['path']:f for f in files}
    hashes=run.get('artifacts_sha256',{}); hash_rows=[]
    for path,expected in hashes.items():
        path=path.replace('\\','/'); actual=inventory.get(path)
        hash_rows.append(dict(path=path,status='missing' if not actual else 'match' if actual['sha256']==expected else 'mismatch',
                              expected=expected,actual=actual['sha256'] if actual else None))
    final=read_json(p/'evaluation.json'); submitted=run['submission']['trial'].replace('\\','/').split('/')[-1]
    official=next(e['evaluation'] for e in evaluations if e['name']==submitted)
    equal=final==official
    # Preserve float-level curve differences without assuming their provenance.
    curve_cells=[abs(a[k]-b[k]) for a,b in zip(final.get('curves',[]),official.get('curves',[])) for k in a if isinstance(a[k],(int,float)) and isinstance(b.get(k),(int,float)) and a[k]!=b[k]]
    difference=dict(equal=equal,gatesEqual=final['gates']==official['gates'],metricsEqual=final['metrics']==official['metrics'],
        curveDifferenceCells=len(curve_cells),maxCurveAbsoluteDifference=max(curve_cells,default=0),
        curveLengths=[len(final.get('curves',[])),len(official.get('curves',[]))],metricsDiffer={
        k:dict(run=v,trial=official['metrics'].get(k)) for k,v in final['metrics'].items() if v!=official['metrics'].get(k)})
    recovery=read_json(p/'archival_recovery.json') if (p/'archival_recovery.json').exists() else None
    return dict(evaluations=evaluations,diffs=diffs,files=files,hashRows=hash_rows,
                finalEvaluation=final,finalComparison=difference,recovery=recovery,run=run,
                documents={name:(p/name).read_text(encoding='utf-8-sig') for name in ['prompt.md','requirements.md','report.md','task.json','physics_facts.json','dsh.patch.yml'] if (p/name).is_file()})
