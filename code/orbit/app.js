/* ORBIT linked analysis — 100% real native data, zero mock LLM prose. All source strings inserted as text, never HTML. */
'use strict';
(() => {
const M = window.OrbitModel, D = window.ORBIT, A = window.ORBIT_ANNOTATIONS;
const $ = s => document.querySelector(s), all = s => [...document.querySelectorAll(s)];
const COLORS = ['#7ca5e8','#64cfc0','#b69aeb','#a5cb80','#d7b16a','#ed879b','#efa372','#d6b4cf','#85cddd','#b7c3ec','#82cfad'];
const color = i => COLORS[i % COLORS.length];
const STATUS = {FAIL:'#EA8B92', PASS:'#78C4A9', UNKNOWN:'#D9B774', UNVERIFIED:'#8291ac'};
const TL = {model:'模型', read:'读取', change:'修改', shell:'命令', job:'结果', skill:'计划', background:'后台'};
const TC = {model:'#71bdc8', read:'#72a9e6', change:'#dfb76d', shell:'#ad97d8', job:'#c28da7', skill:'#95a7b8', background:'#70ccb5'};
const UK = {inputTokens:'非缓存输入', cacheReadTokens:'缓存输入', outputTokens:'输出'};

const state = {
  run: D.runs.some(r => r.label === location.hash.slice(1)) ? location.hash.slice(1) : 'L3',
  range: null, filter: null, selection: null,
  mode: 'errors', tokenKey: 'outputTokens',
  compare: [], statusTab: 'current',
  analysisTab: 'summary', promptSubTab: 'draft',
  orbitView: 'observed', fisheyeOpen: false,
  selectedGate: null, editingRuleId: null,
  selectedRuleIds: new Set(), preflightResult: null, preflightInput: ''
};

const cache = new Map(), pending = new Map();
let data = null, loadVersion = 0, brushMove = null, toastTimer, storageAvailable = true, llmBusy = false;
let llmStatus = {serverAvailable: false, configured: false, base_url: '', model: '', masked_key: ''};
let llmCache = {version: 1, summaries: {}, rules: [], preflights: []};

let saved = [];
try {
  const v = JSON.parse(localStorage.getItem('orbit-bookmarks-v1') || '[]');
  if (Array.isArray(v)) saved = v.filter(b => b?.id && D.runs.some(r => r.label === b.run) && b.selection?.id && b.selection?.type);
} catch { storageAvailable = false; }

let userRules = [];
try {
  const v = JSON.parse(localStorage.getItem('orbit-rules-v1') || '[]');
  if (Array.isArray(v)) userRules = v.filter(r => r?.id && typeof r.ruleText === 'string');
} catch {}

function el(tag, cls, text) { const n = document.createElement(tag); if (cls) n.className = cls; if (text !== undefined) n.textContent = text; return n; }
function clear(n) { if (typeof n === 'string') n = $(n); n.replaceChildren(); return n; }
const fmt = (n, d = 0) => n == null ? '未提供' : new Intl.NumberFormat('zh-CN', {maximumFractionDigits: d}).format(n);
const short = n => d3.format('.3~s')(n);
const secs = n => n == null ? '未提供' : fmt(n, 1) + ' s';
function button(text, action, cls = '') { const b = el('button', cls, text); b.onclick = action; return b; }
function pill(text, kind = '') { return el('span', 'pill ' + kind, text); }
function toast(text) { $('#toast').textContent = text; $('#toast').hidden = false; clearTimeout(toastTimer); toastTimer = setTimeout(() => $('#toast').hidden = true, 3000); }
function persist() { try { localStorage.setItem('orbit-bookmarks-v1', JSON.stringify(saved)); storageAvailable = true; } catch { storageAvailable = false; toast('浏览器存储不可用，仅在当前页面保留'); } }
function persistRules() { try { localStorage.setItem('orbit-rules-v1', JSON.stringify(userRules)); } catch {} }
function tooltip(event, text) { const t = $('#tooltip'); t.textContent = text; t.hidden = false; t.style.left = Math.max(8, Math.min(innerWidth - t.offsetWidth - 8, event.clientX + 12)) + 'px'; t.style.top = Math.max(8, Math.min(innerHeight - t.offsetHeight - 8, event.clientY + 12)) + 'px'; }
function hideTip() { $('#tooltip').hidden = true; }
function mark(sel, label, action) {
  sel.attr('tabindex', 0).attr('role', 'button').attr('aria-label', label).style('cursor', 'pointer')
    .on('pointermove', (e, d) => tooltip(e, label(d))).on('pointerleave', hideTip)
    .on('click', (e, d) => { hideTip(); action(d); })
    .on('keydown', (e, d) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); action(d); } });
  return sel;
}
function chart(host, height, min = 260) {
  const n = clear(host), w = Math.max(n.clientWidth, min);
  const svg = d3.select(n).append('svg').attr('viewBox', `0 0 ${w} ${height}`).attr('role', 'img');
  return {svg, w, h: height};
}
function block(parent, title, text, open = false, anchorId = '') {
  const d = el('details'); d.open = open; if (anchorId) d.dataset.anchor = anchorId;
  d.append(el('summary', '', title), el('pre', '', typeof text === 'string' ? text : JSON.stringify(text, null, 2)));
  parent.append(d); return d;
}
function table(parent, headers, rows) {
  const t = el('table'), head = el('thead'), hr = el('tr');
  headers.forEach(s => hr.append(el('th', '', s))); head.append(hr);
  const body = el('tbody');
  rows.forEach(row => {
    const tr = el('tr');
    row.forEach(v => { const td = el('td'); if (v instanceof Node) td.append(v); else td.textContent = v ?? '未提供'; tr.append(td); });
    body.append(tr);
  });
  t.append(head, body); parent.append(t); return t;
}
function usagePanel(parent, usage) {
  const grid = el('div', 'token-grid');
  M.KEYS.forEach(k => { const c = el('div', '', UK[k] + ' tokens'); c.append(el('b', '', fmt(usage[k]))); grid.append(c); });
  parent.append(grid);
}
function source(parent, seq, title, anchorId = '') {
  const record = data.nativeMap.get(seq);
  if (record) block(parent, title || `原始记录 · seq ${seq}`, record, false, anchorId);
}
function openEvidenceAnchor(anchorId) {
  const target = $(`#evidence details[data-anchor="${anchorId}"]`);
  if (target) { target.open = true; target.scrollIntoView({behavior: 'smooth', block: 'nearest'}); }
}

const selectedSteps = () => data ? M.selectSteps(data, state.range, state.filter) : [];
const isSelected = (type, id) => state.selection?.type === type && state.selection.id === id;
const viewObject = (type, id) => data?.byId.get(id);
const phaseForStep = step => data.phases.find(p => step >= p.first && step <= p.last);

function select(type, id, opts = {}) {
  state.selection = {type, id};
  if (opts.clearGate !== false) state.selectedGate = null;
  if (opts.orbitView) setOrbitView(opts.orbitView, false);
  renderEvidence(); renderStatus(); renderOrbit(); renderTimeline(); renderAnalysis();
}

function getAllRules() {
  const map = new Map();
  (llmCache.rules || []).forEach(r => map.set(r.id, {...r, origin: 'llm'}));
  userRules.forEach(r => map.set(r.id, {...(map.get(r.id) || {}), ...r}));
  return [...map.values()];
}

function upsertUserRule(rule) {
  const idx = userRules.findIndex(r => r.id === rule.id);
  if (idx >= 0) userRules[idx] = rule; else userRules.unshift(rule);
  state.selectedRuleIds.add(rule.id);
  persistRules();
}

/* ---------- LLM Backend Integration (Zero Mock, Optional Proxy) ---------- */
async function probeLlmServer() {
  try {
    const r = await fetch('/api/llm/config');
    if (!r.ok) throw Error('offline');
    const cfg = await r.json();
    llmStatus = {serverAvailable: true, ...cfg};
    const cr = await fetch('/api/llm/cache');
    if (cr.ok) {
      llmCache = await cr.json();
      (llmCache.rules || []).forEach(rule => { if (rule.status === 'approved') state.selectedRuleIds.add(rule.id); });
    }
  } catch {
    llmStatus = {serverAvailable: false, configured: false, base_url: '', model: '', masked_key: ''};
  }
  updateLlmStatusUi();
  if (data) { renderAnalysis(); renderEvidence(); }
}

function updateLlmStatusUi() {
  const btn = $('#llm-config-btn'), txt = $('#llm-status-text');
  btn.classList.remove('ready', 'offline');
  if (!llmStatus.serverAvailable) { btn.classList.add('offline'); txt.textContent = '模型接口 · 静态模式'; }
  else if (llmStatus.configured) { btn.classList.add('ready'); txt.textContent = `模型 · ${llmStatus.model}`; }
  else { txt.textContent = '配置模型接口'; }
}

function openLlmModal() {
  $('#cfg-base-url').value = llmStatus.base_url || 'https://api.deepseek.com/v1';
  $('#cfg-api-key').value = '';
  $('#cfg-api-key').placeholder = llmStatus.masked_key ? `已保存：${llmStatus.masked_key}（留空保持不变）` : 'sk-...';
  $('#cfg-model').value = llmStatus.model || 'deepseek-chat';
  $('#llm-server-warn').hidden = llmStatus.serverAvailable;
  $('#llm-test-result').textContent = '';
  $('#llm-modal').hidden = false;
}

async function saveLlmConfig() {
  if (!llmStatus.serverAvailable) { toast('请先用 python3 code/orbit/server.py 启动服务'); return; }
  try {
    const payload = {
      base_url: $('#cfg-base-url').value.trim(),
      api_key: $('#cfg-api-key').value.trim() || '__KEEP__',
      model: $('#cfg-model').value.trim()
    };
    const r = await fetch('/api/llm/config', {method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify(payload)});
    const out = await r.json();
    if (!r.ok) { $('#llm-test-result').textContent = '保存失败：' + (out.error || r.status); return; }
    llmStatus = {serverAvailable: true, ...out};
    updateLlmStatusUi();
    $('#llm-test-result').textContent = llmStatus.configured
      ? '✓ 已保存到 code/orbit/llm_config.json！现在可点右上角 × 关闭，在左下「信息总结」点「调用大模型整理」，或在「提示草稿」点「调用大模型提炼高层规则」。'
      : '已保存，但还缺少 API Key 或 Model。';
    toast('大模型接口配置已保存');
    if (data) renderAnalysis();
  } catch (e) { $('#llm-test-result').textContent = '保存出错：' + e.message; }
}

async function testLlmConnection() {
  if (!llmStatus.serverAvailable) { toast('请先用 python3 code/orbit/server.py 启动服务'); return; }
  $('#llm-test-result').textContent = '正在测试连接…';
  try {
    const override = {
      base_url: $('#cfg-base-url').value.trim(),
      api_key: $('#cfg-api-key').value.trim(),
      model: $('#cfg-model').value.trim()
    };
    const r = await fetch('/api/llm/test', {method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify({config: override})});
    const out = await r.json();
    if (!r.ok) { $('#llm-test-result').textContent = '连接失败：' + (out.error || r.status); return; }
    $('#llm-test-result').textContent = `✓ 连接成功 · 模型 ${out.model} · 耗时 ${out.latency_ms} ms`;
  } catch (e) { $('#llm-test-result').textContent = '连接出错：' + e.message; }
}

function buildEvidencePacketForSelection(sel) {
  const o = viewObject(sel.type, sel.id);
  const packet = {run: data.label, selectionType: sel.type, selectionId: sel.id};
  if (sel.type === 'call' && o) {
    const issue = data.issues.find(i => i.callId === o.id);
    const stepObj = data.steps.find(s => s.step === o.step);
    const reasoning = (data.nativeMap.get(stepObj.seq)?.data.message.content || []).filter(b => b.type === 'reasoning').map(b => b.text || '').join('\n').slice(0, 1200);
    const prevEval = data.evaluations.filter(e => e.end <= o.end).at(-1);
    packet.call = {step: o.step, seq: o.seq, resultSeq: o.resultSeq, tool: o.tool, path: o.path, exitCode: o.exitCode, error: o.error, args: data.args(o), result: data.result(o).slice(0, 1800)};
    packet.issue = issue || null;
    packet.reasoningSnippet = reasoning;
    packet.latestEvalAtStep = prevEval ? {index: prevEval.index + 1, step: prevEval.step, status: prevEval.status, failed: prevEval.failed} : null;
  } else if (sel.type === 'evaluation' && o) {
    const r = data.rounds[o.index];
    const relTraces = data.traces.filter(t => t.firstFailEvalId === o.id || t.fixEvalId === o.id || t.prevFailEvalId === o.id);
    packet.evaluation = {index: o.index + 1, name: o.name, step: o.step, kind: o.kind, status: o.status, failed: o.failed, unknownGates: o.unknownGates, metrics: o.evaluation.metrics};
    packet.round = {firstStep: r.firstStep, lastStep: r.lastStep, fixed: r.fixed, still: r.still, metricsIdentical: r.metricsIdentical};
    packet.traces = relTraces;
    packet.diffs = data.diffs.filter(d => d.new === r.name).map(d => ({path: d.path, patch: d.patch.slice(0, 1800)}));
  } else if (sel.type === 'step' && o) {
    const calls = data.calls.filter(c => c.step === o.step);
    const reasoning = (data.nativeMap.get(o.seq)?.data.message.content || []).filter(b => b.type === 'reasoning').map(b => b.text || '').join('\n').slice(0, 1400);
    packet.step = {step: o.step, seq: o.seq, start: o.start, end: o.end, reasoning, calls: calls.map(c => ({seq: c.seq, tool: c.tool, path: c.path, error: c.error, exitCode: c.exitCode, classification: c.classification}))};
    packet.relatedTraces = data.traces.filter(t => t.introSteps.includes(o.step) || t.fixSteps.includes(o.step));
  } else if (sel.type === 'phase' && o) {
    packet.phase = {name: o.name, first: o.first, last: o.last, round: o.round + 1, issues: data.issues.filter(i => i.step >= o.first && i.step <= o.last)};
  }
  return packet;
}

function buildTraceBundleForRules() {
  const evs = data.evaluations.map(e => ({index: e.index + 1, step: e.step, name: e.name, status: e.status, failed: e.failed}));
  const traces = data.traces.map(t => ({
    id: t.id, originKind: t.originKind, introSteps: t.introSteps, firstFailStep: t.firstFailStep,
    fixSteps: t.fixSteps, fixEvalStep: t.fixEvalStep, resolvedGates: t.resolvedGates,
    fixCalls: t.fixCalls.map(f => {
      const fc = data.byId.get(f.callId), a = fc ? data.args(fc) : {};
      return {step: f.step, seq: f.seq, path: f.path, matchMethod: f.matchMethod, old: (a.old_string || '').slice(0, 600), next: (a.new_string || a.content || '').slice(0, 600)};
    })
  }));
  const issues = data.issues.map(i => {
    const c = data.byId.get(i.callId);
    return {step: i.step, seq: c?.seq, category: i.category, action: i.action, command: (data.args(c).command || c?.path || '').slice(0, 260), result: data.result(c).slice(0, 300), recovery: i.recovery, candidateRecoveryStep: i.candidateRecoveryStep};
  });
  const refs = [];
  data.traces.forEach(t => {
    t.introSteps.forEach(st => refs.push({run: data.label, type: 'step', id: `${data.label}:step:${st}`, step: st, label: `${data.label} 引入步 ${st}`}));
    t.fixSteps.forEach(st => refs.push({run: data.label, type: 'step', id: `${data.label}:step:${st}`, step: st, label: `${data.label} 修复步 ${st}`}));
  });
  return {run: data.label, sourceId: state.selection?.id || `${data.label}:run`, evaluations: evs, traces, issues: issues.slice(0, 8), diffs: data.diffs.slice(0, 4).map(d => ({old: d.old, new: d.new, path: d.path, patch: d.patch.slice(0, 1500)})), evidenceRefs: refs};
}

