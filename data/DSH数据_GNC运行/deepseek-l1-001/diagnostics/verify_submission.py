import json, hashlib, sys
from pathlib import Path
ROOT=Path(r'D:\Codes\gnc-bench')
sys.path.insert(0,str(ROOT/'common/eval'))
from difficulty import evaluate
trial=ROOT/'runs/deepseek-l1-001/trials/trial02_orbitnormal'
roles=json.loads((trial/'design/roles.json').read_text())
res=evaluate(trial/'InOut','L1',roles)
print('status',res['status'])
print('gates',res['gates'])
print('metrics',{k:v for k,v in res['metrics'].items() if k!='mode_transitions'})

def digest(p): return hashlib.sha256(p.read_bytes()).hexdigest()
man=json.loads((trial/'manifest.json').read_text())
bad=[p for p,h in man['output_hashes'].items() if digest(trial/p)!=h]
print('manifest_status',man['status'],'output_hash_mismatches',bad)
sub=json.loads((ROOT/'runs/deepseek-l1-001/submission.json').read_text())
for k in ['trial','report','candidate']:
    print(k,sub[k],(ROOT/sub[k]).exists())
