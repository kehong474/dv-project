"""Fill the separately authored inline chart fragments with audited JSON data."""
from pathlib import Path
import json
import sys

HERE = Path(__file__).resolve().parent
DEST = Path(sys.argv[1])
summary = json.loads((HERE/'summary.json').read_text())
steps = json.loads((HERE/'steps.json').read_text())
trials = json.loads((HERE/'trials.json').read_text())
categories = ['读取与搜索','直接写入与编辑','Shell 命令','后台结果轮询','技能与计划']
tools = dict(id='dsh-tool-distribution',title='工具调用集中在读取与 Shell',
    description='5 次运行，588 次调用；按工具接口分类。Shell 内还可能读取、修改、构建或仿真。',
    height=280, spec=dict(type='horizontalStackedBar',y='运行',x=categories,xLabel='工具调用次数',showLegend=True),
    columns=['运行',*categories],rows=[[s['run'],*[s['category_counts'].get(c,0) for c in categories]] for s in summary])
# Align comparable model-response indices. Trailing unobserved steps remain null.
step_lookup={(s['run'],s['step']):s['context_tokens'] for s in steps}
context = dict(id='dsh-context-growth',title='长会话不断累积输入上下文',
    description='每个点对应一次模型响应；输入上下文 = inputTokens + cacheReadTokens。各线在对应会话结束时停止，横轴为步骤而非耗时。',
    height=300, spec=dict(type='line',x='响应步骤',y='输入上下文',series='运行',xLabel='模型响应步骤',yLabel='tokens',showLegend=True),
    columns=['响应步骤','输入上下文','运行'],rows=[[i,step_lookup.get((s['run'],i)),s['run']] for s in summary for i in range(1,max(r['steps'] for r in summary)+1)])
l3=[t for t in trials if t['run']=='L3']
recovery=dict(id='dsh-l3-recovery',title='L3：三次失败后通过全部 24 项评测',
    description='同一任务、同一组评测项；失败项数为 12 → 12 → 3 → 0。下方可选择试验查看修改与未通过项。',
    height=240,spec=dict(type='bar',x='试验',y='失败项数',yLabel='未通过项数',yDomain=[0,24],showValues=True),
    columns=['试验','失败项数'],rows=[[t['trial'].split('_')[0],len(t['failed_gates'])] for t in l3])
changes=[
    '首次任务链实现：启旋退出轮速为 0，多个后续阶段未达标。',
    '加入诊断，修改 AcActuatorAllocate.c 与 AcControlLawManager.c；评测指标未改善。',
    '修改 AcL3Mission.c 和工作模式配置，目标轮速改为正负交替；启旋约 ±199.609 rpm，仍有三个任务链门未通过。',
    '机动计划从 45 秒缩短为 35 秒，调整控制参数与模式进入条件，并清理诊断代码；评测要求保持不变。']
evidence=[dict(trial=t['trial'],status=t['status'],failed_gates=t['failed_gates'],change=changes[i]) for i,t in enumerate(l3)]

for filename, replacements in [('dsh-overview.html',{'TOOLS_CONFIG':tools,'CONTEXT_CONFIG':context}),('dsh-recovery.html',{'RECOVERY_CONFIG':recovery,'EVIDENCE_DATA':evidence})]:
    p=DEST/filename
    text=p.read_text()
    # Initial placeholders or already-filled script bodies may be updated safely.
    import re
    configs=list(replacements.values())
    index=[0]
    def replace(match):
        value=configs[index[0]];index[0]+=1
        return match.group(1)+json.dumps(value,ensure_ascii=False,separators=(',',':')).replace('<','\\u003c')+match.group(3)
    text=re.sub(r'(<script[^>]*type="application/json"[^>]*>)(.*?)(</script>)',replace,text,flags=re.S)
    assert index[0]==len(configs)
    p.write_text(text)
    print(p.name,p.stat().st_size,'bytes')