async function runLlmSummarize() {
  if (!llmStatus.serverAvailable || !llmStatus.configured) { openLlmModal(); return; }
  if (llmBusy || !state.selection) return;
  llmBusy = true; renderAnalysis();
  try {
    const cacheKey = `${data.label}:${state.selection.type}:${state.selection.id}`;
    const packet = buildEvidencePacketForSelection(state.selection);
    const r = await fetch('/api/llm/summarize', {method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify({cacheKey, packet})});
    const out = await r.json();
    if (!r.ok) throw Error(out.error || '调用失败');
    llmCache.summaries[cacheKey] = out.summary;
    toast(`大模型整理完成（${out.summary.latency_ms} ms）`);
  } catch (e) { toast('大模型调用失败：' + e.message); }
  finally { llmBusy = false; renderAnalysis(); renderEvidence(); }
}

async function runLlmExtractRules() {
  if (!llmStatus.serverAvailable || !llmStatus.configured) { openLlmModal(); return; }
  if (llmBusy || !data) return;
  llmBusy = true; renderAnalysis();
  try {
    const traceBundle = buildTraceBundleForRules();
    const r = await fetch('/api/llm/extract-rules', {method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify({traceBundle})});
    const out = await r.json();
    if (!r.ok) throw Error(out.error || '调用失败');
    llmCache.rules = [...(llmCache.rules || []), ...(out.rules || [])];
    (out.rules || []).forEach(rule => state.selectedRuleIds.add(rule.id));
    setAnalysisTab('prompt');
    toast(`已提炼 ${out.rules.length} 条高层规则草稿（待人工审核）`);
  } catch (e) { toast('提炼失败：' + e.message); }
  finally { llmBusy = false; renderAnalysis(); }
}

async function runLlmPreflight(taskText, rules) {
  if (!taskText.trim()) { toast('请先输入新相似任务描述'); return; }
  const lower = taskText.toLowerCase();
  const localMatched = rules.filter(r => {
    const keys = [...(r.tags || []), r.title, r.applicableScenario].join(' ').toLowerCase().split(/[\s,，、/]+/).filter(w => w.length >= 2);
    return keys.some(k => lower.includes(k));
  });
  if (!llmStatus.serverAvailable || !llmStatus.configured) {
    state.preflightResult = {
      mode: 'local_match',
      matchedRules: localMatched.map(r => ({ruleId: r.id, title: r.title, whyApplicable: '命中关键词/特征标签：' + (r.tags || []).join(', ')})),
      checklist: localMatched.map(r => `[${r.title}] ${r.ruleText}`),
      systemPromptSnippet: exportRulesMarkdown(localMatched.length ? localMatched : rules)
    };
    renderPromptTab();
    toast('已完成本地规则匹配（配置模型接口后可启用大模型深度预检）');
    return;
  }
  llmBusy = true; renderPromptTab();
  try {
    const r = await fetch('/api/llm/preflight', {method: 'POST', headers: {'Content-Type': 'application/json'}, body: JSON.stringify({taskDescription: taskText, rules})});
    const out = await r.json();
    if (!r.ok) throw Error(out.error || '预检失败');
    state.preflightResult = {mode: 'llm', ...out};
    toast(`大模型相似任务预检完成（${out.latency_ms} ms）`);
  } catch (e) { toast('预检失败：' + e.message); }
  finally { llmBusy = false; renderPromptTab(); }
}

/* ---------- Data Loading ---------- */
async function loadModel(label) {
  if (cache.has(label)) return cache.get(label);
  const run = D.runs.find(r => r.label === label);
  if (!run) throw Error('运行不存在');
  if (!pending.has(label)) {
    pending.set(label, new Promise((resolve, reject) => {
      if (window.ORBIT_EVIDENCE?.[label]) { resolve(); return; }
      const s = document.createElement('script'); s.src = 'evidence/' + run.id + '.js';
      s.onload = () => resolve();
      s.onerror = () => { s.remove(); pending.delete(label); reject(Error('无法读取本地证据，请运行 python3 code/orbit/build.py 后刷新。')); };
      document.head.append(s);
    }));
  }
  await pending.get(label);
  const model = M.adapt(window.ORBIT_EVIDENCE[label], run, D.clusters, A);
  cache.set(label, model);
  return model;
}

async function go(label, restore = null) {
  const ticket = ++loadVersion;
  state.run = label; data = null; state.range = null; state.filter = null; state.selection = null;
  state.selectedGate = null; state.fisheyeOpen = false; hideTip();
  $('#loading').hidden = false; $('#dashboard').hidden = true; $('#error').hidden = true;
  renderRuns();
  try {
    const model = await loadModel(label);
    if (ticket !== loadVersion) return;
    data = model;
    if (restore) {
      state.range = restore.range; state.filter = restore.filter; state.selection = restore.selection;
      state.mode = restore.mode || 'errors'; state.tokenKey = restore.tokenKey || 'outputTokens';
      if (!data.byId.has(state.selection.id) && state.selection.type !== 'group') state.selection = null;
    }
    if (!state.selection) {
      const firstFail = data.evaluations.find(e => e.status === 'FAIL') || data.evaluations[0];
      state.selection = {type: 'evaluation', id: firstFail.id};
    }
    try { history.replaceState(null, '', '#' + label); } catch {}
    $('#loading').hidden = true; $('#dashboard').hidden = false;
    render(); setStatusTab('current');
  } catch (e) {
    if (ticket !== loadVersion) return;
    $('#loading').hidden = true; $('#error').hidden = false; $('#error').textContent = e.message; console.error(e);
  }
}

function renderRuns() {
  clear('#runs');
  D.runs.forEach(r => {
    const b = button(r.label, () => go(r.label));
    b.classList.toggle('on', r.label === state.run);
    b.setAttribute('aria-pressed', String(r.label === state.run));
    $('#runs').append(b);
  });
}

function render() {
  if (!data) return;
  renderSummaryScope(); renderTimeline(); renderBrush(); renderAnalysis(); renderOrbit(); renderEvidence(); renderBookmarks(); renderStatus();
}

function renderSummaryScope() {
  const ss = selectedSteps();
  $('#scope').textContent = `${state.range ? secs(state.range[0]) + '—' + secs(state.range[1]) : '全程'} · ${ss.length} 步${state.filter ? ' · ' + state.filter.label : ''}`;
  $('#clear-filter').hidden = !state.filter;
  $('.active-filter').hidden = !state.range && !state.filter;
}

function applyFilter(records, label) {
  const steps = [...new Set(records.flatMap(r => r.steps))].sort((a, b) => a - b);
  const refs = [...new Set(records.flatMap(r => r.refs || []))];
  state.filter = {steps, label};
  state.selection = {type: 'group', id: data.label + ':group:' + label, steps, refs, label, records: records.map(r => ({id: r.id, value: r.value, labels: r.labels}))};
  render();
}

/* ---------- Top-Left: Timeline & Brush ---------- */
function renderTimeline() {
  if (!data) return;
  const {svg, w} = chart('#timeline', 196), left = 34, right = 10, top = 16, bottom = 148;
  const x = d3.scaleLinear().domain([0, data.duration]).range([left, w - right]);
  const lanes = Object.keys(TL), y = d3.scaleBand().domain(lanes).range([top, bottom - 22]).padding(.3);
  const ss = new Set(selectedSteps().map(s => s.step));
  svg.append('g').attr('class', 'axis').attr('transform', `translate(0,${bottom + 26})`).call(d3.axisBottom(x).ticks(4).tickSizeOuter(0));
  lanes.forEach(k => {
    svg.append('text').attr('x', 2).attr('y', y(k) + y.bandwidth() / 2 + 3).style('font-size', '9.5px').text(TL[k]);
    svg.append('line').attr('x1', left).attr('x2', w - right).attr('y1', y(k) + y.bandwidth()).attr('y2', y(k) + y.bandwidth()).attr('stroke', '#252D36');
  });
  const items = [
    ...data.steps.map(s => ({...s, kind: 'model', type: 'step', stop: s.response})),
    ...data.calls.map(c => ({...c, kind: c.category, type: 'call', stop: c.end})),
    ...data.jobs.map(j => ({...j, id: data.label + ':job:' + j.id, kind: 'background', type: 'step', stop: j.end ?? data.duration, objectId: data.label + ':step:' + j.step}))
  ];
  mark(svg.append('g').selectAll('rect').data(items).join('rect')
    .attr('x', d => x(d.start)).attr('y', d => y(d.kind))
    .attr('width', d => Math.max(1.6, x(d.stop) - x(d.start))).attr('height', y.bandwidth()).attr('rx', 1)
    .attr('fill', d => d.classification?.kind === 'operation' ? STATUS.FAIL : d.classification?.kind === 'unknown' ? STATUS.UNKNOWN : (state.orbitView === 'retroactive' && data.introStepSet.has(d.step) && d.kind === 'change') ? STATUS.UNKNOWN : TC[d.kind])
    .attr('opacity', d => ss.has(d.step) ? .88 : .14)
    .attr('class', d => isSelected(d.type, d.objectId || d.id) ? 'selected-mark' : ''),
    d => `${d.kind === 'background' ? '后台观察区间' : TL[d.kind]} · 步骤 ${d.step}\n${secs(d.start)}—${secs(d.stop)}${d.endMeaning ? '\n' + d.endMeaning : ''}`,
    d => select(d.type, d.objectId || d.id));
  const max = d3.max(data.steps, s => s.usage.outputTokens) || 1;
  svg.append('text').attr('x', 2).attr('y', bottom + 11).style('font-size', '9.5px').text('输出');
  mark(svg.append('g').selectAll('rect').data(data.steps).join('rect')
    .attr('x', s => x(s.start)).attr('y', s => bottom + 16 - s.usage.outputTokens / max * 24)
    .attr('width', s => Math.max(1.5, x(s.end) - x(s.start))).attr('height', s => s.usage.outputTokens / max * 24)
    .attr('fill', '#6a9dab').attr('opacity', s => ss.has(s.step) ? .85 : .14),
    s => `步骤 ${s.step} · 输出 ${fmt(s.usage.outputTokens)} tokens`, s => select('step', s.id));
  mark(svg.append('g').selectAll('path').data(data.evaluations).join('path')
    .attr('d', d3.symbol(d3.symbolDiamond, 42)())
    .attr('transform', e => `translate(${x(e.end)},7)`)
    .attr('fill', e => STATUS[e.unknownGates ? 'UNKNOWN' : e.status] || STATUS.UNKNOWN),
    e => `评测 ${e.index + 1} · ${e.status} · ${e.failed.length} 项失败`, e => select('evaluation', e.id));
  $('#time-label').textContent = state.range
    ? `刷选 ${secs(state.range[0])}—${secs(state.range[1])} · ${ss.size} 步`
    : `全程 ${secs(data.duration)} · ${data.steps.length} 步`;
  const jobs = clear('#jobs');
  data.jobs.forEach(j => {
    const row = el('div');
    row.append(button(`后台任务 ${j.step}：`, () => select('step', data.label + ':step:' + j.step), 'link'), el('span', 'muted', `${secs(j.start)}–${secs(j.end)} · ${j.endMeaning}`));
    jobs.append(row);
  });
}

function renderBrush() {
  const {svg, w} = chart('#brush', 34), x = d3.scaleLinear().domain([0, data.duration]).range([34, w - 10]);
  svg.selectAll('rect').data(data.steps).join('rect').attr('x', s => x(s.start)).attr('y', 4).attr('width', s => Math.max(1, x(s.end) - x(s.start))).attr('height', 20).attr('fill', '#3E5566');
  const brush = d3.brushX().extent([[34, 0], [w - 10, 28]]).on('end', e => {
    if (!e.sourceEvent) return;
    state.range = e.selection ? e.selection.map(x.invert) : null;
    renderSummaryScope(); renderTimeline(); renderAnalysis(); renderOrbit(); renderEvidence(); renderStatus();
  });
  const g = svg.append('g').attr('class', 'time-brush').call(brush);
  brushMove = range => g.call(brush.move, range ? range.map(x) : null);
  if (state.range) brushMove(state.range);
}

/* ---------- Bottom-Left: Problem Analysis (3 Figma Tabs) ---------- */
function setAnalysisTab(tab) {
  state.analysisTab = tab;
  all('#analysis-tabs button').forEach(b => b.classList.toggle('on', b.dataset.tab === tab));
  $('#tab-distribution').hidden = tab !== 'distribution';
  $('#tab-summary').hidden = tab !== 'summary';
  $('#tab-prompt').hidden = tab !== 'prompt';
  if (data) renderAnalysis();
}

function renderAnalysis() {
  if (!data) return;
  $('#rule-count-badge').textContent = getAllRules().length;
  if (state.analysisTab === 'distribution') renderFlow();
  else if (state.analysisTab === 'summary') renderInfoSummary();
  else renderPromptTab();
}

