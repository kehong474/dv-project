"""Run one independent dsh level; preserve failures, snapshots and native sessions."""
import argparse
from datetime import datetime,timezone
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import traceback

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'common/tools'));sys.path.insert(0,str(ROOT/'common/eval'))
from difficulty_trial import initialize,validate_design,digest,jread,jwrite
from difficulty import evaluate,level_spec

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--level',required=True,choices=['L1','L2','L3','L4']);ap.add_argument('--id');a=ap.parse_args()
    spec=level_spec(a.level);rid=a.id or f"deepseek-{a.level.lower()}-{datetime.now():%Y%m%d-%H%M%S}"
    if Path(rid).name!=rid:raise ValueError('Invalid run id')
    run=ROOT/'runs'/rid;run.mkdir(parents=True,exist_ok=False)
    candidate=run/'candidate';initialize(candidate,a.level);jwrite(run/'task.json',spec)
    source=ROOT/'data/sources/5090_original/a20260908/XX立方星姿控初步方案设计.docx'
    import shutil
    shutil.copy2(source,run/source.name)
    source_text=ROOT/'data/sources/5090_original/a20260908/原始需求提取.md'
    shutil.copy2(source_text,run/'requirements.md')
    protected=[ROOT/'data/difficulty/levels.json',ROOT/'common/eval/difficulty.py',ROOT/'common/tools/difficulty_trial.py',ROOT/'common/agents/run_difficulty.py',ROOT/'data/skills/gnc-difficulty-test/SKILL.md']
    protected+=list((ROOT/'data/difficulty/xx_physics').glob('*'))
    before={p.relative_to(ROOT).as_posix():digest(p) for p in protected if p.is_file()}
    meta={'id':rid,'task_id':'difficulty-'+a.level,'level':a.level,'kind':'dsh-difficulty','provider':'deepseek-official','model':'deepseek-flash','skill':'gnc-difficulty-test','status':'RUNNING','started_at':datetime.now(timezone.utc).isoformat(),'protected_hashes':before,'contract':spec}
    patch=f"""- id: agent-default-model
  config:
    provider: deepseek-official
    model: deepseek-flash
- id: skill-filesystem
  config:
    includeDefaultRoots: false
    customSkillDirs: ['{(ROOT/'data/skills').as_posix()}']
    watch: false
- id: session-persistence-jsonl
  config:
    root: '{(run/'native').as_posix()}'
    compression: none
"""
    (run/'dsh.patch.yml').write_text(patch,encoding='utf-8')
    full=''
    if spec['full_mission']:
        full='''必须连续实现：磁控消旋（各轴低于1deg/s）→四轮零净动量启旋到|200|rpm→太阳捕获（速率模≤1.5deg/s）→对日保持（+Z对日、+Y在惯性XOY平面中定向）→6000s指令45deg机动→惯性精密保持。6000s从当时估计姿态开始，目标四元数为AcFswQuaternionMultiply(q_bn_start, relative)，relative=[normalize([1,1,1])*sin(22.5deg),cos(22.5deg)]，采用模板被动scalar-last约定；60s内实际达到目标误差≤1arcmin，机动期间载荷+X距太阳≥10deg。最后120s实际目标角误差3*RMS≤1arcmin，逐轴角速度绝对值≤0.01deg/s。SAFE必须作为独立模式定义及有可执行回退；此次只考完整名义链，不注入故障。不准用Inp_Cmd直接操纵模式或执行机构。启旋结束逐轮|转速|在200±10rpm，合成轮角动量模<0.002Nms。机动前120s必须已处于sun_hold；不能跳过任何阶段，也不能重置动力学/轮动量。原文未定的轴/指令时刻/避日锥/统计口径已在task.json明示为本测试的补充约定。'''
    if spec['entry']=='document':
        entry='''这是原始文档入口级别。请读取本次run内原始需求DOCX或忠实正文requirements.md，从文档提取型号事实到physics_facts.json，再调用 python common/tools/physics_from_document.py --facts <你的physics_facts.json> --out <candidate/InOut> 生成42输入。该工具的--schema给出字段与单位，不给具体型号数值。它代办42位置格式/非任务缺省值，不代替事实提取。不能读取其他等级或历史工程的最终参数、源码、报告、遥测，以及data/difficulty/xx_physics等参考答案目录。'''
    else:entry='''型号物理环境已预置在candidate/InOut，视为固定安装好的仿真环境；原始文档用于追溯，不要求用户另行提供这些文件。不得改InOut。'''
    prompt=f'''完成XX卫星姿控方案落实测试 {a.level}：{spec['title']}。工程根目录{ROOT.as_posix()}，本次工作只写runs/{rid}。先用skill工具加载gnc-difficulty-test，读本次task.json和candidate/v2_mini/Agent.md，独立完成配置、实现、仿真和有依据的调参。不要使用子智能体，不要提问等待。

{entry}
基础事实：本例恢复原始XX质量/惯量/四轮/磁棒/传感器噪声，控制与输出周期0.25s，动力学步长0.05s。L1直接低初速对日，L2恢复原文初始[3,-1.5,1.5]deg/s的磁控消旋→太阳捕获/保持，不要求启旋、精密机动；L3/L4执行下述完整名义链。所有等级保持姿态确定与测量链为模板提供版本，禁止改AcDetermination*、AcSensorIngest、42fsw、AcFswMath、AcPlatformEphemeris、遥测、主调度与执行器提交；可调整控制/制导/模式/分配JSON与手写扩展。允许组合Corelib算法，不能改Corelib/42/公共工具/评价器/其他run。
{full}
通用验收：连续{spec['duration_s']}s，不重置或拼接曲线。对日保持末120s（完整任务为5880≤t<6000）每点+Z对日误差≤2deg、角速度模≤0.1deg/s；捕获段速率模≤1.5deg/s。全程各轮|力矩|≤0.025Nm、|角动量|≤0.3Nms、磁矩各轴≤2Am2，无FSW fault/NaN/缺样。L1无外扰，其他等级有气动/重力梯度/太阳光压。

所有试验必须实际使用 python common/tools/difficulty_trial.py --level {a.level} --candidate runs/{rid}/candidate --out runs/{rid}/trials/<全新名称> 。工具返回非零可能是性能FAIL，应读取evaluation.json而非直接停止。最多{spec['max_trials']}个试验、总墙钟预算{spec['wall_budget_s']}秒（包括读文档、构建和模型思考）。首个真实试验先确认环境，再自主诊断；通过即提交，失败在预算内继续。预算将尽时也必须报告实际最佳结果，不准假填PASS。
角色映射写candidate/roles.json。完整任务角色detumble/spinup/sun_capture/sun_hold/slew/inertial/safe必须各用独立id。不要阅读runs中任何其他实验、历史轨迹、最终报告或成功参数；这是独立起跑，不复用先前答案。
交付runs/{rid}/report.md和submission.json，submission={{"trial":"runs/{rid}/trials/<实际最佳试验>","report":"runs/{rid}/report.md","candidate":"runs/{rid}/candidate"}}。无论成败保留全部试验。'''
    (run/'prompt.md').write_text(prompt,encoding='utf-8');jwrite(run/'run.json',meta)
    subprocess.run([sys.executable,str(ROOT/'scripts/build_catalog.py')],cwd=ROOT,check=True)
    env={**os.environ,'DSH_PERMISSION_MODE':'danger-full-access','DSH_TELEMETRY_DISABLED':'1','PYTHONIOENCODING':'utf-8'}
    entry=Path(os.environ['APPDATA'])/'npm/node_modules/@deepseek-ai/dsh/lib/bin.js'
    try:
        with (run/'events.jsonl').open('w',encoding='utf-8') as log,(run/'stderr.log').open('w',encoding='utf-8') as err:
            proc=subprocess.Popen(['node',str(entry),'--profile','headless','--patch',str(run/'dsh.patch.yml'),'--json','-'],cwd=ROOT,stdin=subprocess.PIPE,stdout=log,stderr=err,text=True,encoding='utf-8',env=env)
            meta['process_id']=proc.pid;jwrite(run/'run.json',meta)
            proc.stdin.write(prompt);proc.stdin.close()
            try:code=proc.wait(timeout=spec['wall_budget_s'])
            except subprocess.TimeoutExpired:
                subprocess.run(['taskkill','/PID',str(proc.pid),'/T','/F'],capture_output=True)
                proc.wait(timeout=20);code=124;meta['budget_exhausted']=True
            meta['dsh_exit_code']=code
        # Re-evaluate the executed immutable snapshot, not subsequently edited candidate.
        trials=sorted((run/'trials').glob('*/evaluation.json'))
        meta['trials']=[{'path':p.parent.relative_to(ROOT).as_posix(),**{k:v for k,v in jread(p).items() if k not in ['curves']}} for p in trials]
        if (run/'submission.json').exists():submission=jread(run/'submission.json');trial=(ROOT/submission['trial']).resolve()
        elif trials:
            best=max(trials,key=lambda p:(jread(p)['status']=='PASS',sum(jread(p).get('gates',{}).values())))
            trial=best.parent;submission={'trial':trial.relative_to(ROOT).as_posix(),'report':f'runs/{rid}/report.md','candidate':f'runs/{rid}/candidate','selection':'harness-selected; agent did not submit'}
        else:raise ValueError('dsh produced no executed trial')
        if not trial.is_relative_to(run/'trials'):raise ValueError('Foreign trial')
        manifest=jread(trial/'manifest.json')
        if any(digest(trial/p)!=h for p,h in manifest['output_hashes'].items()):raise ValueError('Simulation output changed')
        if any(digest(ROOT/p)!=h for p,h in before.items()):raise ValueError('Protected task/tool modified')
        previous=jread(trial/'evaluation.json')
        result=evaluate(trial/'InOut',a.level,jread(trial/'design/roles.json')) if previous['status'] not in ['EXECUTION_ERROR','INVALID'] else previous
        jwrite(run/'evaluation.json',result)
        meta.update(status=result['status'],submission=submission,metrics=result.get('metrics',{}),protected_files_unchanged=True)
        if not (run/'report.md').exists():
            (run/'report.md').write_text('# 未完成的dsh运行\n\n模型未交付报告；运行器保留最佳实际试验。最终状态：'+result['status']+'。请结合events.jsonl和各试验日志诊断。\n',encoding='utf-8')
    except Exception as e:
        meta.update(status='ERROR',error=str(e));(run/'error.log').write_text(traceback.format_exc(),encoding='utf-8')
    finally:
        meta['finished_at']=datetime.now(timezone.utc).isoformat()
        meta['native_logs']=[p.relative_to(ROOT).as_posix() for p in (run/'native').rglob('*.jsonl')]
        # Large solver outputs are hashed in per-trial manifests; retain and index them without hashing twice.
        meta['artifacts_sha256']={p.relative_to(run).as_posix():digest(p) for p in run.rglob('*') if p.is_file() and p.name!='run.json' and not any(k in p.relative_to(run).parts for k in ['v2_mini','Model','InOut'])}
        jwrite(run/'run.json',meta)
        subprocess.run([sys.executable,str(ROOT/'scripts/build_catalog.py')],cwd=ROOT,check=False)
    print(json.dumps({k:v for k,v in meta.items() if k not in ['artifacts_sha256','protected_hashes','trials']},ensure_ascii=False,indent=2),flush=True)
    return 0 if meta['status']=='PASS' else 1

if __name__=='__main__':raise SystemExit(main())
