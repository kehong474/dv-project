"""Public Windows/WSL interface for independent dsh difficulty experiments."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'common/eval'))
from difficulty import evaluate,level_spec

FIXED_SRC=['42fsw.c','AcSensorIngest.c','AcDetermination.c','AcDeterminationPolicy.c','AcPlatformEphemeris.c','AcFswMath.c','AcTelemetryPublish.c','AcExecutionTrace.c','AcFswManager.c','AcActuatorCommit.c']
def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def jread(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def jwrite(p,d):p.write_text(json.dumps(d,ensure_ascii=False,indent=2),encoding='utf-8')
def wsl(p):
    p=Path(p).resolve();return '/mnt/'+p.drive[0].lower()+'/'+p.as_posix()[3:]

def setup_input(destination,s):
    source=ROOT/'data/difficulty/xx_physics'
    shutil.copytree(source,destination)
    sim=destination/'Inp_Sim.txt';lines=sim.read_text().splitlines()
    lines[3]=f"{s['duration_s']} {s['integrator_s']} ! Sim Duration, Step Size [sec]"
    lines[4]=f"{s['sample_s']} ! File Output Interval [sec]"
    if not s['disturbances']:
        for i,line in enumerate(lines):
            if any(k in line for k in ['Aerodynamic Forces','Gravity Gradient Torques','Solar Pressure Forces']):lines[i]=line.replace('TRUE','FALSE')
    sim.write_text('\n'.join(lines)+'\n',newline='\n')
    if not s['detumble']:
        p=destination/'SC_XXCubeSatAdcs.txt';lines=p.read_text().splitlines();lines[13]='0 0 0 ! Ang Vel wrt LVLH (deg/sec)';p.write_text('\n'.join(lines)+'\n',newline='\n')

def initialize(candidate,level):
    s=level_spec(level);candidate.mkdir(parents=True,exist_ok=False)
    shutil.copytree(ROOT/'runtime/aignc/v2_mini',candidate/'v2_mini',ignore=shutil.ignore_patterns('output','mini_runs','__pycache__'))
    modes=candidate/'v2_mini/config/work_mode_table.json';m=jread(modes);m['initial_work_mode_id']=s['initial_mode']
    next(x for x in m['parameters'] if x['id']=='control.sample_time')['value']=s['sample_s'];jwrite(modes,m)
    if s['entry']=='preconfigured':setup_input(candidate/'InOut',s)
    jwrite(candidate/'roles.json',{'detumble':1,'sun_hold':2,'safe':3})
    (candidate/'START_HERE.md').write_text('Editable control workspace. Read template Agent.md. InOut is protected except L4.\n',encoding='utf-8')

def validate_design(candidate,level):
    s=level_spec(level);template=ROOT/'runtime/aignc/v2_mini'
    for name in FIXED_SRC:
        if digest(candidate/'v2_mini/src'/name)!=digest(template/'src'/name):raise ValueError('Fixed sensing/runtime source modified: '+name)
    if (candidate/'v2_mini/TaskAlgorithms').exists():
        # Materializer overwrites this directory in the fresh build; edits here are not candidate inputs.
        pass
    original=jread(template/'config/algorithm_parameters.json')
    actual=jread(candidate/'v2_mini/config/algorithm_parameters.json')
    a=[x for x in original['parameter_instances'] if x['stage']=='determination']
    b=[x for x in actual['parameter_instances'] if x['stage']=='determination']
    if a!=b:raise ValueError('Fixed determination parameters modified')
    if s['entry']!='document':
        import tempfile
        with tempfile.TemporaryDirectory() as temp:
            expected=Path(temp)/'InOut';setup_input(expected,s)
            for f in expected.iterdir():
                if f.is_file() and digest(candidate/'InOut'/f.name)!=digest(f):raise ValueError('Physical input changed: '+f.name)
    else:
        validate_physics(candidate/'InOut',s)
    return jread(candidate/'roles.json')

def validate_physics(directory,s):
    """L4 author may generate files; freeze actual physical facts and preserve omitted assumptions."""
    # Read numeric tokens by section and comment rather than requiring exact text formatting.
    source=ROOT/'data/difficulty/xx_physics'
    def values(p):
        sections={};section='';counts={}
        for line in p.read_text(encoding='utf-8-sig').splitlines():
            if line.startswith('*') or line.startswith('='):
                section=line.strip();continue
            if '!' in line:
                left,comment=line.split('!',1);key=(section,comment.strip());counts[key]=counts.get(key,0)+1
                # comment strings remain the generic 42 input API; task author may change values only.
                sections[(section,comment.strip(),counts[key])]=left.split()
        return sections
    expected=values(source/'SC_XXCubeSatAdcs.txt');actual=values(directory/'SC_XXCubeSatAdcs.txt')
    # Require all standard physical fields. Tolerate harmless changes to title/label and formatting.
    skip=['Description','Label','Sprite File Name']
    for key,ev in expected.items():
        if any(x==key[1] for x in skip):continue
        av=actual.get(key)
        if av is None:raise ValueError('L4 missing physical field: '+str(key))
        if len(av)!=len(ev):raise ValueError('L4 shape differs: '+str(key))
        for x,y in zip(av,ev):
            try:
                if not math_close(float(x),float(y)):raise ValueError('L4 physical value differs: '+str(key))
            except ValueError as e:
                if 'physical value differs' in str(e):raise
                if x!=y:raise ValueError('L4 physical enum differs: '+str(key))
    # Orbit/epoch/disturbance assumptions use the original generated scenario; documented as supplied tool contract.
    for name in ['Orb_XXCubeSatSSO.txt','Inp_Sim.txt']:
        if values(directory/name)!=values(source/name):raise ValueError('L4 orbit/environment differs: '+name)

def math_close(a,b):return abs(a-b)<=max(1e-10,abs(b)*1e-7)

def worker(candidate,out,level):
    s=level_spec(level);out.mkdir(parents=True,exist_ok=False);started=time.time()
    try:
        roles=validate_design(candidate,level)
        design=out/'design';shutil.copytree(candidate,design,ignore=shutil.ignore_patterns('output','mini_runs','__pycache__'))
        work=design/'v2_mini'
        with (out/'build.log').open('w') as log:
            subprocess.run([sys.executable,str(ROOT/'runtime/aignc/v2_mini/tools/build_42_template.py'),'--template-root',str(work),'--42-root',str(ROOT/'runtime/aignc/42'),'--corelib-root',str(ROOT/'runtime/aignc/GNC_Corelib'),'--headless','--jobs','8','--force-rebuild'],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=240)
        case=out/'InOut';shutil.copytree(design/'InOut',case)
        models=out/'Model';models.mkdir()
        for p in (ROOT/'runtime/aignc/42/Model').iterdir():os.symlink(p,models/p.name)
        for p in case.iterdir():
            if p.suffix in ['.obj','.mtl']:
                target=models/p.name
                if target.exists():target.unlink()
                shutil.copy2(p,target)
        sys.path.insert(0,str(ROOT/'runtime/aignc/v2_mini/tools'))
        from v2_case_executor import execute_case
        env={k:v for k,v in os.environ.items() if not k.startswith('AIGNC_')}
        res=execute_case(work/'build/output/42',ROOT/'runtime/aignc/42',case,model_dir=models,environment=env,timeout_s=480)
        (out/'run.log').write_bytes(res.stdout+res.stderr);res.check_returncode()
        result=evaluate(case,level,roles)
    except Exception as e:
        import traceback
        (out/'error.log').write_text(traceback.format_exc())
        result={'schema':'gnc-difficulty-evaluation/1','level':level,'status':'EXECUTION_ERROR','error':str(e),'gates':{},'metrics':{}}
    jwrite(out/'evaluation.json',result)
    manifest={'level':level,'elapsed_wall_s':time.time()-started,'candidate_sha256':{str(p.relative_to(out/'design')):digest(p) for p in (out/'design').rglob('*') if p.is_file() and 'build' not in p.parts and p.suffix in ['.c','.h','.json','.txt','.obj','.mtl']},'output_hashes':{str(p.relative_to(out)):digest(p) for p in (out/'InOut').glob('*') if p.is_file()},'status':result['status']}
    jwrite(out/'manifest.json',manifest)
    print(json.dumps({k:v for k,v in result.items() if k!='curves'},ensure_ascii=False,indent=2))
    return 0 if result['status']=='PASS' else 1

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('--level',required=True,choices=['L1','L2','L3','L4']);ap.add_argument('--candidate',required=True);ap.add_argument('--init',action='store_true');ap.add_argument('--out');ap.add_argument('--worker',action='store_true');a=ap.parse_args()
    candidate=Path(a.candidate).resolve()
    if a.init:initialize(candidate,a.level);print(candidate)
    elif sys.platform=='win32' and not a.worker:
        if not a.out:ap.error('--out required')
        raise SystemExit(subprocess.run(['wsl','-d','Ubuntu','--','python3',wsl(__file__),'--worker','--level',a.level,'--candidate',wsl(candidate),'--out',wsl(a.out)]).returncode)
    else:
        if not a.out:ap.error('--out required')
        raise SystemExit(worker(candidate,Path(a.out).resolve(),a.level))