function renderFlow() {
  all('#flow-modes button').forEach(b => b.classList.toggle('on', b.dataset.mode === state.mode));
  $('#token-control').hidden = state.mode !== 'tokens';
  $('#token-key').value = state.tokenKey;
  const base = M.selectSteps(data, state.range, null);
  const flowMode = state.mode === 'tokens' ? 'tokens' : 'errors';
  const subtype = state.mode === 'evals' ? 'evaluations' : 'operations_2col';
  const records = M.flowRecords(data, base, flowMode, subtype, state.tokenKey);
  const total = d3.sum(records, r => r.value);
  const unit = state.mode === 'tokens' ? 'tokens' : state.mode === 'evals' ? '失败验收项' : '次失败调用';
  $('#flow-count-pill').textContent = `${fmt(total)} ${unit}`;
  $('#flow-unit').textContent = state.mode === 'errors' ? `行动 → 问题类型 · ${state.range ? '当前时间范围' : '全程'}（含原因待确认）` : `${fmt(total)} ${unit}`;
  if (!records.length) { clear('#flow').append(el('div', 'empty', '当前范围没有操作问题或对应事件。')); return; }
  const cols = records[0].labels.length;
  const nodes = Array.from({length: cols}, (_, c) => [...new Set(records.map(r => r.labels[c]))].map(label => ({
    label, records: records.filter(r => r.labels[c] === label), value: d3.sum(records.filter(r => r.labels[c] === label), r => r.value)
  })));
  const maxN = Math.max(...nodes.map(n => n.length)), h = Math.max(210, maxN * 34 + 42);
  const {svg, w} = chart('#flow', h, state.mode === 'tokens' ? 440 : 270), top = 30, available = h - top - 16, pad = 14;
  const k = Math.min(...nodes.map(n => (available - pad * (n.length - 1)) / total)), nodeW = 7;
  if (state.mode === 'tokens') svg.style('width', w + 'px');
  const colTitles = state.mode === 'tokens' ? ['回合', '连续阶段', '分项'] : state.mode === 'evals' ? ['评测', '验收类别'] : ['工具行动', '问题类型'];
  nodes.forEach((ns, c) => {
    const x = 14 + (w - 34) * c / (cols - 1);
    svg.append('text').attr('x', x).attr('y', 13).attr('text-anchor', c === cols - 1 ? 'end' : 'start').style('font-size', '10px').attr('fill', '#8292A3').text(colTitles[c]);
    let y = top;
    ns.forEach((n, i) => { n.x = x; n.y = y; n.h = n.value * k; n.c = c; n.color = state.mode === 'tokens' ? ['#88a7dc', '#7bbdbb', '#d1b37a'][c] : COLORS[(i + c * 3) % COLORS.length]; y += n.h + pad; });
  });
  const links = [];
  for (let c = 0; c < cols - 1; c++) {
    const outgoing = new Map(), incoming = new Map();
    for (const a of nodes[c]) for (const b of nodes[c + 1]) {
      const rr = records.filter(r => r.labels[c] === a.label && r.labels[c + 1] === b.label);
      if (!rr.length) continue;
      const value = d3.sum(rr, r => r.value), height = value * k;
      const sy = a.y + (outgoing.get(a) || 0) + height / 2, ty = b.y + (incoming.get(b) || 0) + height / 2;
      outgoing.set(a, (outgoing.get(a) || 0) + height); incoming.set(b, (incoming.get(b) || 0) + height);
      links.push({a, b, records: rr, value, height, sy, ty});
    }
  }
  const path = d => `M${d.a.x + nodeW},${d.sy} C${(d.a.x + d.b.x) / 2},${d.sy} ${(d.a.x + d.b.x) / 2},${d.ty} ${d.b.x},${d.ty}`;
  const filtered = state.filter ? new Set(state.filter.steps) : null;
  svg.append('g').selectAll('path').data(links).join('path').attr('d', path).attr('fill', 'none').attr('stroke', d => d.a.color).attr('stroke-width', d => Math.max(.5, d.height)).attr('opacity', d => filtered && !d.records.some(r => r.steps.some(s => filtered.has(s))) ? .1 : .4);
  mark(svg.append('g').selectAll('path').data(links).join('path').attr('d', path).attr('fill', 'none').attr('stroke', 'transparent').attr('stroke-width', d => Math.max(10, d.height)), d => `${d.a.label} → ${d.b.label}\n${fmt(d.value)} ${unit}`, d => applyFilter(d.records, d.a.label + ' → ' + d.b.label));
  nodes.forEach(ns => ns.forEach(n => {
    const g = svg.append('g').datum(n);
    g.append('rect').attr('x', n.x).attr('y', n.y).attr('width', nodeW).attr('height', Math.max(1.5, n.h)).attr('fill', n.color);
    const tx = n.c === cols - 1 ? n.x - 6 : n.x + 12, anchor = n.c === cols - 1 ? 'end' : 'start';
    const label = n.label.length > 13 ? n.label.slice(0, 12) + '…' : n.label;
    g.append('text').attr('x', tx).attr('y', n.y + Math.min(11, Math.max(9, n.h / 2 + 3))).attr('text-anchor', anchor).style('font-size', '10px').text(`${label} ${short(n.value)}`);
    const hitW = Math.min(96, (w - 34) / (cols - 1) * .6);
    g.append('rect').attr('x', n.c === cols - 1 ? n.x - hitW : n.x - 4).attr('y', n.y - 8).attr('width', hitW + nodeW).attr('height', Math.max(20, n.h + 12)).attr('fill', 'transparent');
    mark(g, d => `${d.label}\n${fmt(d.value)} ${unit}`, d => applyFilter(d.records, d.label));
  }));
}

function buildDeterministicSummary(sel) {
  const o = viewObject(sel.type, sel.id);
  const out = {
    focusLabel: titleOf(data, sel),
    statusLabel: '结构化观测', statusKind: 'badge-observed',
    fact: '', factChips: [],
    explain: '', explainBadge: '尚未调用大模型', explainKind: 'badge-draft', explainChips: [],
    relation: '', relationBadge: '归因：尚不能判定', relationKind: 'warn', relationChips: [],
    shortDigest: ''
  };
  if (sel.type === 'call' && o) {
    const issue = data.issues.find(i => i.callId === o.id);
    const a = data.args(o), res = data.result(o);
    const firstLine = (res.split(/\r?\n/).find(l => l.trim()) || '').slice(0, 110);
    out.focusLabel = `当前焦点：步骤 ${o.step} · ${o.tool}`;
    out.fact = issue
      ? `步骤 ${o.step} 的 ${o.tool} 调用触发「${issue.category}」（${o.exitCode != null ? '退出码 ' + o.exitCode : '工具报错'}）。返回摘要：${firstLine || '无文本输出'}。`
      : `步骤 ${o.step} 的 ${o.tool} 调用正常返回（耗时 ${secs(o.duration)}，输出 ${fmt(o.resultChars)} 字符）${o.path ? '，目标文件 ' + o.path.split('/').at(-1) : ''}。`;
    out.factChips.push({label: `步骤 ${o.step}`, action: () => select('step', `${data.label}:step:${o.step}`)});
    out.factChips.push({label: `返回 seq ${o.resultSeq}`, action: () => openEvidenceAnchor('result')});
    if (issue) {
      out.statusLabel = '解释待确认'; out.statusKind = 'warn';
      out.explain = `规则分类依据：${issue.reason}。点击下方「调用大模型整理」可结合完整命令与返回生成自然语言候选解释。`;
      out.explainBadge = '规则分类'; out.explainKind = 'badge-rule';
      out.explainChips.push({label: '依据：命令 + 返回', action: () => openEvidenceAnchor('args')});
      const firstFail = data.evaluations.find(e => e.status === 'FAIL');
      if (issue.originStep) {
        out.relation = `报错信息指向「${issue.originToken}」，反向匹配到此前步骤 ${issue.originStep} 的源码/配置修改。`;
        out.relationBadge = `候选引入：步骤 ${issue.originStep}`; out.relationKind = 'badge-rule';
        out.relationChips.push({label: `查看引入步 ${issue.originStep}`, cls: 'amber', action: () => select('call', issue.originCallId, {orbitView: 'retroactive'})});
      } else if (firstFail && o.step > firstFail.step) {
        out.relation = `${firstFail.failed.slice(0, 3).join('、')}${firstFail.failed.length > 3 ? ' 等 ' + firstFail.failed.length + ' 项' : ''} 在步骤 ${firstFail.step} 已经未通过；步骤 ${o.step} 位于随后的诊断/修复过程中，不能把这次操作失败归为验收失败的来源。`;
        out.relationBadge = '归因：尚不能判定'; out.relationKind = 'warn';
        out.relationChips.push({label: `评测 ${firstFail.index + 1}（步 ${firstFail.step}）`, action: () => select('evaluation', firstFail.id)});
      } else {
        out.relation = '本次操作问题发生在首次失败评测之前或无直接门控对照，尚不能据此判定它导致了验收失败。';
      }
      if (issue.recoveryCallId || issue.candidateRecoveryCallId) {
        const rid = issue.recoveryCallId || issue.candidateRecoveryCallId;
        const rCall = data.byId.get(rid);
        out.relationChips.push({label: `${issue.recoveryCallId ? '已确认恢复' : '候选恢复'} · 步 ${rCall.step}`, action: () => select('call', rid)});
      }
      out.shortDigest = `${o.tool} 调用出现${issue.category}（seq ${o.seq} → ${o.resultSeq}）。${issue.originStep ? `规则回溯指向步骤 ${issue.originStep}。` : '与验收失败的因果关系未确认。'}`;
    } else {
      const asIntro = data.traces.filter(t => t.introCallIds.includes(o.id));
      const asFix = data.traces.filter(t => t.fixCallIds.includes(o.id));
      if (asIntro.length) {
        const t = asIntro[0];
        out.statusLabel = '候选引入步'; out.statusKind = 'warn';
        out.explain = `本调用写入/修改了 ${o.path.split('/').at(-1)}，其内容被后续修复步 ${t.fixSteps.join('、')} 的 diff 精确匹配替换。`;
        out.explainBadge = 'diff 规则回溯'; out.explainKind = 'badge-rule';
        out.relation = `规则回溯：步骤 ${o.step} 修改的内容与后续评测（步 ${t.firstFailStep} FAIL）及修复（步 ${t.fixSteps.join('、')} → 步 ${t.fixEvalStep} 解决 ${t.resolvedGates.length} 项）直接对应。`;
        out.relationBadge = `候选引入 · 关联 ${t.resolvedGates.length} 项 Gate`; out.relationKind = 'badge-rule';
        out.relationChips.push({label: `失败评测 步 ${t.firstFailStep}`, cls: 'red', action: () => select('evaluation', t.firstFailEvalId, {orbitView: 'retroactive'})});
        out.relationChips.push({label: `修复步 ${t.fixSteps[0]}`, action: () => select('call', t.fixCallIds[0], {orbitView: 'retroactive'})});
        out.shortDigest = `步骤 ${o.step} 修改了 ${o.path.split('/').at(-1)}，被后续修复步 ${t.fixSteps.join('、')} 替换，为候选错误引入点。`;
      } else if (asFix.length) {
        const t = asFix[0];
        out.statusLabel = '有效修复步'; out.statusKind = 'badge-approved';
        out.explain = `本调用修改 ${o.path.split('/').at(-1)} 后，后续评测（步 ${t.fixEvalStep}）中有 ${t.resolvedGates.length} 项失败验收项转为通过。`;
        out.explainBadge = 'diff 规则回溯'; out.explainKind = 'badge-rule';
        out.relation = t.originKind === 'starter_template'
          ? `反向追溯：首次失败评测（步 ${t.firstFailStep}）前未修改过 ${o.path.split('/').at(-1)}，缺陷源自初始模板遗留代码。`
          : `反向追溯：本修复替换的旧代码源自步骤 ${t.introSteps.join('、')}，完整链路为 引入(${t.introSteps.join(',')}) → 失败(${t.firstFailStep}) → 修复(${o.step}) → 验证(${t.fixEvalStep})。`;
        out.relationBadge = t.originKind === 'starter_template' ? '模板遗留修复' : `回溯至步骤 ${t.introSteps.join('、')}`; out.relationKind = 'badge-rule';
        t.introCallIds.forEach(cid => { const ic = data.byId.get(cid); out.relationChips.push({label: `引入步 ${ic.step}`, cls: 'amber', action: () => select('call', cid, {orbitView: 'retroactive'})}); });
        out.shortDigest = `修复修改 ${o.path.split('/').at(-1)}，推动 ${t.resolvedGates.length} 项 gate 改善。`;
      } else {
        out.explain = '常规工具执行，无报错记录。如需语义解读可点击下方调用大模型。';
        out.relation = '未处于已识别的错误引入或修复核心路径中。';
        out.shortDigest = `常规 ${o.tool} 调用（seq ${o.seq} → ${o.resultSeq}），返回正常。`;
      }
    }
  } else if (sel.type === 'evaluation' && o) {
    const relTraces = data.traces.filter(t => t.firstFailEvalId === o.id || t.fixEvalId === o.id || t.prevFailEvalId === o.id);
    out.focusLabel = `当前焦点：评测 ${o.index + 1} · ${o.name}`;
    out.statusLabel = o.status === 'FAIL' ? `${o.failed.length} 项未通过` : o.unknownGates ? '逐项未观测' : '全部通过';
    out.statusKind = o.status === 'FAIL' ? 'fail' : o.unknownGates ? 'warn' : 'pass';
    out.fact = `步骤 ${o.step}（${secs(o.end)}）收到 ${o.kind === 'development' ? '开发评测' : '正式试验'}「${o.name}」反馈，状态 ${o.status}${o.failed.length ? `，失败项：${o.failed.slice(0, 4).join('、')}${o.failed.length > 4 ? ' 等 ' + o.failed.length + ' 项' : ''}` : ''}。`;
    out.factChips.push({label: `步骤 ${o.step}`, action: () => select('step', `${data.label}:step:${o.step}`)});
    out.factChips.push({label: `评测记录 seq ${o.seq}`, action: () => openEvidenceAnchor('eval-raw')});
    if (relTraces.length) {
      const introSteps = [...new Set(relTraces.flatMap(t => t.introSteps))].sort((a, b) => a - b);
      const fixSteps = [...new Set(relTraces.flatMap(t => t.fixSteps))].sort((a, b) => a - b);
      const isStarter = relTraces.every(t => t.originKind === 'starter_template');
      out.explain = isStarter
        ? `反向 diff 检查显示，首次失败前 Agent 未修改被修复文件（${relTraces[0].fixCalls.map(f => f.path.split('/').at(-1)).join('、')}），因此问题属于初始模板遗留，在步骤 ${fixSteps.join('、')} 完成修复。`
        : `基于修复回合 diff 反向匹配，本次失败关联的候选引入步为步骤 ${introSteps.join('、')}，有效修复发生在步骤 ${fixSteps.join('、')}（已自动剔除纯诊断打印改动）。`;
      out.explainBadge = 'diff 规则回溯'; out.explainKind = 'badge-rule';
      out.relation = isStarter
        ? `起源判定：初始模板遗留 → 评测 ${o.index + 1}（步 ${o.step}）发现 → 步 ${fixSteps.join('、')} 修复。`
        : `完整溯源链：引入步 ${introSteps.join('、')} ⇢ 首次失败（步 ${relTraces[0].firstFailStep}）⇢ 修复步 ${fixSteps.join('、')} ⇢ 改善评测。`;
      out.relationBadge = isStarter ? '起源：初始模板遗留' : `候选引入：步 ${introSteps.join('、')}`; out.relationKind = 'badge-rule';
      relTraces.forEach(t => {
        t.introCallIds.forEach(cid => { const ic = data.byId.get(cid); out.relationChips.push({label: `引入步 ${ic.step}`, cls: 'amber', action: () => select('call', cid, {orbitView: 'retroactive'})}); });
        t.fixCallIds.forEach(cid => { const fc = data.byId.get(cid); out.relationChips.push({label: `修复步 ${fc.step}`, action: () => select('call', cid, {orbitView: 'retroactive'})}); });
      });
      out.shortDigest = out.relation;
    } else {
      const r = data.rounds[o.index];
      out.explain = r?.metricsIdentical ? '本回合与前次评测指标完全一致（仅加入诊断输出，尚未产生性能改善）。' : '暂无额外修复回溯链。';
      out.relation = o.status === 'PASS' ? '本评测已通过。' : '原因尚待进一步核查，可展开下方快照差异或调用大模型协助整理。';
      out.shortDigest = out.fact;
    }
  } else if (sel.type === 'step' && o) {
    const calls = data.calls.filter(c => c.step === o.step);
    const issues = data.issues.filter(i => i.step === o.step);
    const relTraces = data.traces.filter(t => t.introSteps.includes(o.step) || t.fixSteps.includes(o.step));
    out.focusLabel = `当前焦点：步骤 ${o.step}`;
    out.fact = `步骤 ${o.step}（${secs(o.start)}–${secs(o.end)}）包含 ${calls.length} 次工具调用，输出 ${fmt(o.usage.outputTokens)} tokens，当前累计上下文 ${fmt(o.context)} tokens。`;
    calls.slice(0, 3).forEach(c => out.factChips.push({label: `${c.tool} · seq ${c.seq}`, action: () => select('call', c.id)}));
    if (issues.length) {
      out.statusLabel = issues[0].category; out.statusKind = 'fail';
      out.explain = `本步存在 ${issues.length} 次操作问题（${issues.map(i => i.category).join('、')}）。点击具体 Action 查看命令与返回。`;
      out.relation = '操作问题需对照评测时序判断与验收失败的关系，切勿直接等同于验收根因。';
    } else if (relTraces.length) {
      const isIntro = relTraces.some(t => t.introSteps.includes(o.step));
      out.statusLabel = isIntro ? '候选引入步' : '修复步'; out.statusKind = isIntro ? 'warn' : 'pass';
      out.explain = isIntro ? `本步写入的源码/配置在后续修复回合中被直接替换。` : `本步修改了核心源码/配置并推动后续评测失败项下降。`;
      out.explainBadge = 'diff 规则回溯'; out.explainKind = 'badge-rule';
      out.relation = relTraces.map(t => `关联 ${t.resolvedGates.length} 项 gate（失败步 ${t.firstFailStep} → 验证步 ${t.fixEvalStep}）`).join('；');
      out.relationBadge = isIntro ? '候选引入步' : '有效修复步'; out.relationKind = 'badge-rule';
    } else {
      out.explain = '本步未触发操作错误，也未在修复 diff 回溯中命中。';
      out.relation = `所属阶段：${phaseForStep(o.step)?.name || '未分组'}。`;
    }
    out.shortDigest = out.fact;
  } else {
    out.fact = `当前选择「${out.focusLabel}」，涵盖 ${sel.type === 'phase' && o ? o.steps.length : (sel.steps?.length || selectedSteps().length)} 个步骤。`;
    out.explain = '点击单个步骤、操作偏离或失败评测，可查看细粒度事实、反向溯源或调用大模型整理。';
    out.relation = '聚合视图仅展示区间统计，不推演单一因果。';
    out.shortDigest = out.fact;
  }
  return out;
}

