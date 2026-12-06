/* Pure data adapter, also exercised in Node. Archive strings are never executed. */
(function (root) {
'use strict';
const KEYS = ['inputTokens', 'cacheReadTokens', 'outputTokens'];
const CATEGORY = {read:'读取 / 搜索',change:'修改文件',shell:'执行命令',job:'后台结果',skill:'技能 / 计划'};
function isDesignFile(path) {
  const p = String(path || '').replace(/\\/g, '/');
  if (!p || /(?:^|\/)(?:report\.md|submission\.json|README\.md|physics_facts\.json)$/i.test(p)) return false;
  if (/(?:^|\/)(?:analyze[^/]*|check_[^/]*|verify[^/]*|summary_metrics|validate_submission)\.py$/i.test(p)) return false;
  return /(?:^|\/)(?:gains\.json|candidate\/|v2_mini\/|src\/|include\/|config\/)/i.test(p);
}
function diffJsonKeys(prevText, nextText) {
  try {
    const a = JSON.parse(prevText), b = JSON.parse(nextText);
    if (!a || !b || typeof a !== 'object' || typeof b !== 'object') return [];
    const keys = new Set([...Object.keys(a), ...Object.keys(b)]);
    return [...keys].filter(k => JSON.stringify(a[k]) !== JSON.stringify(b[k]));
  } catch { return []; }
}
function traceFailureOrigins(label, steps, calls, evaluations, rounds, diffs, argsFn) {
  const prefix = label + ':';
  const diagnosticCalls = [];
  rounds.forEach((r, ri) => {
    const prev = evaluations[ri - 1], curr = evaluations[ri];
    if (prev && prev.status === 'FAIL' && curr && curr.status === 'FAIL' && r.metricsIdentical) {
      calls.filter(c => c.category === 'change' && !c.error && c.step >= r.firstStep && c.step <= r.lastStep && isDesignFile(c.path))
        .forEach(c => diagnosticCalls.push(c));
    }
  });
  const traces = [];
  const gateTraces = {};
  rounds.forEach((r, ri) => {
    const prev = evaluations[ri - 1], curr = evaluations[ri];
    if (!prev || prev.status !== 'FAIL' || !curr) return;
    const resolvedGates = (r.fixed && r.fixed.length) ? [...r.fixed]
      : (curr.status === 'PASS' && !r.metricsIdentical ? [...prev.failed] : []);
    if (!resolvedGates.length) return;
    const firstFail = evaluations.find(e => e.index < ri && e.status === 'FAIL' && e.failed.some(g => resolvedGates.includes(g))) || prev;
    const roundChanges = calls.filter(c => c.category === 'change' && !c.error && c.step >= r.firstStep && c.step <= r.lastStep && isDesignFile(c.path));
    const fixCalls = [], cleanupCalls = [];
    for (const fc of roundChanges) {
      const fa = argsFn(fc);
      const isCleanup = fc.tool === 'edit' && diagnosticCalls.some(dc => {
        if (dc.path !== fc.path) return false;
        const da = argsFn(dc);
        const fOld = (fa.old_string || '').trim(), fNew = (fa.new_string || '').trim();
        const dNew = (da.new_string || '').trim(), dOld = (da.old_string || '').trim();
        return (fOld && dNew && (fOld.includes(dNew) || dNew.includes(fOld))) || (fNew && dOld && fNew === dOld);
      });
      if (isCleanup) {
        cleanupCalls.push({callId: fc.id, step: fc.step, seq: fc.seq, path: fc.path, role: 'cleanup'});
        continue;
      }
      const prior = calls.filter(c => c.seq < fc.seq && c.step <= firstFail.step && c.category === 'change' && !c.error && c.path === fc.path);
      let originKind = 'starter_template', matchMethod = 'no_prior_edit', matched = [], changedKeys = [];
      if (prior.length) {
        originKind = 'agent_introduced';
        if (fc.tool === 'edit' && (fa.old_string || '').trim()) {
          const needle = fa.old_string.trim();
          const exact = prior.filter(c => {
            const pa = argsFn(c);
            const hay = pa.content || pa.new_string || '';
            return hay.includes(needle);
          });
          if (exact.length) {
            matched = [exact[0]];
            matchMethod = 'exact_old_string';
          } else {
            const lines = needle.split(/\r?\n/).map(x => x.trim()).filter(x => x.length >= 8);
            const overlap = lines.length ? prior.filter(c => {
              const pa = argsFn(c);
              const hay = pa.content || pa.new_string || '';
              return lines.some(ln => hay.includes(ln));
            }) : [];
            if (overlap.length) { matched = [overlap[0]]; matchMethod = 'line_overlap'; }
            else { matched = [prior.at(-1)]; matchMethod = 'same_file_prior'; }
          }
        } else {
          const prevWrite = prior.at(-1);
          changedKeys = diffJsonKeys(argsFn(prevWrite).content || '', fa.content || '');
          matched = [prevWrite];
          matchMethod = changedKeys.length ? 'json_key_diff' : 'same_file_write';
        }
      }
      fixCalls.push({
        callId: fc.id, step: fc.step, seq: fc.seq, path: fc.path, role: 'fix',
        originKind, matchMethod, changedKeys,
        introCalls: matched.map(m => ({callId: m.id, step: m.step, seq: m.seq, path: m.path}))
      });
    }
    if (!fixCalls.length) return;
    const introCallMap = new Map();
    fixCalls.forEach(f => f.introCalls.forEach(ic => introCallMap.set(ic.callId, ic)));
    const introCalls = [...introCallMap.values()].sort((a, b) => a.step - b.step || a.seq - b.seq);
    const introSteps = [...new Set(introCalls.map(x => x.step))].sort((a, b) => a - b);
    const fixSteps = [...new Set(fixCalls.map(x => x.step))].sort((a, b) => a - b);
    const kinds = new Set(fixCalls.map(f => f.originKind));
    const originKind = kinds.size === 1 ? [...kinds][0] : 'mixed';
    const confirmedEval = curr.unknownGates ? (evaluations.find(e => e.index > ri && e.status === 'PASS' && !e.unknownGates) || curr) : curr;
    const trace = {
      id: prefix + 'trace:' + ri,
      roundIndex: ri,
      firstFailEvalId: firstFail.id,
      firstFailStep: firstFail.step,
      prevFailEvalId: prev.id,
      fixEvalId: curr.id,
      fixEvalStep: curr.step,
      confirmedEvalId: confirmedEval.id,
      resolvedGates,
      originKind,
      fixCalls,
      cleanupCalls,
      introCalls,
      introCallIds: introCalls.map(x => x.callId),
      introSteps,
      fixCallIds: fixCalls.map(x => x.callId),
      fixSteps,
      earliestIntroStep: introSteps[0] ?? null,
      evidenceLevel: '规则回溯'
    };
    traces.push(trace);
    resolvedGates.forEach(g => { (gateTraces[g] ||= []).push(trace); });
  });
  return {traces, gateTraces};
}
function traceOperationChains(calls, issues, argsFn, resultFn) {
  const operationOrigins = [];
  for (const issue of issues) {
    const fc = calls.find(c => c.id === issue.callId);
    if (!fc) continue;
    // Candidate recovery: later successful call on the same file (not counted as verified recovery).
    if (!issue.recoveryCallId && fc.path) {
      const cand = calls.find(c => c.seq > fc.seq && !c.error && (c.exitCode == null || c.exitCode === 0) && c.path === fc.path && c.category === fc.category);
      if (cand) {
        issue.candidateRecoveryCallId = cand.id;
        issue.candidateRecoveryStep = cand.step;
        issue.candidateRecoveryNote = `候选恢复：步骤 ${cand.step}（seq ${cand.seq}）对同一文件 ${fc.path.split('/').at(-1)} 的 ${cand.tool} 调用返回成功，需人工核查是否同一意图。`;
      }
    }
    // Build/config error provenance: extract referenced symbol or filename and match prior design changes.
    if (issue.category === '构建配置') {
      const res = resultFn(fc);
      const symMatch = res.match(/Unreferenced parameter instances:\s*([A-Za-z0-9_.\-]+)/) || res.match(/([A-Za-z0-9_]+\.[ch]):\d+:/);
      const token = symMatch ? symMatch[1] : null;
      const prior = calls.filter(c => c.seq < fc.seq && c.category === 'change' && !c.error && isDesignFile(c.path));
      let matched = [];
      if (token) {
        matched = prior.filter(c => {
          const a = argsFn(c);
          const hay = (c.path || '') + '\n' + (a.content || '') + '\n' + (a.new_string || '');
          return hay.includes(token);
        });
      }
      if (matched.length) {
        const originCall = matched.at(-1);
        issue.originCallId = originCall.id;
        issue.originStep = originCall.step;
        issue.originToken = token;
        operationOrigins.push({issueId: issue.id, issueStep: issue.step, originCallId: originCall.id, originStep: originCall.step, token, evidenceLevel: '规则回溯'});
      }
    }
  }
  return operationOrigins;
}
function sumUsage(steps) { return Object.fromEntries(KEYS.map(k => [k, steps.reduce((n,s)=>n+(s.usage[k]||0),0)])); }
function gateCategory(g) {
  if (/spinup/.test(g)) return '启旋';
  if (/slew/.test(g)) return '机动';
  if (/inertial/.test(g)) return '惯性指向';
  if (/sun|capture/.test(g)) return '对日捕获与保持';
  if (/mode|roles/.test(g)) return '模式与任务链';
  if (/wheel|momentum|torque|magnetic/.test(g)) return '执行机构约束';
  return '基础与安全约束';
}
function classify(c, args, text, evaluationLaunches) {
  const command = args.command || '';
  if (!c.error && (c.exitCode == null || c.exitCode === 0)) return null;
  if (!c.error && evaluationLaunches.has(c.seq)) return {kind:'evaluation',category:'评测未达标',reason:'评测返回；单独按验收项统计'};
  // diff exit=1 means differences only if actual diff headers exist and no fatal diagnostic is present.
  if (!c.error && c.exitCode===1 && /\bgit\s+diff\b/.test(command) && /^(?:diff --git |--- |@@ )/m.test(text) && !/^(?:fatal:|error:)/m.test(text))
    return {kind:'expected',category:'正常差异报告',reason:'git diff 返回 1，完整结果包含差异且无 fatal/error 诊断'};
  let category, reason;
  if (/old_string was not found/.test(text)) {category='编辑匹配';reason='替换目标未找到';}
  else if (/file has not been read/.test(text)) {category='编辑前置条件';reason='文件尚未读取';}
  else if (/not found|does not exist|Cannot find path|No such file/i.test(text)) {category='路径缺失';reason='返回明确报告文件或路径不存在';}
  else if (/IndexError|KeyError|ValueError|TypeError/.test(text)) {category='数据结构';reason='返回明确的类型、维度或字段异常';}
  else if (/ParserError|Missing file specification|positional parameter|Cannot bind parameter|not recognized|invalid option|ScriptBlock|cannot be found that accepts/i.test(text)) {category='命令语法';reason='返回明确的命令解析或参数错误';}
  else if (/Unreferenced parameter|failed to create symbolic link|(?:fatal error:|undefined reference|make.*Error)/i.test(text)) {category='构建配置';reason='返回明确的构建、配置或链接错误';}
  else return {kind:'unknown',category:'原因待确认',reason:'只有错误标记或非零退出，缺少足够分类证据'};
  return {kind:'operation',category,reason};
}
function autoPhases(steps, rounds) {
  const smooth=steps.map((s,i)=>{
    const counts=new Map();
    for(let j=Math.max(0,i-3);j<=Math.min(steps.length-1,i+3);j++) if(steps[j].round===s.round) counts.set(steps[j].cluster,(counts.get(steps[j].cluster)||0)+1);
    return [...counts].sort((a,b)=>b[1]-a[1] || (a[0]===s.cluster?-1:b[0]===s.cluster?1:0))[0][0];
  });
  let groups=[];
  steps.forEach((s,i)=>{const last=groups.at(-1);if(last&&last.round===s.round&&last.cluster===smooth[i])last.steps.push(s);else groups.push({round:s.round,cluster:smooth[i],steps:[s]});});
  for(let change=true;change;){change=false;for(let i=0;i<groups.length;i++){
    const p=groups[i];if(p.steps.length>=3)continue;
    const target=groups[i-1]?.round===p.round?groups[i-1]:groups[i+1]?.round===p.round?groups[i+1]:null;
    if(!target)continue;target.steps=target.steps.concat(p.steps).sort((a,b)=>a.step-b.step);groups.splice(i,1);change=true;break;
  }}
  return groups;
}
function adapt(raw, semantic, clusters, annotations={}) {
  const label=raw.label, prefix=label+':', native=new Map(raw.native.filter(r=>r.seq!==undefined).map(r=>[r.seq,r]));
  const args=c=>JSON.parse(native.get(c.seq).data.arguments);
  const result=c=>(native.get(c.resultSeq).data.message.content||[]).map(b=>b.text||'').join('');
  const evaluations=raw.evaluations.map((e,i)=>({...e,id:prefix+'eval:'+i,index:i,failed:Object.keys(e.evaluation.gates).filter(g=>e.evaluation.gates[g]===false),status:e.evaluation.status,
    unknownGates:!!e.gatesPartial,uid:prefix+'eval:'+i}));
  const rounds=raw.rounds.map(r=>({...r,id:prefix+'round:'+r.index}));
  const sem=new Map(semantic.steps.map(s=>[s.step,s]));
  const steps=raw.steps.map(s=>({...s,id:prefix+'step:'+s.step,cluster:sem.get(s.step).cluster,
    round:rounds.find(r=>s.step>=r.firstStep&&s.step<=r.lastStep)?.index??rounds.length}));
  const launches=new Set(evaluations.map(e=>e.launchSeq));
  const calls=raw.calls.map(c=>({...c,nativeId:c.id,id:prefix+'call:'+c.id,classification:classify(c,args(c),result(c),launches)}));
  const recoveries=annotations.recoveries?.[label]||[];
  const issues=calls.filter(c=>['operation','unknown'].includes(c.classification?.kind)).map(c=>{
    const rec=recoveries.find(r=>r.failedSeq===c.seq);
    const retry=rec&&calls.find(x=>x.seq===rec.recoverySeq);
    const verified=retry&&!retry.error&&(retry.exitCode==null||retry.exitCode===0);
    return {id:prefix+'issue:'+c.seq,callId:c.id,step:c.step,category:c.classification.category,kind:c.classification.kind,
      action:CATEGORY[c.category],recovery:verified?'重试成功':'恢复未确认',recoveryCallId:verified?retry.id:null,note:verified?rec.note:null,reason:c.classification.reason};
  });
  const overrides=annotations.phases?.[label]||[];
  for(const o of overrides){const group=steps.filter(s=>s.step>=o.first&&s.step<=o.last);if(group.length!==o.last-o.first+1||new Set(group.map(s=>s.round)).size!==1)throw Error('阶段边界无效 '+label);}
  for(let i=0;i<overrides.length;i++)for(let j=i+1;j<overrides.length;j++)if(overrides[i].first<=overrides[j].last&&overrides[j].first<=overrides[i].last)throw Error('阶段重叠');
  const groups=autoPhases(steps,rounds), segments=[];
  // Split automatic segments at annotation boundaries, then replace the covered groups.
  for(const g of groups){let current=[];for(const s of g.steps){if(overrides.some(o=>s.step>=o.first&&s.step<=o.last)){if(current.length){segments.push({steps:current});current=[];}}else current.push(s);}if(current.length)segments.push({steps:current});}
  overrides.forEach(o=>segments.push({steps:steps.filter(s=>s.step>=o.first&&s.step<=o.last),annotation:o}));
  const phases=segments.sort((a,b)=>a.steps[0].step-b.steps[0].step).map(p=>{
    const mix=[...new Set(p.steps.map(s=>s.cluster))].map(c=>[c,p.steps.filter(s=>s.cluster===c).length]).sort((a,b)=>b[1]-a[1]);
    const first=p.steps[0],last=p.steps.at(-1),cluster=mix[0][0],id=prefix+'phase:'+first.step+'-'+last.step;
    p.steps.forEach(s=>s.phaseId=id);
    return {id,type:'phase',steps:p.steps,first:first.step,last:last.step,round:first.round,cluster,mix,
      name:p.annotation?.name||clusters[cluster].name||clusters[cluster].terms.slice(0,3).join(' / '),
      annotated:!!p.annotation,start:first.start,end:last.end,usage:sumUsage(p.steps)};
  });
  const gateEvents=evaluations.flatMap(e=>e.failed.map(g=>({id:e.id+':gate:'+g,evaluationId:e.id,step:e.step,gate:g,category:gateCategory(g),round:e.index})));
  const {traces,gateTraces}=traceFailureOrigins(label,steps,calls,evaluations,rounds,raw.diffs||[],args);
  const operationOrigins=traceOperationChains(calls,issues,args,result);
  const introStepSet=new Set(traces.flatMap(t=>t.introSteps));
  const fixStepSet=new Set(traces.flatMap(t=>t.fixSteps));
  const model={...raw,steps,calls,evaluations,rounds,phases,issues,gateEvents,traces,gateTraces,operationOrigins,introStepSet,fixStepSet,nativeMap:native,args,result,
    chains:annotations.chains?.[label]||[],clusters,
    expected:calls.filter(c=>c.classification?.kind==='expected')};
  model.byId=new Map([...steps,...calls,...evaluations,...phases,...issues,...traces].map(x=>[x.id,x]));
  return model;
}
function selectSteps(model,range,filter) {
  return model.steps.filter(s=>(!range||(s.end>=range[0]&&s.start<=range[1]))&&(!filter||filter.steps.includes(s.step)));
}
function flowRecords(model,steps,mode,subtype,tokenKey) {
  const selected=new Set(steps.map(s=>s.step));
  if(mode==='errors'&&subtype==='operations_2col')return model.issues.filter(i=>selected.has(i.step)).map(i=>({id:i.id,value:1,labels:[i.action,i.category],steps:[i.step],refs:[i.callId]}));
  if(mode==='errors'&&subtype==='operations')return model.issues.filter(i=>selected.has(i.step)).map(i=>({id:i.id,value:1,labels:[i.action,i.category,i.recovery],steps:[i.step],refs:[i.callId]}));
  if(mode==='errors')return model.gateEvents.filter(g=>selected.has(g.step)).map(g=>({id:g.id,value:1,labels:['评测 '+(g.round+1),g.category],steps:[g.step],refs:[g.evaluationId]}));
  const keys=tokenKey==='all'?KEYS:[tokenKey],names={inputTokens:'非缓存输入',cacheReadTokens:'缓存输入',outputTokens:'输出'};
  return model.phases.flatMap(p=>{
    const ss=p.steps.filter(s=>selected.has(s.step));if(!ss.length)return[];
    const usage=sumUsage(ss);
    return keys.filter(k=>usage[k]>0).map(k=>({id:p.id+':'+k,value:usage[k],labels:[p.round<model.rounds.length?'回合 '+(p.round+1):'收尾',p.name+' · '+p.first+'–'+p.last,names[k]],steps:ss.map(s=>s.step),refs:[p.id]}));
  });
}
// Geometry follows only feedback already observed at this position.
function feedbackOffset(events,position,transition=.018) {
  const observed=events.filter(e=>e.position<=position),last=observed.at(-1),previous=observed.at(-2);
  const amount=e=>!e?0:e.unknownGates?12:e.status==='FAIL'?24:0;
  if(!last)return 0;
  const blend=Math.max(0,Math.min(1,(position-last.position)/transition));
  return amount(previous)+(amount(last)-amount(previous))*blend;
}
// Retroactive latent-drift offset for post-hoc provenance view only.
function retroactiveOffset(intervals,position,transition=.012) {
  let maxOff=0;
  for(const iv of intervals){
    if(position<iv.from||position>iv.to)continue;
    const enter=Math.min(1,(position-iv.from)/transition);
    const exit=Math.min(1,(iv.to-position)/transition);
    maxOff=Math.max(maxOff,16*Math.min(enter,exit));
  }
  return maxOff;
}
function statusAt(model,time) {
  const current=model.steps.filter(s=>s.start<=time).at(-1)||model.steps[0];
  const phase=model.phases.find(p=>current.step>=p.first&&current.step<=p.last);
  const latest=model.evaluations.filter(e=>e.end<=time+.00001).at(-1);
  const status=!latest?'UNVERIFIED':latest.unknownGates?'UNKNOWN':latest.status;
  const seenIssues=model.issues.filter(i=>model.byId.get(i.callId).end<=time);
  const recovered=seenIssues.filter(i=>i.recoveryCallId&&model.byId.get(i.recoveryCallId).end<=time);
  const gates=latest?.evaluation.gates||{};
  const universe=[...new Set(model.evaluations.flatMap(e=>Object.keys(e.evaluation.gates)))];
  const counts={pass:0,fail:0,unknown:0};
  universe.forEach(g=>counts[gates[g]===true?'pass':gates[g]===false?'fail':'unknown']++);
  return {current,phase,latest,status,seenIssues,recovered,pendingCount:seenIssues.length-recovered.length,gates,universe,counts};
}
root.OrbitModel={feedbackOffset,retroactiveOffset,statusAt,adapt,sumUsage,selectSteps,flowRecords,classify,gateCategory,isDesignFile,KEYS,CATEGORY};
if(typeof module!=='undefined')module.exports=root.OrbitModel;
})(typeof window!=='undefined'?window:globalThis);