function renderInfoSummary() {
  const host = clear('#summary-view');
  if (!state.selection) { host.append(el('div', 'empty', '在轨道、时间图或事件分布中点击对象以查看信息总结。')); return; }
  const det = buildDeterministicSummary(state.selection);
  const cacheKey = `${data.label}:${state.selection.type}:${state.selection.id}`;
  const llm = llmCache.summaries?.[cacheKey];

  const head = el('div', 'summary-head');
  head.append(pill(det.focusLabel, 'focus-pill'), pill(llm ? '模型草稿 · 待确认' : det.statusLabel, llm ? 'badge-draft' : det.statusKind));
  host.append(head);

  // Check if focus is outside brushed range
  if (state.range) {
    const o = viewObject(state.selection.type, state.selection.id);
    if (o && o.end != null && (o.end < state.range[0] || o.start > state.range[1])) {
      host.append(el('div', 'chain warn-box', '焦点位于当前刷选时间范围外（已保留焦点，未改动范围）。'));
    }
  }

  // 01 Observed Fact
  const s1 = el('div', 'summary-sec');
  const h1 = el('div', 'summary-sec-head'); h1.append(el('strong', '', '01 观察到的事实'), pill('观测', 'badge-observed'));
  s1.append(h1, el('p', '', llm?.observedFact || det.fact));
  if (det.factChips.length) {
    const r = el('div', 'chip-row'); det.factChips.forEach(c => r.append(button(c.label, c.action, 'chip ' + (c.cls || '')))); s1.append(r);
  }
  host.append(s1);

  // 02 Candidate Explanation
  const s2 = el('div', 'summary-sec');
  const h2 = el('div', 'summary-sec-head');
  h2.append(el('strong', '', '02 候选解释'), pill(llm ? `模型草稿 · ${llm.model}` : det.explainBadge, llm ? 'badge-draft' : det.explainKind));
  s2.append(h2, el('p', '', llm?.candidateExplanation || det.explain));
  const r2 = el('div', 'chip-row');
  det.explainChips.forEach(c => r2.append(button(c.label, c.action, 'chip ' + (c.cls || ''))));
  const llmBtn = button(llmBusy ? '调用大模型中…' : (llm ? '重新用大模型整理' : (llmStatus.configured ? '调用大模型整理' : '配置模型接口以生成')), runLlmSummarize, 'chip amber');
  llmBtn.disabled = llmBusy;
  r2.append(llmBtn);
  s2.append(r2);
  host.append(s2);

  // 03 Relation to Evaluation
  const s3 = el('div', 'summary-sec');
  const h3 = el('div', 'summary-sec-head');
  h3.append(el('strong', '', '03 与验收问题的关系'), pill(llm?.relationBadge || det.relationBadge, det.relationKind));
  s3.append(h3, el('p', '', llm?.relationToEval || det.relation));
  if (det.relationChips.length) {
    const r = el('div', 'chip-row'); det.relationChips.forEach(c => r.append(button(c.label, c.action, 'chip ' + (c.cls || '')))); s3.append(r);
  }
  host.append(s3);

  const actions = el('div', 'summary-actions');
  actions.append(
    button('查看关联证据', () => { $('#evidence').scrollIntoView({behavior: 'smooth', block: 'nearest'}); if (state.orbitView !== 'retroactive' && data.traces.length) setOrbitView('retroactive'); }),
    button('整理为提示草稿', () => setAnalysisTab('prompt'), 'primary-btn')
  );
  host.append(actions);
}

/* ---------- Prompt Draft, Human Review & Similar-Task Execution ---------- */
function setPromptSubTab(sub) {
  state.promptSubTab = sub;
  all('#prompt-subtabs button').forEach(b => b.classList.toggle('on', b.dataset.subtab === sub));
  $('#prompt-draft-view').hidden = sub !== 'draft';
  $('#prompt-library-view').hidden = sub !== 'library';
  if (data) renderPromptTab();
}

function findMatchingSimilarRuns(rule) {
  const tags = [...(rule.tags || []), rule.title || '', rule.applicableScenario || ''].join(' ').toLowerCase();
  const hits = [];
  for (const r of D.runs) {
    if (r.label === rule.run) continue;
    const m = cache.get(r.label);
    if (!m) continue;
    const failedGates = [...new Set(m.evaluations.flatMap(e => e.failed))];
    const files = [...new Set(m.traces.flatMap(t => t.fixCalls.map(f => f.path.split('/').at(-1))))];
    const issueCats = [...new Set(m.issues.map(i => i.category))];
    const matchedGates = failedGates.filter(g => tags.includes(g.toLowerCase()));
    const matchedFiles = files.filter(f => tags.includes(f.toLowerCase()));
    const matchedCats = issueCats.filter(c => tags.includes(c.toLowerCase()));
    if (matchedGates.length || matchedFiles.length || matchedCats.length) {
      const firstFail = m.evaluations.find(e => e.status === 'FAIL');
      hits.push({
        run: r.label,
        reason: [...matchedGates.map(g => '同类失败 Gate: ' + g), ...matchedFiles.map(f => '同类文件: ' + f), ...matchedCats.map(c => '同类操作问题: ' + c)].join(' · '),
        evalStep: firstFail?.step
      });
    }
  }
  return hits;
}

function exportRulesMarkdown(rules) {
  if (!rules.length) return '# 暂无已选规则';
  return '# Agent 相似任务执行前高层规则（来自 ORBIT 真实轨迹审核）\n\n' + rules.map((r, i) =>
    `## ${i + 1}. ${r.title} [${r.status === 'approved' ? '人工已审核' : '草稿'}]\n` +
    `- **适用情境**：${r.applicableScenario || '未填写'}\n` +
    `- **执行/检查规则**：${r.ruleText}\n` +
    (r.antiPattern ? `- **历史反例**：${r.antiPattern}\n` : '') +
    (r.fixPattern ? `- **有效修正**：${r.fixPattern}\n` : '') +
    `- **证据与边界**：${r.evidenceSummary || r.run || '本地轨迹'}；${r.boundary || '预防性建议，未验证跨任务收益。'}`
  ).join('\n\n');
}

function createManualDraftFromContext() {
  const traces = data.traces;
  const gates = [...new Set(traces.flatMap(t => t.resolvedGates))];
  const files = [...new Set(traces.flatMap(t => t.fixCalls.map(f => f.path.split('/').at(-1))))];
  const rule = {
    id: `rule:manual:${data.label}:${Date.now()}`,
    run: data.label,
    sourceId: state.selection?.id || `${data.label}:run`,
    title: `${data.label} 修正经验规则`,
    applicableScenario: files.length ? `修改 ${files.join(' / ')} 并涉及验收项 ${gates.slice(0, 3).join('、')} 的相似任务。` : `执行 ${data.label} 同类任务与工具调用时。`,
    ruleText: '',
    antiPattern: traces.length ? `在 ${data.label} 首次评测（步骤 ${traces[0].firstFailStep}）中出现 ${gates.slice(0, 3).join('、')} 失败。` : '',
    fixPattern: traces.length ? `步骤 ${traces.flatMap(t => t.fixSteps).join('、')} 修改 ${files.join('、')} 后评测转通过。` : '',
    tags: [...gates.slice(0, 4), ...files.slice(0, 2)],
    evidenceSummary: `依据：${data.label} 真实执行记录（${traces.length ? '引入步 ' + (traces.flatMap(t => t.introSteps).join('、') || '模板遗留') + ' → 修复步 ' + traces.flatMap(t => t.fixSteps).join('、') : titleOf(data, state.selection)}）`,
    boundary: '预防性检查建议，待人工审核，尚未经跨任务统计验证。',
    evidenceRefs: traces.flatMap(t => t.fixSteps.map(st => ({run: data.label, type: 'step', id: `${data.label}:step:${st}`, step: st, label: `${data.label} 步 ${st}`}))),
    status: 'draft'
  };
  upsertUserRule(rule);
  state.editingRuleId = rule.id;
  renderPromptTab();
}

function renderPromptTab() {
  const allRules = getAllRules();
  $('#rule-count-badge').textContent = allRules.length;
  if (state.promptSubTab === 'draft') {
    const host = clear('#prompt-draft-view');
    const runRules = allRules.filter(r => r.run === data.label);
    const activeRule = runRules.find(r => r.id === state.editingRuleId) || runRules[0];
    if (!activeRule) {
      const box = el('div', 'prompt-card');
      box.append(
        el('h3', '', '用于相似任务的高层检查提示'),
        pill('尚未整理提示', 'badge-draft'),
        el('p', 'meta', `当前运行 ${data.label} 已完成真实数据溯源（${data.traces.length} 条修复溯源链，${data.issues.length} 次操作问题），尚未生成高层规则草稿。`),
        el('p', 'meta', '未配置大模型前不填充编造示例；你可以配置大模型接口一键从真实修复 Diff 提炼，或手动起草。')
      );
      const act = el('div', 'prompt-actions');
      const genBtn = button(llmBusy ? '大模型提炼中…' : (llmStatus.configured ? '调用大模型提炼高层规则' : '配置模型接口并提炼'), runLlmExtractRules, 'primary-btn');
      genBtn.disabled = llmBusy;
      act.append(genBtn, button('手动起草规则', createManualDraftFromContext));
      box.append(act);
      host.append(box);
      return;
    }

    const editing = state.editingRuleId === activeRule.id;
    const card = el('div', 'prompt-card');
    const top = el('div', 'summary-head');
    top.append(el('h3', '', activeRule.title), pill(activeRule.status === 'approved' ? '已保存 · 人工已审核' : '草稿 · 待人工审核', activeRule.status === 'approved' ? 'badge-approved' : 'badge-draft'));
    card.append(top);

    if (editing) {
      const fTitle = el('div', 'prompt-field'); fTitle.append(el('label', '', '规则标题')); const iTitle = el('input'); iTitle.value = activeRule.title; fTitle.append(iTitle);
      const fSc = el('div', 'prompt-field'); fSc.append(el('label', '', '适用情境')); const iSc = el('textarea'); iSc.value = activeRule.applicableScenario; fSc.append(iSc);
      const fRule = el('div', 'prompt-field'); fRule.append(el('label', '', '建议提示（高层规则正文）')); const iRule = el('textarea'); iRule.value = activeRule.ruleText; iRule.placeholder = '输入针对相似任务的可执行检查规则…'; fRule.append(iRule);
      const fTags = el('div', 'prompt-field'); fTags.append(el('label', '', '匹配特征标签（逗号分隔，用于自动匹配相似任务）')); const iTags = el('input'); iTags.value = (activeRule.tags || []).join(', '); fTags.append(iTags);
      const fBound = el('div', 'prompt-field'); fBound.append(el('label', '', '证据与边界')); const iBound = el('textarea'); iBound.value = activeRule.boundary; fBound.append(iBound);
      card.append(fTitle, fSc, fRule, fTags, fBound);
      const act = el('div', 'prompt-actions');
      act.append(
        button('保存修改', () => {
          upsertUserRule({...activeRule, title: iTitle.value.trim() || activeRule.title, applicableScenario: iSc.value.trim(), ruleText: iRule.value.trim(), tags: iTags.value.split(/[,，]/).map(s => s.trim()).filter(Boolean), boundary: iBound.value.trim()});
          state.editingRuleId = null; toast('草稿已保存'); renderPromptTab();
        }, 'primary-btn'),
        button('取消', () => { state.editingRuleId = null; renderPromptTab(); })
      );
      card.append(act);
    } else {
      const mkField = (lbl, txt) => { const d = el('div', 'prompt-field'); d.append(el('label', '', lbl), el('p', '', txt || '（未填写，点击编辑补充）')); return d; };
      card.append(
        mkField('适用情境', activeRule.applicableScenario),
        mkField('建议提示', activeRule.ruleText),
        mkField('证据与边界', `${activeRule.evidenceSummary || ''}${activeRule.evidenceSummary ? '\n' : ''}${activeRule.boundary || ''}`)
      );
      if (activeRule.tags?.length) {
        const tr = el('div', 'chip-row'); activeRule.tags.forEach(t => tr.append(pill(t))); card.append(tr);
      }
      const act = el('div', 'prompt-actions');
      act.append(
        button('编辑', () => { state.editingRuleId = activeRule.id; renderPromptTab(); }),
        button('确认保存', () => { upsertUserRule({...activeRule, status: 'approved'}); toast('已标记为「人工已审核」并加入规则库'); renderPromptTab(); }, 'primary-btn'),
        button('复制草稿', () => { navigator.clipboard?.writeText(exportRulesMarkdown([activeRule])); toast('已复制到剪贴板'); }),
        button(llmBusy ? '提炼中…' : 'LLM 再提炼', runLlmExtractRules)
      );
      card.append(act);
    }
    host.append(card);
    if (runRules.length > 1) {
      const sw = el('div', 'row-buttons');
      runRules.forEach((r, idx) => sw.append(button(`规则 ${idx + 1}：${r.title.slice(0, 10)}`, () => { state.editingRuleId = r.id; renderPromptTab(); }, r.id === activeRule.id ? 'on' : '')));
      host.append(sw);
    }
  } else {
    renderPromptLibrary(allRules);
  }
}

function renderPromptLibrary(allRules) {
  const host = clear('#prompt-library-view');
  // Preload other runs in background for real cross-run similarity matching
  D.runs.forEach(r => { if (!cache.has(r.label)) loadModel(r.label).then(() => { if (state.analysisTab === 'prompt' && state.promptSubTab === 'library') renderPromptLibrary(getAllRules()); }).catch(() => {}); });

  if (!allRules.length) {
    host.append(el('div', 'empty', '规则库为空。请先在「当前草稿」调用大模型从真实修复记录提炼规则，或手动起草规则。'));
    return;
  }
  const chosen = allRules.filter(r => state.selectedRuleIds.has(r.id));
  allRules.forEach(r => {
    const item = el('div', 'rule-item');
    const head = el('div', 'rule-item-head');
    const lbl = el('label');
    const cb = el('input'); cb.type = 'checkbox'; cb.checked = state.selectedRuleIds.has(r.id);
    cb.onchange = () => { if (cb.checked) state.selectedRuleIds.add(r.id); else state.selectedRuleIds.delete(r.id); renderPromptLibrary(getAllRules()); };
    lbl.append(cb, document.createTextNode(`${r.run || '通用'} · ${r.title}`));
    head.append(lbl, pill(r.status === 'approved' ? '人工已审核' : '草稿', r.status === 'approved' ? 'badge-approved' : 'badge-draft'));
    item.append(head, el('p', 'meta', r.ruleText || '（暂无正文）'));
    const hits = findMatchingSimilarRuns(r);
    if (hits.length) {
      const mbox = el('div', 'rule-match-box');
      mbox.append(el('strong', '', '跨运行相似任务命中：'));
      hits.forEach(h => {
        const row = el('div', 'row-buttons');
        row.append(el('span', '', `${h.run}（${h.reason}）`), button(`跳转对照 ${h.run}`, () => { go(h.run); setOrbitView('retroactive', false); }));
        mbox.append(row);
      });
      item.append(mbox);
    }
    const row = el('div', 'row-buttons');
    if (r.status !== 'approved') row.append(button('审核通过', () => { upsertUserRule({...r, status: 'approved'}); renderPromptTab(); }));
    row.append(button('编辑', () => { state.editingRuleId = r.id; setPromptSubTab('draft'); }));
    row.append(button('删除', () => { userRules = userRules.filter(x => x.id !== r.id); llmCache.rules = (llmCache.rules || []).filter(x => x.id !== r.id); state.selectedRuleIds.delete(r.id); persistRules(); renderPromptTab(); }));
    item.append(row);
    host.append(item);
  });

  // Export selected rules for Agent execution in similar tasks
  const exportTargets = chosen.length ? chosen : allRules;
  const expRow = el('div', 'row-buttons');
  expRow.append(
    button(`复制 System Prompt (${exportTargets.length})`, () => { navigator.clipboard?.writeText(exportRulesMarkdown(exportTargets)); toast('已复制为 Agent System Prompt'); }, 'primary-btn'),
    button('复制 AGENTS.md', () => { navigator.clipboard?.writeText('<!-- ORBIT Approved Rules -->\n' + exportRulesMarkdown(exportTargets)); toast('已复制为 AGENTS.md 片段'); }),
    button('下载 JSON', () => {
      const blob = new Blob([JSON.stringify({exportedAt: new Date().toISOString(), rules: exportTargets}, null, 2)], {type: 'application/json'});
      const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = 'orbit-approved-rules.json'; a.click();
    })
  );
  host.append(expRow);

  // Pre-flight check for a new similar task
  const pf = el('div', 'preflight-box');
  pf.append(el('h3', '', '相似任务执行前预检（Pre-flight Check）'), el('p', 'meta', '输入即将执行的相似任务需求或配置说明，按已选规则做风险预检并生成注入提示。'));
  const presets = el('div', 'chip-row');
  presets.append(
    button('示例：对日保持 sun_hold_rate 调优', () => { state.preflightInput = '新任务：在 AcGuidance.c 中实现太阳捕获与保持模式，需满足 sun_hold_rate < 0.1 deg/s。'; renderPromptTab(); }, 'chip'),
    button('示例：飞轮 200rpm 启旋与机动链', () => { state.preflightInput = '新任务：配置 work_mode_table.json 四轮 200rpm 零净动量启旋（spinup_200rpm_nullspace）及 60s 内 45 度机动（slew_45deg_by_60s）。'; renderPromptTab(); }, 'chip')
  );
  pf.append(presets);
  const ta = el('textarea'); ta.value = state.preflightInput; ta.placeholder = '输入新相似任务描述、目标文件或关注验收门控…';
  ta.oninput = () => { state.preflightInput = ta.value; };
  pf.append(ta);
  const pfBtn = button(llmBusy ? '大模型预检中…' : (llmStatus.configured ? '调用大模型执行前预检' : '本地规则匹配预检'), () => runLlmPreflight(state.preflightInput, exportTargets), 'primary-btn');
  pfBtn.disabled = llmBusy;
  pf.append(pfBtn);
  if (state.preflightResult) {
    const res = state.preflightResult;
    const out = el('div', 'chain');
    out.append(el('b', '', res.mode === 'llm' ? `大模型预检清单（${res.model}）` : '本地特征匹配清单'));
    (res.checklist || []).forEach(c => out.append(el('p', '', '• ' + c)));
    if (!res.checklist?.length) out.append(el('p', '', '未命中规则库关键词，建议补充更多标签或配置大模型做语义预检。'));
    if (res.systemPromptSnippet) {
      out.append(button('复制注入提示片段', () => { navigator.clipboard?.writeText(res.systemPromptSnippet); toast('已复制注入提示'); }));
    }
    pf.append(out);
  }
  host.append(pf);
}

/* ---------- Center: Satellite Orbit + Retroactive Trace + Fisheye ---------- */
function setOrbitView(view, shouldRender = true) {
  state.orbitView = view;
  all('#orbit-view-modes button').forEach(b => b.classList.toggle('on', b.dataset.orbitView === view));
  $('#orbit-caption').textContent = view === 'retroactive'
    ? '回溯视角：琥珀环=候选引入步，虚线带=潜在偏离区间，虚线弧=引入⇢失败，青线弧=修复⇢验证；不改动原观测口径。'
    : '观测视角：轨道主体与原版一致，主轨迹仅从收到失败反馈的步骤起偏移；切换回溯视角可追溯引入步。';
  if (shouldRender && data) { renderOrbit(); renderTimeline(); }
}

function orbitLayout() {
  const W = 800, H = 660, cx = 400, cy = 322, rx = 262, ry = 216;
  const points = [], N = 1800; let len = 0;
  for (let i = 0; i <= N; i++) {
    const a = -Math.PI / 2 + i / N * Math.PI * 2, x = cx + rx * Math.cos(a), y = cy + ry * Math.sin(a);
    if (i) len += Math.hypot(x - points[i - 1].x, y - points[i - 1].y);
    points.push({x, y, a, len});
  }
  const baseAt = f => points[Math.min(N, d3.bisector(d => d.len).left(points, Math.min(.999999, Math.max(0, f)) * len))];
  const max = d3.max(data.phases, p => p.usage.outputTokens) || 1;
  const ps = data.phases.map(p => {
    const r = Math.sqrt(9 * 9 + (p.usage.outputTokens / max) * (27 * 27 - 9 * 9));
    const ringR = r + 13, extra = Math.max(0, Math.ceil((p.steps.length - Math.floor(2 * Math.PI * ringR / 10)) / Math.floor(2 * Math.PI * (ringR + 10) / 10)));
    return {...p, r, foot: ringR + extra * 10 + 9};
  });
  const slots = [];
  ps.forEach((p, i) => {
    slots.push({phase: p, weight: 2 * p.foot + 20});
    if (!ps[i + 1] || ps[i + 1].round !== p.round) { const e = data.evaluations[p.round]; if (e) slots.push({evaluation: e, weight: 48}); }
  });
  const total = d3.sum(slots, s => s.weight), scale = Math.min(1, len * .91 / total);
  let cumulative = 0;
  slots.forEach(s => { s.from = cumulative / total * .94; s.to = (cumulative + s.weight) / total * .94; s.mid = (s.from + s.to) / 2; cumulative += s.weight; });
  const evMeta = slots.filter(s => s.evaluation).map(s => ({position: s.mid, status: s.evaluation.status, unknownGates: s.evaluation.unknownGates}));
  const at = f => {
    const b = baseAt(f), d = M.feedbackOffset(evMeta, f);
    let nx = Math.cos(b.a) / rx, ny = Math.sin(b.a) / ry, n = Math.hypot(nx, ny);
    return {...b, x: b.x + nx / n * d, y: b.y + ny / n * d, nx: nx / n, ny: ny / n};
  };
  const stepPos = new Map(), evalPos = new Map();
  slots.forEach(s => {
    s.point = at(s.mid);
    if (s.evaluation) evalPos.set(s.evaluation.id, {x: s.point.x, y: s.point.y, f: s.mid, a: s.point.a});
    if (s.phase) {
      const p = s.phase; p.x = s.point.x; p.y = s.point.y; p.a = s.point.a; p.f = s.mid; p.r *= scale; p.foot *= scale;
      let index = 0, ring = 0;
      while (index < p.steps.length) {
        const rr = (p.r / scale + 13 + ring * 10) * scale, cap = Math.max(5, Math.floor(2 * Math.PI * rr / (9 * scale))), n = Math.min(cap, p.steps.length - index);
        for (let i = 0; i < n; i++) {
          const st = p.steps[index++], a = -Math.PI / 2 + i / n * 2 * Math.PI;
          const issue = data.issues.find(q => q.step === st.step), bad = issue?.kind === 'operation', off = bad ? 28 : 0;
          p.moons ||= [];
          const moon = {step: st, x: p.x + (rr + off) * Math.cos(a), y: p.y + (rr + off) * Math.sin(a), bx: p.x + rr * Math.cos(a), by: p.y + rr * Math.sin(a), issue, f: s.from + (s.to - s.from) * (index / p.steps.length)};
          p.moons.push(moon);
          stepPos.set(st.step, moon);
        }
        ring++;
      }
    }
  });
  return {W, H, cx, cy, rx, ry, ps, slots, at, baseAt, stepPos, evalPos};
}

function renderOrbit() {
  if (!data) return;
  const L = orbitLayout(), host = clear('#orbit');
  const svg = d3.select(host).append('svg').attr('viewBox', `0 0 ${L.W} ${L.H}`).attr('role', 'img').attr('aria-label', '任务阶段轨道，顺时针排列');
  const selected = new Set(selectedSteps().map(s => s.step));
  const defs = svg.append('defs');
  [['deviation-arrow', STATUS.FAIL], ['trace-intro-arrow', STATUS.UNKNOWN], ['trace-fix-arrow', STATUS.PASS]].forEach(([id, fill]) => {
    defs.append('marker').attr('id', id).attr('viewBox', '0 -3 6 6').attr('refX', 5).attr('refY', 0).attr('markerWidth', 6).attr('markerHeight', 6).attr('orient', 'auto')
      .append('path').attr('d', 'M0,-3L6,0L0,3').attr('fill', fill);
  });

  // Base dashed ellipse
  svg.append('ellipse').attr('cx', L.cx).attr('cy', L.cy).attr('rx', L.rx).attr('ry', L.ry).attr('fill', 'none').attr('stroke', '#364454').attr('stroke-dasharray', '3 5');

  // Retroactive Latent-Drift Halo (only in retroactive view)
  const activeGateTraces = state.selectedGate ? (data.gateTraces[state.selectedGate] || []) : data.traces;
  if (state.orbitView === 'retroactive' && activeGateTraces.length) {
    const intervals = activeGateTraces.map(t => {
      const fromF = t.earliestIntroStep ? (L.stepPos.get(t.earliestIntroStep)?.f ?? 0) : 0;
      const toF = L.evalPos.get(t.firstFailEvalId)?.f ?? .5;
      return {from: Math.min(fromF, toF), to: toF, originKind: t.originKind};
    }).filter(iv => iv.to > iv.from);
    intervals.forEach(iv => {
      const pts = d3.range(iv.from, iv.to + .0001, .003).map(f => {
        const b = L.at(f), extra = M.retroactiveOffset([iv], f);
        return [b.x + b.nx * extra, b.y + b.ny * extra];
      });
      svg.append('path').attr('d', d3.line()(pts)).attr('fill', 'none')
        .attr('stroke', STATUS.UNKNOWN).attr('stroke-width', 3).attr('stroke-dasharray', '5 4').attr('opacity', .68);
    });
    if (activeGateTraces.some(t => t.originKind === 'starter_template')) {
      const st = L.at(0);
      svg.append('text').attr('x', st.x).attr('y', st.y - 46).attr('text-anchor', 'middle').style('font-size', '10px').style('fill', STATUS.UNKNOWN).text('起点即存在（初始模板遗留）');
    }
  }

  // Main observed orbit segments
  const evSlots = L.slots.filter(s => s.evaluation);
  const boundaries = [{f: 0, status: 'UNVERIFIED'}, ...evSlots.map(s => ({f: s.mid, status: s.evaluation.unknownGates ? 'UNKNOWN' : s.evaluation.status})), {f: .96, status: null}];
  for (let i = 0; i < boundaries.length - 1; i++) {
    const a = boundaries[i], b = boundaries[i + 1], pts = d3.range(a.f, b.f + .0001, .002).map(f => { const p = L.at(f); return [p.x, p.y]; });
    svg.append('path').attr('d', d3.line()(pts)).attr('fill', 'none').attr('stroke', STATUS[a.status] || STATUS.UNKNOWN).attr('stroke-width', 2).attr('opacity', .85);
  }

  // Retroactive Causal Trace Arcs (Intro -> Fail Eval -> Fix -> Pass Eval)
  if (state.orbitView === 'retroactive') {
    const arcLayer = svg.append('g').attr('class', 'trace-arcs');
    const quadArc = (p1, p2, pull = .38) => {
      const mx = (p1.x + p2.x) / 2, my = (p1.y + p2.y) / 2;
      const qx = mx + (L.cx - mx) * pull, qy = my + (L.cy - my) * pull;
      return `M${p1.x},${p1.y} Q${qx},${qy} ${p2.x},${p2.y}`;
    };
    data.traces.forEach(t => {
      const highlighted = !state.selectedGate || activeGateTraces.includes(t);
      const op = highlighted ? .86 : .14;
      const failPt = L.evalPos.get(t.firstFailEvalId), passPt = L.evalPos.get(t.fixEvalId);
      if (failPt) {
        t.introSteps.forEach(st => {
          const p1 = L.stepPos.get(st);
          if (!p1) return;
          mark(arcLayer.append('path').datum(t).attr('d', quadArc(p1, failPt, .34))
            .attr('fill', 'none').attr('stroke', STATUS.UNKNOWN).attr('stroke-width', highlighted ? 2 : 1.2)
            .attr('stroke-dasharray', '5 3').attr('opacity', op).attr('marker-end', 'url(#trace-intro-arrow)'),
            () => `候选引入溯源（规则匹配）\n步骤 ${st} ⇢ 失败评测（步 ${t.firstFailStep}）\n关联 ${t.resolvedGates.length} 项 gate`,
            () => select('step', `${data.label}:step:${st}`, {clearGate: false}));
        });
      }
      if (passPt) {
        t.fixSteps.forEach(st => {
          const p1 = L.stepPos.get(st);
          if (!p1) return;
          mark(arcLayer.append('path').datum(t).attr('d', quadArc(p1, passPt, .24))
            .attr('fill', 'none').attr('stroke', STATUS.PASS).attr('stroke-width', highlighted ? 2 : 1.2)
            .attr('opacity', op).attr('marker-end', 'url(#trace-fix-arrow)'),
            () => `有效修复关联\n步骤 ${st} → 评测（步 ${t.fixEvalStep}）\n解决 ${t.resolvedGates.length} 项 gate`,
            () => select('step', `${data.label}:step:${st}`, {clearGate: false}));
        });
      }
    });
    // Operation build origins (e.g. L4 119 -> 133, 125 -> 137)
    data.operationOrigins.forEach(op => {
      const p1 = L.stepPos.get(op.originStep), p2 = L.stepPos.get(op.issueStep);
      if (!p1 || !p2) return;
      arcLayer.append('path').attr('d', quadArc(p1, p2, .18)).attr('fill', 'none')
        .attr('stroke', STATUS.FAIL).attr('stroke-width', 1.3).attr('stroke-dasharray', '2 3').attr('opacity', state.selectedGate ? .15 : .65);
    });
  }

  // Center goal circle
  svg.append('circle').attr('cx', L.cx).attr('cy', L.cy).attr('r', 36).attr('fill', '#183439').attr('stroke', '#5E9890');
  svg.append('text').attr('x', L.cx).attr('y', L.cy + 5).attr('text-anchor', 'middle').style('font-size', '17px').style('fill', '#B4EDE2').text(data.label);
  svg.append('text').attr('x', L.cx).attr('y', L.cy + 58).attr('text-anchor', 'middle').style('font-size', '12px').text('任务目标');
  svg.append('text').attr('x', L.cx).attr('y', L.cy + 76).attr('text-anchor', 'middle').style('font-size', '10px').attr('fill', '#8292A3').text(`${data.phases.length} 个阶段 · ${selected.size} 个所选步骤`);
  const startPt = L.at(0);
  svg.append('text').attr('x', startPt.x).attr('y', startPt.y - 62).attr('text-anchor', 'middle').style('font-size', '11px').text('起点 ↻');

  // Phase labels collision avoidance
  const labels = new Map();
  for (const side of [-1, 1]) {
    const ps = L.ps.filter(p => (Math.cos(p.a) >= 0 ? 1 : -1) === side).map(p => ({p, y: p.y + Math.sin(p.a) * (p.foot + 20)})).sort((a, b) => a.y - b.y);
    let last = 40;
    for (const q of ps) { q.y = Math.max(q.y, last + 30); last = q.y; }
    if (ps.length && ps.at(-1).y > 605) { let ceiling = 605; for (let i = ps.length - 1; i >= 0; i--) { ps[i].y = Math.min(ps[i].y, ceiling); ceiling = ps[i].y - 30; } }
    for (const q of ps) labels.set(q.p.id, {x: side > 0 ? Math.min(688, q.p.x + q.p.foot + 14) : Math.max(112, q.p.x - q.p.foot - 14), y: q.y, anchor: side > 0 ? 'start' : 'end'});
  }

  const selObj = state.selection && data.byId.get(state.selection.id);
  const selectedStep = state.selection?.type === 'call' ? selObj?.step : state.selection?.type === 'step' ? selObj?.step : state.selection?.type === 'evaluation' ? selObj?.step : null;

  L.ps.forEach(p => {
    const active = p.steps.some(s => selected.has(s.step)), g = svg.append('g').attr('opacity', active ? 1 : .16);
    const localPath = d3.line().curve(d3.curveCatmullRom.alpha(.5));
    g.append('path').attr('d', localPath(p.moons.map(m => [m.bx, m.by]))).attr('fill', 'none').attr('stroke', color(p.cluster)).attr('stroke-width', 1).attr('stroke-opacity', .48);
    p.moons.forEach(m => {
      const rr = Math.hypot(m.bx - p.x, m.by - p.y);
      if (!g.select(`[data-ring="${rr.toFixed(2)}"]`).size()) g.append('circle').attr('data-ring', rr.toFixed(2)).attr('cx', p.x).attr('cy', p.y).attr('r', rr).attr('fill', 'none').attr('stroke', color(p.cluster)).attr('stroke-opacity', .16);
      if (m.issue?.kind === 'operation') {
        g.append('circle').attr('class', 'deviation-origin').attr('cx', m.bx).attr('cy', m.by).attr('r', 3.8).attr('fill', '#14171c').attr('stroke', STATUS.FAIL).attr('stroke-dasharray', '2 2');
        g.append('line').attr('class', 'deviation-vector').attr('x1', m.bx).attr('y1', m.by).attr('x2', m.x).attr('y2', m.y).attr('stroke', STATUS.FAIL).attr('stroke-width', 1.9).attr('marker-end', 'url(#deviation-arrow)');
      }
      if (state.orbitView === 'retroactive' && data.introStepSet.has(m.step.step)) {
        g.append('circle').attr('cx', m.x).attr('cy', m.y).attr('r', 8.5).attr('fill', 'none').attr('stroke', STATUS.UNKNOWN).attr('stroke-width', 1.8).attr('stroke-dasharray', '2 2');
      }
      if (state.orbitView === 'retroactive' && data.fixStepSet.has(m.step.step)) {
        g.append('circle').attr('cx', m.x).attr('cy', m.y).attr('r', 7.5).attr('fill', 'none').attr('stroke', STATUS.PASS).attr('stroke-width', 1.6);
      }
    });
    const planet = g.append('circle').datum(p).attr('cx', p.x).attr('cy', p.y).attr('r', p.r).attr('fill', color(p.cluster)).attr('fill-opacity', .85).attr('stroke', isSelected('phase', p.id) ? '#fff' : '#bdd7ee').attr('stroke-width', isSelected('phase', p.id) ? 2.5 : .7);
    mark(planet, q => `${q.name}\n步骤 ${q.first}–${q.last} · 输出 ${fmt(q.usage.outputTokens)} tokens`, q => select('phase', q.id));
    const lb = labels.get(p.id), room = lb.anchor === 'start' ? 790 - lb.x : lb.x - 10, maxChars = Math.max(5, Math.floor(room / 10));
    const title = p.name.length > maxChars ? p.name.slice(0, maxChars - 1) + '…' : p.name;
    g.append('line').attr('x1', p.x).attr('y1', p.y).attr('x2', lb.x + (lb.anchor === 'start' ? -5 : 5)).attr('y2', lb.y - 3).attr('stroke', color(p.cluster)).attr('stroke-opacity', .2).lower();
    mark(g.append('text').datum(p).attr('x', lb.x).attr('y', lb.y).attr('text-anchor', lb.anchor).style('font-size', '10px').style('fill', color(p.cluster)).text(title), q => q.name, q => select('phase', q.id));
    g.append('text').attr('x', lb.x).attr('y', lb.y + 13).attr('text-anchor', lb.anchor).style('font-size', '9px').style('fill', '#7e92ac').text(`${p.first}–${p.last}`);
    mark(g.selectAll('circle.moon').data(p.moons).join('circle').attr('class', 'moon').attr('data-step', m => m.step.step)
      .attr('cx', m => m.x).attr('cy', m => m.y)
      .attr('r', m => m.issue?.kind === 'operation' ? (m.step.step === selectedStep ? 7.5 : 5.6) : (state.orbitView === 'retroactive' && (data.introStepSet.has(m.step.step) || data.fixStepSet.has(m.step.step))) ? 5.2 : m.step.step === selectedStep ? 5.5 : m.issue ? 4.4 : 3.2)
      .attr('fill', m => m.issue?.kind === 'operation' ? STATUS.FAIL : (state.orbitView === 'retroactive' && data.introStepSet.has(m.step.step)) ? STATUS.UNKNOWN : (state.orbitView === 'retroactive' && data.fixStepSet.has(m.step.step)) ? STATUS.PASS : color(m.step.cluster))
      .attr('stroke', m => m.step.step === selectedStep ? '#fff' : m.issue?.kind === 'operation' ? STATUS.FAIL : '#112031')
      .attr('stroke-width', m => m.step.step === selectedStep || m.issue ? 2 : 1)
      .attr('opacity', m => selected.has(m.step.step) ? 1 : .15),
      m => `步骤 ${m.step.step} · 输出 ${fmt(m.step.usage.outputTokens)} tokens${m.issue ? '\n' + m.issue.category : ''}${data.introStepSet.has(m.step.step) ? '\n★ 候选错误引入步（diff 回溯）' : ''}${data.fixStepSet.has(m.step.step) ? '\n★ 有效修复步' : ''}`,
      m => select('step', m.step.id));
  });

  // Evaluation diamonds
  evSlots.forEach(s => {
    const e = s.evaluation, p = s.point, g = svg.append('g').attr('opacity', selected.has(e.step) ? 1 : .2);
    const fill = STATUS[e.unknownGates ? 'UNKNOWN' : e.status] || STATUS.UNKNOWN;
    mark(g.append('path').datum(e).attr('d', d3.symbol(d3.symbolDiamond, 175)()).attr('transform', `translate(${p.x},${p.y})`).attr('fill', fill).attr('stroke', isSelected('evaluation', e.id) ? '#fff' : '#172131').attr('stroke-width', isSelected('evaluation', e.id) ? 3 : 1.3),
      q => `评测 ${q.index + 1} · ${q.name}\n${q.status} · ${q.failed.length} 项失败`, q => select('evaluation', q.id));
    const dx = Math.cos(p.a), dy = Math.sin(p.a);
    mark(g.append('text').datum(e).attr('x', p.x + dx * 30).attr('y', p.y + dy * 30 + 4).attr('text-anchor', dx > .3 ? 'start' : dx < -.3 ? 'end' : 'middle').style('fill', fill).style('font-size', '10px').text(`步骤 ${e.step} · ${e.unknownGates ? '逐项未知' : e.failed.length ? '评测失败' : '评测通过'}`), q => q.name, q => select('evaluation', q.id));
  });

  // Deviation callouts
  const deviations = L.ps.flatMap(p => p.moons.filter(m => m.issue?.kind === 'operation').map(m => ({...m, phase: p})));
  for (const side of [-1, 1]) {
    const items = deviations.filter(m => (m.x < L.cx ? -1 : 1) === side).map(m => ({m, y: Math.max(128, Math.min(540, m.y))})).sort((a, b) => a.y - b.y);
    let y = 104; items.forEach(q => { q.y = Math.max(q.y, y + 22); y = q.y; });
    if (items.at(-1)?.y > 550) { let max = 550; for (let i = items.length - 1; i >= 0; i--) { items[i].y = Math.min(items[i].y, max); max = items[i].y - 22; } }
    items.forEach(({m, y}) => {
      const x = side < 0 ? 255 : 545, anchor = side < 0 ? 'end' : 'start';
      const g = svg.append('g').attr('class', 'deviation-label').attr('opacity', selected.has(m.step.step) ? 1 : .2);
      g.append('path').attr('d', `M${m.x},${m.y}L${x + (side < 0 ? 7 : -7)},${y - 4}`).attr('fill', 'none').attr('stroke', STATUS.FAIL).attr('stroke-opacity', .55);
      if (m.step.step === selectedStep) g.append('circle').attr('cx', m.x).attr('cy', m.y).attr('r', 12).attr('stroke', STATUS.FAIL).attr('stroke-width', 1.5).attr('fill', 'none');
      mark(g.append('text').datum(m).attr('x', x).attr('y', y).attr('text-anchor', anchor).style('font-size', m.step.step === selectedStep ? '12.5px' : '11px').style('font-weight', m.step.step === selectedStep ? 600 : 500).style('fill', STATUS.FAIL).text(`步骤 ${m.step.step} · ${m.issue.category}`),
        q => `步骤 ${q.step.step} · ${q.issue.category}`, q => select('call', q.issue.callId));
    });
  }

  // Fisheye focus ring on main orbit when enabled
  const focusPhase = selectedStep ? phaseForStep(selectedStep) : (state.selection?.type === 'phase' ? selObj : data.phases[0]);
  const focusPl = L.ps.find(p => p.id === focusPhase?.id) || L.ps[0];
  if (state.fisheyeOpen && focusPl) {
    svg.append('circle').attr('cx', focusPl.x).attr('cy', focusPl.y).attr('r', Math.max(36, focusPl.foot + 14))
      .attr('fill', 'rgba(121,201,193,.06)').attr('stroke', '#79C9C1').attr('stroke-width', 1.3).attr('stroke-dasharray', '4 3');
  }

  // Subbars, Gate banner, Fisheye dock
  $('#orbit-focus-pill').textContent = state.selection ? `焦点：${titleOf(data, state.selection)}` : '焦点：未选择';
  renderGateBanner();
  renderDeviations(selected);
  renderFisheye(L, focusPl, selectedStep);

  const strip = clear('#eval-strip');
  data.evaluations.forEach(e => {
    const b = button(`${e.kind === 'development' ? '开发' : '正式'} ${e.index + 1} · ${e.status}${e.unknownGates ? ' / 未知' : e.failed.length ? ' ' + e.failed.length + '/' + Object.keys(e.evaluation.gates).length : ''}`, () => select('evaluation', e.id));
    b.style.color = STATUS[e.unknownGates ? 'UNKNOWN' : e.status];
    b.classList.toggle('on', isSelected('evaluation', e.id));
    strip.append(b);
  });
  const legend = clear('#legend');
  D.clusters.forEach(c => {
    const members = data.steps.filter(s => s.cluster === c.id); if (!members.length) return;
    const b = button('', () => applyFilter([{steps: members.map(s => s.step), refs: [], id: 'cluster:' + c.id, value: members.length, labels: [c.name]}], '语义：' + c.name));
    const dot = el('i'); dot.style.setProperty('--color', color(c.id));
    b.append(dot, document.createTextNode(`${c.name} ${members.length}`));
    legend.append(b);
  });
}

function renderGateBanner() {
  const host = $('#gate-trace-banner');
  if (!state.selectedGate) { host.hidden = true; return; }
  const ts = data.gateTraces[state.selectedGate] || [];
  clear(host); host.hidden = false;
  if (!ts.length) {
    host.append(el('span', '', `验收项 ${state.selectedGate}：暂无反向匹配到修复记录。`), button('清除 ×', () => { state.selectedGate = null; renderOrbit(); renderStatus(); }));
    return;
  }
  const t = ts[0];
  const txt = t.originKind === 'starter_template'
    ? `Gate「${state.selectedGate}」：初始模板遗留 → 步 ${t.firstFailStep} 失败 → 步 ${t.fixSteps.join('、')} 修复 → 步 ${t.fixEvalStep} 通过`
    : `Gate「${state.selectedGate}」：候选引入 步 ${t.introSteps.join('、')} ⇢ 步 ${t.firstFailStep} 失败 ⇢ 步 ${t.fixSteps.join('、')} 修复 → 步 ${t.fixEvalStep} 通过`;
  const row = el('div', 'row-buttons');
  t.introCallIds.forEach(cid => { const ic = data.byId.get(cid); row.append(button(`跳至引入步 ${ic.step}`, () => select('call', cid, {clearGate: false}), 'trace-jump')); });
  t.fixCallIds.forEach(cid => { const fc = data.byId.get(cid); row.append(button(`跳至修复步 ${fc.step}`, () => select('call', cid, {clearGate: false}))); });
  row.append(button('清除 ×', () => { state.selectedGate = null; renderOrbit(); renderStatus(); }));
  host.append(el('span', '', txt), row);
}

function renderDeviations(selected) {
  const host = clear('#deviations');
  const operations = data.issues.filter(i => i.kind === 'operation' && selected.has(i.step));
  const introSteps = [...data.introStepSet].filter(st => selected.has(st)).sort((a, b) => a - b);
  if (introSteps.length) {
    const r = el('div', 'deviation-index'); r.append(el('span', '', '候选引入'));
    introSteps.forEach(st => {
      const t = data.traces.find(x => x.introSteps.includes(st));
      const ic = t?.introCalls.find(c => c.step === st);
      const b = button(`步骤 ${st} · ${ic?.path.split('/').at(-1) || '引入'}`, () => select(ic ? 'call' : 'step', ic ? ic.callId : `${data.label}:step:${st}`, {orbitView: 'retroactive'}), 'trace-jump');
      r.append(b);
    });
    host.append(r);
  }
  const row = el('div', 'deviation-index'); row.append(el('span', '', operations.length ? '操作偏离' : '无操作偏离'));
  operations.forEach(i => {
    const b = button(`步骤 ${i.step} · ${i.category}`, () => select('call', i.callId), 'deviation-jump');
    b.classList.toggle('on', isSelected('call', i.callId));
    row.append(b);
  });
  host.append(row);
}

function renderFisheye(L, focusPl, selectedStep) {
  const dock = $('#fisheye-dock');
  $('#fisheye-toggle').classList.toggle('on', state.fisheyeOpen);
  $('#fisheye-toggle').setAttribute('aria-pressed', String(state.fisheyeOpen));
  if (!state.fisheyeOpen || !focusPl) { dock.hidden = true; return; }
  dock.hidden = false;
  $('#fisheye-title').textContent = `鱼眼局部 · ${focusPl.name}（${focusPl.first}–${focusPl.last}）`;
  const host = clear('#fisheye-svg');
  const pad = Math.max(66, focusPl.foot + 36);
  const svg = d3.select(host).append('svg').attr('viewBox', `${focusPl.x - pad} ${focusPl.y - pad * .72} ${pad * 2} ${pad * 1.44}`);
  const localPath = d3.line().curve(d3.curveCatmullRom.alpha(.5));
  svg.append('path').attr('d', localPath(focusPl.moons.map(m => [m.bx, m.by]))).attr('fill', 'none').attr('stroke', color(focusPl.cluster)).attr('stroke-width', 1.3).attr('stroke-opacity', .6);
  svg.append('circle').attr('cx', focusPl.x).attr('cy', focusPl.y).attr('r', focusPl.r).attr('fill', color(focusPl.cluster)).attr('fill-opacity', .85).attr('stroke', '#cfe6f7');
  focusPl.moons.forEach(m => {
    if (m.issue?.kind === 'operation') {
      svg.append('line').attr('x1', m.bx).attr('y1', m.by).attr('x2', m.x).attr('y2', m.y).attr('stroke', STATUS.FAIL).attr('stroke-width', 1.8);
    }
    const isFocus = m.step.step === selectedStep;
    const isIntro = data.introStepSet.has(m.step.step);
    const c = svg.append('circle').datum(m).attr('cx', m.x).attr('cy', m.y).attr('r', isFocus ? 6.5 : m.issue ? 5.2 : 3.8)
      .attr('fill', m.issue?.kind === 'operation' ? STATUS.FAIL : isIntro ? STATUS.UNKNOWN : color(m.step.cluster))
      .attr('stroke', isFocus ? '#fff' : '#111821').attr('stroke-width', isFocus ? 2 : 1);
    mark(c, q => `步骤 ${q.step.step}${q.issue ? ' · ' + q.issue.category : ''}`, q => select('step', q.step.id));
    if (isFocus || m.issue || isIntro || m.step.step === focusPl.first || m.step.step === focusPl.last) {
      svg.append('text').attr('x', m.x + 7).attr('y', m.y + 3).style('font-size', '9px').style('fill', m.issue ? STATUS.FAIL : isIntro ? STATUS.UNKNOWN : '#DCE6F2').text(`步 ${m.step.step}`);
    }
  });

  // Right focus card
  const card = clear('#focus-card');
  const det = state.selection ? buildDeterministicSummary(state.selection) : null;
  card.append(el('strong', '', '当前焦点'), pill(det ? det.focusLabel : '未选择', 'focus-pill'), el('p', '', det ? det.shortDigest : '点击局部图内卫星可切换焦点并联动右栏证据与状态。'));
  card.append(el('p', 'muted', '点选卫星 → 右上查看证据\n状态图仍取所选步骤末尾的观测'));
}

/* ---------- Right-Top: Evidence Panel ---------- */
function titleOf(model, selection) {
  const o = model.byId.get(selection.id);
  if (selection.type === 'group') return selection.label || '筛选组';
  if (!o) return '对象不存在';
  return selection.type === 'phase' ? `${o.name} · ${o.first}–${o.last}` : selection.type === 'evaluation' ? `评测 ${o.index + 1} · ${o.name}` : selection.type === 'call' ? `步骤 ${o.step} · ${o.tool}` : `步骤 ${o.step}`;
}

function refs(parent, type, objects, label) {
  if (!objects.length) return;
  const row = el('div', 'row-buttons');
  objects.forEach(o => row.append(button(label ? label(o) : titleOf(data, {type, id: o.id}), () => select(type, o.id), 'reference')));
  parent.append(row);
}

function contextualChanges(parent, round) {
  if (!round) return;
  const diffs = data.diffs.filter(d => d.new === round.name);
  if (diffs.length) {
    const details = el('details'); details.dataset.anchor = 'diffs';
    details.append(el('summary', '', `试验区间快照差异 · ${round.previous} → ${round.name}（${diffs.length} 个文件）`));
    details.append(el('p', 'meta', '相邻正式试验的源码/配置快照差异。'));
    diffs.forEach(d => block(details, d.path, d.patch));
    parent.append(details);
  }
}

function showChain(parent, chain) {
  const box = el('div', 'chain');
  box.append(pill(chain.type), el('h3', '', chain.title), el('p', '', chain.text));
  const calls = chain.callSeqs.map(seq => data.calls.find(c => c.seq === seq)).filter(Boolean);
  refs(box, 'call', calls, c => `编辑 · 步 ${c.step} / seq ${c.seq}`);
  refs(box, 'step', chain.reasonSteps.map(step => data.steps.find(s => s.step === step)).filter(Boolean), s => `reasoning · 步 ${s.step}`);
  refs(box, 'evaluation', chain.evaluationRounds.map(i => data.evaluations[i]).filter(Boolean), e => `评测 ${e.index + 1} · ${e.status}`);
  parent.append(box);
}

function renderEvidenceGraph(parent, sel, o) {
  const box = el('div', 'evidence-graph'); parent.append(box);
  const width = 320, height = 104, svg = d3.select(box).append('svg').attr('viewBox', `0 0 ${width} ${height}`);
  let nodes = [], dashed = false;
  const relTrace = sel.type === 'evaluation' && o ? data.traces.find(t => t.firstFailEvalId === o.id || t.fixEvalId === o.id)
    : sel.type === 'call' && o ? data.traces.find(t => t.introCallIds.includes(o.id) || t.fixCallIds.includes(o.id)) : null;

  if (relTrace && (sel.type === 'evaluation' || state.orbitView === 'retroactive')) {
    dashed = true;
    const introLbl = relTrace.originKind === 'starter_template' ? '初始模板' : `步 ${relTrace.introSteps.join(',')}`;
    const introId = relTrace.introCallIds[0] || null;
    nodes = [
      {title: '候选引入', value: introLbl, type: introId ? 'call' : null, id: introId},
      {title: '首次失败', value: `步 ${relTrace.firstFailStep}`, type: 'evaluation', id: relTrace.firstFailEvalId},
      {title: '有效修复', value: `步 ${relTrace.fixSteps.join(',')}`, type: 'call', id: relTrace.fixCallIds[0]},
      {title: '验证改善', value: `步 ${relTrace.fixEvalStep}`, type: 'evaluation', id: relTrace.fixEvalId}
    ];
  } else if (sel.type === 'call' && o) {
    nodes = [
      {title: '模型步骤', value: `步骤 ${o.step}`, type: 'step', id: `${data.label}:step:${o.step}`},
      {title: 'Action', value: `${o.tool} · ${o.seq}`, type: 'call', id: o.id},
      {title: '返回证据', value: `seq ${o.resultSeq}`, type: 'call', id: o.id}
    ];
  } else if (sel.type === 'step' && o) {
    const calls = data.calls.filter(c => c.step === o.step);
    nodes = [
      {title: '阶段', value: phaseForStep(o.step).name, type: 'phase', id: phaseForStep(o.step).id},
      {title: '模型步骤', value: `步骤 ${o.step}`, type: 'step', id: o.id},
      {title: '工具证据', value: `${calls.length} 次 action`, type: calls[0] ? 'call' : 'step', id: calls[0]?.id || o.id}
    ];
  } else if (sel.type === 'phase' && o) {
    const e = data.evaluations[o.round];
    nodes = [
      {title: '语义阶段', value: o.name, type: 'phase', id: o.id},
      {title: '执行记录', value: `${o.steps.length} 步`, type: 'step', id: o.steps[0].id},
      {title: e ? '回合评测' : '收尾', value: e ? `${e.status}` : `步 ${o.last}`, type: e ? 'evaluation' : 'step', id: e?.id || o.steps.at(-1).id}
    ];
  } else {
    nodes = [{title: '筛选组', value: `${(sel.steps || []).length} 步`}, {title: '记录', value: `${(sel.records || []).length} 条`}];
  }

  const n = nodes.length, boxW = n === 4 ? 70 : 92, gap = (width - 16 - n * boxW) / Math.max(1, n - 1);
  for (let i = 0; i < n - 1; i++) {
    const x1 = 8 + i * (boxW + gap) + boxW, x2 = 8 + (i + 1) * (boxW + gap);
    svg.append('line').attr('x1', x1).attr('y1', 46).attr('x2', x2).attr('y2', 46)
      .attr('stroke', dashed ? '#D9B774' : '#6A94A8').attr('stroke-dasharray', dashed ? '3 2' : null);
  }
  nodes.forEach((nd, i) => {
    const x = 8 + i * (boxW + gap), g = svg.append('g').datum(nd);
    g.append('rect').attr('x', x).attr('y', 18).attr('width', boxW).attr('height', 54).attr('rx', 6)
      .attr('fill', i === 1 ? '#223A40' : '#1B222A').attr('stroke', i === 1 ? '#579690' : '#3A4A5B');
    g.append('text').attr('x', x + boxW / 2).attr('y', 36).attr('text-anchor', 'middle').style('fill', '#8EA4B8').style('font-size', '9.5px').text(nd.title);
    g.append('text').attr('x', x + boxW / 2).attr('y', 56).attr('text-anchor', 'middle').style('fill', '#DCE8F2').style('font-size', '9.5px').text(nd.value.length > 9 ? nd.value.slice(0, 8) + '…' : nd.value);
    if (nd.id && nd.type) mark(g, q => `${q.title}：${q.value}`, q => select(q.type, q.id));
  });
  box.append(el('p', 'evidence-graph-caption', dashed ? '虚线 = 确定性 diff 规则回溯关联；点击节点可跳转核查原文' : '连线 = 来源 / 时序关联；不自动代表因果'));
}

function renderEvidence() {
  const parent = clear('#evidence'); parent.scrollTop = 0;
  if (!data || !state.selection) { parent.append(el('div', 'empty', '点击行星、卫星、评测或分布流查看证据。')); $('#save-selection').disabled = true; return; }
  $('#save-selection').disabled = false;
  const sel = state.selection, o = viewObject(sel.type, sel.id);
  const headRow = el('div', 'evidence-head-row');
  headRow.append(el('div', 'evidence-title', titleOf(data, sel)));
  if (sel.type === 'call' && o) {
    const issue = data.issues.find(i => i.callId === o.id);
    if (issue) headRow.append(pill(issue.category, issue.kind === 'operation' ? 'fail' : 'warn'));
    else if (data.introStepSet.has(o.step)) headRow.append(pill('候选引入步', 'warn'));
    else if (data.fixStepSet.has(o.step)) headRow.append(pill('有效修复步', 'pass'));
  } else if (sel.type === 'evaluation' && o) {
    headRow.append(pill(o.status, o.status === 'FAIL' ? 'fail' : 'pass'));
  }
  parent.append(headRow);

  if (sel.type === 'call' && o) {
    const a = data.args(o), res = data.result(o);
    const preview = (a.command || a.file_path || a.path || JSON.stringify(a)).slice(0, 160);
    const firstErr = (res.split(/\r?\n/).find(l => l.trim()) || '').slice(0, 100);
    const pre = el('pre', 'selected-command', `${preview}\n返回：${firstErr || '无文本'}\n${o.exitCode != null ? 'exit code ' + o.exitCode + ' · ' : ''}seq ${o.seq} → ${o.resultSeq}`);
    parent.append(pre);
  }

  renderEvidenceGraph(parent, sel, o);

  // Natural Language Digest Box (matching Figma right-top)
  const det = buildDeterministicSummary(sel);
  const cacheKey = `${data.label}:${sel.type}:${sel.id}`;
  const llm = llmCache.summaries?.[cacheKey];
  const digest = el('div', 'nl-digest');
  const dh = el('div', 'nl-digest-head');
  dh.append(el('strong', '', '自然语言整理'), pill(llm ? `模型草稿 · ${llm.model}` : '规则摘要', llm ? 'badge-draft' : 'badge-rule'));
  digest.append(dh, el('p', '', llm?.shortEvidenceSummary || det.shortDigest));
  const quick = el('div', 'row-buttons');
  if (sel.type === 'call' && o) {
    quick.append(button('命令原文', () => openEvidenceAnchor('args')), button('返回原文', () => openEvidenceAnchor('result')));
    const issue = data.issues.find(i => i.callId === o.id);
    const recId = issue?.recoveryCallId || issue?.candidateRecoveryCallId;
    if (recId) quick.append(button('候选恢复', () => select('call', recId)));
  } else if (sel.type === 'evaluation' && o) {
    quick.append(button('验收项对比', () => openEvidenceAnchor('gates')), button('快照 Diff', () => openEvidenceAnchor('diffs')));
  }
  quick.append(button('在左下查看完整总结', () => setAnalysisTab('summary')));
  digest.append(quick);
  parent.append(digest);

  // Detailed evidence per type
  if (sel.type === 'group') groupEvidence(parent, sel);
  else if (!o) { parent.append(el('div', 'empty', '此对象已不存在。')); return; }
  else ({phase: phaseEvidence, step: stepEvidence, call: callEvidence, evaluation: evaluationEvidence})[sel.type]?.(parent, o);

  if (['phase', 'step', 'evaluation'].includes(sel.type)) {
    const row = el('div', 'row-buttons'); row.append(button('加入对比', () => addCompare({run: data.label, selection: {...sel}}))); parent.append(row);
  }
  parent.append(el('div', 'source-note', `事实来源：${data.nativePath}（零 Mock，原始文本以纯文本展示）`));
}

function evaluationEvidence(parent, e) {
  const r = data.rounds[e.index], prev = data.evaluations[e.index - 1];
  const ss = data.steps.filter(s => s.round === e.index); usagePanel(parent, M.sumUsage(ss));
  refs(parent, 'phase', data.phases.filter(p => p.round === e.index), p => `${p.name} · ${p.first}–${p.last}`);
  const union = [...new Set([...Object.keys(prev?.evaluation.gates || {}), ...Object.keys(e.evaluation.gates)])];
  const obs = (obj, g) => obj?.evaluation.gates[g] === true ? '通过' : obj?.evaluation.gates[g] === false ? '失败' : '未观测';
  const gatesDetail = el('details'); gatesDetail.dataset.anchor = 'gates';
  gatesDetail.append(el('summary', '', `验收项对比 · ${e.failed.length} 项失败`));
  const t = table(gatesDetail, ['验收项', prev ? '前次' : '前次无', '本次'], union.map(g => [g, obs(prev, g), obs(e, g)]));
  t.querySelectorAll('td').forEach(td => { if (td.textContent === '失败') td.className = 'fail'; if (td.textContent === '通过') td.className = 'pass'; });
  parent.append(gatesDetail);
  const chain = data.chains.find(c => c.round === e.index); if (chain) showChain(parent, chain);
  contextualChanges(parent, r);
  block(parent, '完整评测结果 JSON', e.evaluation, false, 'eval-raw');
  source(parent, e.seq, `评测反馈原始记录 · seq ${e.seq}`);
}

function callEvidence(parent, c) {
  const a = data.args(c), res = data.result(c), issue = data.issues.find(i => i.callId === c.id);
  const s = data.steps.find(x => x.step === c.step); usagePanel(parent, s.usage);
  if (issue?.candidateRecoveryNote) parent.append(el('div', 'chain warn-box', issue.candidateRecoveryNote));
  if (issue?.note) parent.append(el('div', 'chain', `已确认恢复：${issue.note}`));
  block(parent, '完整工具参数', a, false, 'args');
  block(parent, `完整工具返回 · ${fmt(c.resultChars)} 字符`, res, false, 'result');
  const job = data.jobs.find(j => j.launchSeq === c.seq);
  if (job) parent.append(el('div', 'chain', `后台任务观察区间 ${secs(job.start)}—${secs(job.end)}（${job.endMeaning}）。`));
  source(parent, c.seq); source(parent, c.resultSeq);
}

function stepEvidence(parent, s) {
  const p = phaseForStep(s.step), calls = data.calls.filter(c => c.step === s.step);
  usagePanel(parent, s.usage);
  refs(parent, 'phase', [p], q => `${q.name} · ${q.first}–${q.last}`);
  refs(parent, 'call', calls, c => `${c.tool} · seq ${c.seq}${c.classification ? ' · ' + c.classification.category : ''}`);
  const record = data.nativeMap.get(s.seq), content = record.data.message.content;
  block(parent, '记录中的 reasoning', content.filter(b => b.type === 'reasoning').map(b => b.text || '').join('\n') || '未记录 reasoning 文本。', true, 'reasoning');
  source(parent, s.seq);
}

function phaseEvidence(parent, p) {
  usagePanel(parent, p.usage);
  table(parent, ['语义构成', '步骤数'], p.mix.map(([c, n]) => [D.clusters[c].name, n]));
  const rows = el('details'); rows.open = true; rows.append(el('summary', '', `阶段内步骤 · ${p.steps.length}`));
  refs(rows, 'step', p.steps, s => `步骤 ${s.step}`); parent.append(rows);
  contextualChanges(parent, data.rounds[p.round]);
}

function groupEvidence(parent, g) {
  const ss = data.steps.filter(s => g.steps.includes(s.step) && (!state.range || (s.end >= state.range[0] && s.start <= state.range[1])));
  usagePanel(parent, M.sumUsage(ss));
  const refsSet = new Set(g.refs || []);
  refs(parent, 'call', data.calls.filter(c => refsSet.has(c.id)), c => `步骤 ${c.step} · ${c.tool}`);
  refs(parent, 'evaluation', data.evaluations.filter(e => refsSet.has(e.id)), e => `评测 ${e.index + 1} · ${e.status}`);
  refs(parent, 'phase', data.phases.filter(p => refsSet.has(p.id)), p => `${p.name} · ${p.first}–${p.last}`);
}

/* ---------- Right-Bottom: Status Panel & Gate-Level Backtracking ---------- */
function currentTime() {
  if (!data) return 0;
  const sel = state.selection, o = sel && data.byId.get(sel.id);
  if (sel?.type === 'evaluation') return o?.end ?? data.duration;
  if (o && ['step', 'phase', 'call'].includes(sel.type)) return o.end;
  if (sel?.type === 'group') { const steps = data.steps.filter(s => sel.steps.includes(s.step)); if (steps.length) return Math.max(...steps.map(s => s.end)); }
  return state.range ? state.range[1] : data.duration;
}

function renderStatus() {
  const host = clear('#status-view'); if (!data) return;
  const time = currentTime(), st = M.statusAt(data, time);
  const statusName = {UNVERIFIED: '尚未验证', FAIL: '观测到失败', PASS: '观测到通过', UNKNOWN: '逐项状态未知'}[st.status];
  const head = el('div', 'status-heading');
  head.append(el('strong', '', `步骤 ${st.current.step} / ${data.steps.length}`), pill(statusName, st.status === 'FAIL' ? 'fail' : st.status === 'PASS' ? 'pass' : 'warn'));
  host.append(head, el('p', 'meta', `${secs(time)} · 状态取所选对象结束时刻；仅使用此时已观察到的反馈。`));

  const diagram = el('div', 'status-diagram'); host.append(diagram);
  const svg = d3.select(diagram).append('svg').attr('viewBox', '0 0 300 112');
  const rings = [
    {x: 16, title: '阶段推进', value: `${data.phases.indexOf(st.phase) + 1} / ${data.phases.length}`, fill: '#79C9C1'},
    {x: 115, title: '最近评测', value: st.latest ? `评测 ${st.latest.index + 1}` : '未到评测', fill: STATUS[st.status]},
    {x: 214, title: '问题跟踪', value: `${st.pendingCount} 待确认`, fill: st.pendingCount ? STATUS.UNKNOWN : STATUS.PASS}
  ];
  svg.append('path').attr('d', 'M86,44H115M185,44H214').attr('stroke', '#445466').attr('stroke-dasharray', '3 3');
  rings.forEach(n => {
    svg.append('circle').attr('cx', n.x + 35).attr('cy', 44).attr('r', 28).attr('fill', '#161D24').attr('stroke', n.fill).attr('stroke-width', 1.4);
    svg.append('text').attr('x', n.x + 35).attr('y', 48).attr('text-anchor', 'middle').style('fill', n.fill).style('font-size', '10.5px').text(n.value);
    svg.append('text').attr('x', n.x + 35).attr('y', 92).attr('text-anchor', 'middle').style('font-size', '10px').text(n.title);
  });

  host.append(el('p', 'meta', '当前阶段：' + st.phase.name));
  const progress = el('div', 'phase-progress');
  data.phases.forEach(p => {
    const b = button('', () => select('phase', p.id));
    b.title = `${p.name} · ${p.first}–${p.last}`;
    b.style.background = p.id === st.phase.id ? '#79C9C1' : p.end <= time ? '#4C6F7D' : '#26303B';
    progress.append(b);
  });
  host.append(progress);

  const numbers = el('div', 'status-numbers');
  [['已观察问题', st.seenIssues.length], ['已确认恢复', st.recovered.length], ['恢复待确认', st.pendingCount]].forEach(([label, n]) => {
    const cell = el('div', '', label); cell.append(el('b', '', n)); numbers.append(cell);
  });
  host.append(numbers);

  host.append(el('h3', '', '验收状态矩阵'), el('p', 'meta', st.latest ? `${st.latest.name} · ${st.latest.kind === 'development' ? '开发' : '正式'} · ${st.latest.status}（点红色项可回溯引入步）` : '尚未收到评测反馈，以下均为未观测。'));
  const grid = el('div', 'gate-grid');
  st.universe.forEach((g, i) => {
    const v = st.gates[g], label = v === true ? '通过' : v === false ? '失败' : '未观测';
    const b = button(String(i + 1), () => {
      if (v === false) {
        state.selectedGate = state.selectedGate === g ? null : g;
        if (state.selectedGate && state.orbitView !== 'retroactive') setOrbitView('retroactive', false);
        renderOrbit(); renderStatus();
      } else if (st.latest) {
        select('evaluation', st.latest.id);
      }
    });
    b.title = `${g} · ${label}${v === false ? '（点击回溯该项引入步与修复步）' : ''}`;
    b.style.background = v === true ? '#1F423B' : v === false ? '#532A34' : '#232B34';
    b.style.color = v === true ? STATUS.PASS : v === false ? STATUS.FAIL : '#8292A3';
    b.classList.toggle('gate-selected', state.selectedGate === g);
    grid.append(b);
  });
  host.append(grid, el('p', 'meta', `通过 ${st.counts.pass} · 失败 ${st.counts.fail} · 未观测 ${st.counts.unknown}`));

  if (state.selectedGate && data.gateTraces[state.selectedGate]?.length) {
    const t = data.gateTraces[state.selectedGate][0];
    const mini = el('div', 'gate-mini-trace');
    mini.append(el('div', '', t.originKind === 'starter_template'
      ? `${state.selectedGate}：初始模板遗留 → 步 ${t.fixSteps.join('、')} 修复`
      : `${state.selectedGate}：引入步 ${t.introSteps.join('、')} ⇢ 步 ${t.fixSteps.join('、')} 修复`));
    const row = el('div', 'row-buttons');
    t.introCallIds.forEach(cid => { const ic = data.byId.get(cid); row.append(button(`查引入步 ${ic.step}`, () => select('call', cid, {clearGate: false}))); });
    t.fixCallIds.forEach(cid => { const fc = data.byId.get(cid); row.append(button(`查修复步 ${fc.step}`, () => select('call', cid, {clearGate: false}))); });
    mini.append(row); host.append(mini);
  }
}

/* ---------- Bookmarks & Comparison ---------- */
function saveSelection() {
  if (!state.selection || !data) return;
  if (saved.some(b => b.run === data.label && b.selection.id === state.selection.id)) { toast('此对象已保留'); return; }
  saved.push({id: 'bm:' + Date.now(), run: data.label, title: titleOf(data, state.selection), selection: JSON.parse(JSON.stringify(state.selection)), range: state.range && [...state.range], filter: state.filter && JSON.parse(JSON.stringify(state.filter)), mode: state.mode, tokenKey: state.tokenKey, note: ''});
  persist(); renderBookmarks(); toast('已保留当前对象与时刻状态');
}
function addCompare(item) {
  if (!['phase', 'step', 'evaluation'].includes(item.selection.type)) { toast('请选择阶段、步骤或评测进行对比'); return; }
  if (state.compare.some(c => c.selection.id === item.selection.id)) return;
  if (state.compare.length && state.compare[0].selection.type !== item.selection.type) { toast('请选择两个同类对象'); return; }
  if (state.compare.length === 2) { toast('最多对比两个对象'); return; }
  state.compare.push(item); renderBookmarks(); setStatusTab('saved');
}
function compareStats(model, selection) {
  const o = model.byId.get(selection.id); if (!o) return null;
  const type = selection.type, ss = type === 'step' ? [o] : type === 'phase' ? o.steps : model.steps.filter(s => s.round === o.index);
  const set = new Set(ss.map(s => s.step));
  return {o, ss, usage: M.sumUsage(ss), issues: model.issues.filter(i => set.has(i.step)), duration: type === 'evaluation' ? model.rounds[o.index].end - model.rounds[o.index].start : o.end - o.start};
}
let comparisonVersion = 0;
async function renderComparison() {
  const ticket = ++comparisonVersion, host = clear('#comparison');
  if (state.compare.length !== 2) return;
  const items = [...state.compare], models = await Promise.all(items.map(i => loadModel(i.run)));
  if (ticket !== comparisonVersion) return;
  const values = models.map((m, i) => compareStats(m, items[i].selection)); if (values.some(v => !v)) return;
  const rows = [['步骤数', ...values.map(v => fmt(v.ss.length))], ['耗时', ...values.map(v => secs(v.duration))], ...M.KEYS.map(k => [UK[k], ...values.map(v => fmt(v.usage[k]))]), ['操作问题', ...values.map(v => fmt(v.issues.length))]];
  host.className = 'comparison'; table(host, ['指标', ...items.map((i, n) => `${i.run} · ${titleOf(models[n], i.selection)}`)], rows);
}
function renderBookmarks() {
  const host = clear('#bookmarks'); $('#saved-tab-count').textContent = saved.length;
  if (!saved.length) host.append(el('div', 'empty', '点击右上「＋保留」可保存当前对象、时刻与备注。'));
  saved.forEach(b => {
    const row = el('div', 'bookmark'), head = el('div', 'bookmark-title');
    head.append(el('span', '', `${b.run} · ${b.title}`), button('×', () => { saved = saved.filter(x => x.id !== b.id); persist(); renderBookmarks(); }));
    row.append(head);
    const act = el('div', 'row-buttons'); act.append(button('恢复', () => go(b.run, b)), button('对比', () => addCompare({run: b.run, selection: b.selection})));
    row.append(act);
    const note = el('textarea'); note.value = b.note || ''; note.placeholder = '记录备注…'; note.oninput = () => { b.note = note.value; persist(); };
    row.append(note); host.append(row);
  });
  const controls = clear('#compare-controls');
  if (state.compare.length) {
    controls.append(el('h3', '', '同类对象对比'));
    state.compare.forEach((c, i) => { const r = el('div', 'row-buttons'); r.append(el('span', 'meta', `${c.run} · ${c.selection.id}`), button('移除', () => { state.compare.splice(i, 1); renderBookmarks(); })); controls.append(r); });
    controls.append(button('清空对比', () => { state.compare = []; renderBookmarks(); }));
  }
  renderComparison();
}

function setStatusTab(tab) {
  state.statusTab = tab;
  $('#status-view').hidden = tab !== 'current'; $('#saved-view').hidden = tab !== 'saved';
  $('#show-status').classList.toggle('on', tab === 'current'); $('#show-saved').classList.toggle('on', tab === 'saved');
}

/* ---------- Event Bindings ---------- */
$('#reset').onclick = () => { state.range = null; state.filter = null; state.selectedGate = null; render(); };
$('#reset-time').onclick = () => { state.range = null; render(); };
$('#clear-filter').onclick = () => { state.filter = null; render(); };
$('#help-toggle').onclick = () => { $('#help').hidden = !$('#help').hidden; $('#help-toggle').setAttribute('aria-expanded', String(!$('#help').hidden)); };
$('#save-selection').onclick = saveSelection;
$('#show-status').onclick = () => setStatusTab('current');
$('#show-saved').onclick = () => setStatusTab('saved');
all('#analysis-tabs button').forEach(b => b.onclick = () => setAnalysisTab(b.dataset.tab));
all('#prompt-subtabs button').forEach(b => b.onclick = () => setPromptSubTab(b.dataset.subtab));
all('#flow-modes button').forEach(b => b.onclick = () => { state.mode = b.dataset.mode; renderFlow(); });
$('#token-key').onchange = e => { state.tokenKey = e.target.value; renderFlow(); };
$('#goto-summary-btn').onclick = () => setAnalysisTab('summary');
all('#orbit-view-modes button').forEach(b => b.onclick = () => setOrbitView(b.dataset.orbitView));
$('#fisheye-toggle').onclick = () => { state.fisheyeOpen = !state.fisheyeOpen; renderOrbit(); };
$('#fisheye-reset').onclick = () => { state.fisheyeOpen = false; state.selectedGate = null; renderOrbit(); renderStatus(); };
$('#llm-config-btn').onclick = openLlmModal;
$('#llm-modal-close').onclick = () => { $('#llm-modal').hidden = true; };
window.addEventListener('keydown', e => { if (e.key === 'Escape' && !$('#llm-modal').hidden) $('#llm-modal').hidden = true; });
$('#llm-save-btn').onclick = saveLlmConfig;
$('#llm-test-btn').onclick = testLlmConnection;

let resizeTimer;
window.addEventListener('resize', () => { clearTimeout(resizeTimer); resizeTimer = setTimeout(() => { if (data) { renderTimeline(); renderBrush(); if (state.analysisTab === 'distribution') renderFlow(); } }, 180); });

probeLlmServer();
go(state.run);
})();
