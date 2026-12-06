"""Standard OpenAI-compatible LLM adapter for ORBIT (stdlib only, zero mock data).

Configure via any of:
  1. code/orbit/llm_config.json (copy from llm_config.example.json)
  2. Environment variables: ORBIT_LLM_BASE_URL, ORBIT_LLM_API_KEY, ORBIT_LLM_MODEL
  3. UI modal in ORBIT when served via code/orbit/server.py

CLI batch mode (after configuring key & url):
  python3 code/orbit/llm_assist.py --test
  python3 code/orbit/llm_assist.py --batch all
"""
import argparse
import json
import os
import re
import time
import urllib.error
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
CONFIG_PATH = HERE / 'llm_config.json'
EXAMPLE_PATH = HERE / 'llm_config.example.json'
CACHE_PATH = HERE / 'llm_cache.json'


def load_config(override=None):
    cfg = {
        'base_url': 'https://api.deepseek.com/v1',
        'api_key': '',
        'model': 'deepseek-chat',
        'timeout_s': 60,
        'temperature': 0.2,
    }
    if EXAMPLE_PATH.exists():
        try:
            cfg.update(json.loads(EXAMPLE_PATH.read_text(encoding='utf-8')))
        except Exception:
            pass
    if CONFIG_PATH.exists():
        try:
            cfg.update(json.loads(CONFIG_PATH.read_text(encoding='utf-8')))
        except Exception:
            pass
    if os.environ.get('ORBIT_LLM_BASE_URL'):
        cfg['base_url'] = os.environ['ORBIT_LLM_BASE_URL']
    if os.environ.get('ORBIT_LLM_API_KEY'):
        cfg['api_key'] = os.environ['ORBIT_LLM_API_KEY']
    if os.environ.get('ORBIT_LLM_MODEL'):
        cfg['model'] = os.environ['ORBIT_LLM_MODEL']
    if override:
        for k, v in override.items():
            if v is not None and (k != 'api_key' or v != ''):
                cfg[k] = v
    cfg['base_url'] = str(cfg.get('base_url') or '').strip().rstrip('/')
    cfg['api_key'] = str(cfg.get('api_key') or '').strip()
    cfg['model'] = str(cfg.get('model') or '').strip()
    return cfg


def save_config(new_cfg):
    current = load_config()
    for k in ('base_url', 'model', 'timeout_s', 'temperature'):
        if k in new_cfg and new_cfg[k] is not None:
            current[k] = new_cfg[k]
    if 'api_key' in new_cfg and new_cfg['api_key'] not in (None, '', '__KEEP__'):
        current['api_key'] = str(new_cfg['api_key']).strip()
    CONFIG_PATH.write_text(json.dumps(current, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    return public_config(current)


def mask_key(key):
    if not key:
        return ''
    if len(key) <= 8:
        return '*' * len(key)
    return key[:4] + '…' + key[-4:]


def public_config(cfg):
    return {
        'configured': bool(cfg.get('base_url') and cfg.get('api_key') and cfg.get('model')),
        'base_url': cfg.get('base_url', ''),
        'model': cfg.get('model', ''),
        'masked_key': mask_key(cfg.get('api_key', '')),
        'timeout_s': cfg.get('timeout_s', 60),
    }


def load_cache():
    default = {'version': 1, 'summaries': {}, 'rules': [], 'preflights': []}
    if not CACHE_PATH.exists():
        return default
    try:
        data = json.loads(CACHE_PATH.read_text(encoding='utf-8'))
        if isinstance(data, dict):
            default.update(data)
    except Exception:
        pass
    return default


def save_cache(cache):
    CACHE_PATH.write_text(json.dumps(cache, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


def chat_endpoint(base_url):
    base = base_url.rstrip('/')
    if base.endswith('/chat/completions'):
        return base
    return base + '/chat/completions'


def build_chat_payload(cfg, system_prompt, user_prompt, max_tokens=1400):
    return {
        'model': cfg['model'],
        'temperature': float(cfg.get('temperature', 0.2)),
        'max_tokens': max_tokens,
        'messages': [
            {'role': 'system', 'content': system_prompt},
            {'role': 'user', 'content': user_prompt},
        ],
    }


def extract_json_block(text):
    text = (text or '').strip()
    fence = re.search(r'```(?:json)?\s*([\s\S]*?)```', text)
    if fence:
        text = fence.group(1).strip()
    start = min((i for i in (text.find('{'), text.find('[')) if i != -1), default=-1)
    if start > 0:
        text = text[start:]
    return json.loads(text)


def call_llm(cfg, system_prompt, user_prompt, max_tokens=1400):
    if not cfg.get('base_url') or not cfg.get('api_key') or not cfg.get('model'):
        raise RuntimeError('大模型接口未配置，请先填写 Base URL、API Key 和 Model。')
    url = chat_endpoint(cfg['base_url'])
    payload = build_chat_payload(cfg, system_prompt, user_prompt, max_tokens=max_tokens)
    body = json.dumps(payload, ensure_ascii=False).encode('utf-8')
    req = urllib.request.Request(
        url,
        data=body,
        headers={
            'Content-Type': 'application/json',
            'Authorization': f'Bearer {cfg["api_key"]}',
        },
        method='POST',
    )
    t0 = time.time()
    try:
        with urllib.request.urlopen(req, timeout=int(cfg.get('timeout_s', 60))) as resp:
            raw = resp.read().decode('utf-8', errors='replace')
    except urllib.error.HTTPError as e:
        detail = e.read().decode('utf-8', errors='replace')[:400]
        raise RuntimeError(f'LLM 接口返回 HTTP {e.code}：{detail}') from e
    except urllib.error.URLError as e:
        raise RuntimeError(f'无法连接 LLM 接口（{url}）：{e.reason}') from e
    latency_ms = int((time.time() - t0) * 1000)
    data = json.loads(raw)
    choices = data.get('choices') or []
    if not choices:
        raise RuntimeError('LLM 响应缺少 choices 字段')
    content = choices[0].get('message', {}).get('content', '')
    return {'content': content, 'latency_ms': latency_ms, 'usage': data.get('usage') or {}, 'model': data.get('model') or cfg['model']}


def test_connection(cfg):
    res = call_llm(cfg, 'Reply with JSON {"ok": true}.', 'ping', max_tokens=32)
    return {'ok': True, 'model': res['model'], 'latency_ms': res['latency_ms']}


SUMMARY_SYSTEM_PROMPT = """你是 ORBIT Agent 执行轨迹分析助手。严格遵守以下证据边界：
1. 只能依据输入 JSON 中的真实日志（命令、返回、reasoning、diff、评测门控、确定性回溯结果）作答，绝不编造不存在的步骤号、seq、文件或指标。
2. 明确区分三层信息：观察到的事实（可核查）、候选解释（模型草稿）、与验收问题的关系（若操作错误发生在验收失败之后或缺乏直接代码因果，必须明确说明“尚不能判定”或引用规则回溯的候选引入步）。
3. 禁止输出“置信度 95%”“已证明根因”“避免错误率提升”等无依据措辞。
4. 仅返回合法 JSON，结构如下：
{
  "observedFact": "2-3句中文事实总结",
  "candidateExplanation": "2-3句中文候选解释（模型草稿）",
  "relationToEval": "2-3句中文说明与验收问题的关系",
  "relationBadge": "归因：尚不能判定 | 候选引入：步骤 X | 模板遗留 | 直接修复关联",
  "shortEvidenceSummary": "1-2句用于右上证据图的简短自然语言整理",
  "citations": [{"label": "步骤 38", "type": "step", "step": 38}]
}"""


RULE_SYSTEM_PROMPT = """你是 ORBIT Agent 经验规则提炼助手。你的任务是根据 Agent 真实“失败评测/操作报错 → 诊断 → 有效修复 Diff → 转 PASS/恢复”的记录，提炼可复用于相似任务的高层自然语言规则。
严格遵守：
1. 只能从输入中的真实修复记录提炼规则，禁止凭空杜撰；每条规则必须注明真实证据来源（run、step、seq、gate）与边界说明（未验证跨任务收益百分比）。
2. 输出 1 到 3 条高价值、可执行的高层规则，不要复述琐碎行号。
3. 仅返回合法 JSON，结构如下：
{
  "rules": [
    {
      "title": "简短规则标题（8-18字）",
      "applicableScenario": "适用情境（1-2句）",
      "ruleText": "高层检查/执行规则正文（2-4句，清晰可操作）",
      "antiPattern": "反例：本次轨迹中犯了什么错（1-2句）",
      "fixPattern": "修正模式：Agent 实际如何改对（1-2句）",
      "tags": ["关键特征词或gate名"],
      "evidenceSummary": "依据：运行名 + 步骤/seq + 评测变化",
      "boundary": "边界说明：预防性检查建议，尚未经跨任务统计验证"
    }
  ]
}"""


PREFLIGHT_SYSTEM_PROMPT = """你是 ORBIT 相似任务执行前预检助手。给定一个新相似任务的描述/配置，以及用户已审核通过的高层规则库，请逐条检查哪些规则适用、可能踩哪些坑，并给出可直接注入 Agent System Prompt 的行动前检查清单。
严格遵守：不得夸大“保证一次通过”，仅基于提供的规则库作针对性提醒。
仅返回合法 JSON：
{
  "matchedRules": [{"ruleId": "...", "title": "...", "whyApplicable": "..."}],
  "checklist": ["行动前检查项 1", "行动前检查项 2"],
  "systemPromptSnippet": "一段可直接粘贴给 Coding Agent 的精炼提醒"
}"""


def summarize_event(cfg, packet):
    user_prompt = '请严格依据以下真实执行证据包生成三段式信息总结 JSON：\n' + json.dumps(packet, ensure_ascii=False)
    res = call_llm(cfg, SUMMARY_SYSTEM_PROMPT, user_prompt, max_tokens=900)
    parsed = extract_json_block(res['content'])
    for k in ('observedFact', 'candidateExplanation', 'relationToEval'):
        if not isinstance(parsed.get(k), str) or not parsed[k].strip():
            raise RuntimeError(f'LLM 返回缺少必要字段 {k}')
    parsed['model'] = res['model']
    parsed['generatedAt'] = time.strftime('%Y-%m-%d %H:%M:%S')
    parsed['status'] = 'draft'
    parsed['latency_ms'] = res['latency_ms']
    return parsed


def extract_rules(cfg, trace_bundle):
    user_prompt = '请依据以下真实 Agent 修正与验证证据包提炼高层可执行规则 JSON：\n' + json.dumps(trace_bundle, ensure_ascii=False)
    res = call_llm(cfg, RULE_SYSTEM_PROMPT, user_prompt, max_tokens=1400)
    parsed = extract_json_block(res['content'])
    rules = parsed.get('rules')
    if not isinstance(rules, list) or not rules:
        raise RuntimeError('LLM 未返回有效的 rules 列表')
    now = time.strftime('%Y-%m-%d %H:%M:%S')
    normalized = []
    for idx, r in enumerate(rules):
        if not r.get('ruleText'):
            continue
        normalized.append({
            'id': f"rule:{trace_bundle.get('run', 'run')}:{int(time.time())}:{idx}",
            'run': trace_bundle.get('run', ''),
            'sourceId': trace_bundle.get('sourceId', ''),
            'title': str(r.get('title') or '未命名规则').strip(),
            'applicableScenario': str(r.get('applicableScenario') or '').strip(),
            'ruleText': str(r.get('ruleText') or '').strip(),
            'antiPattern': str(r.get('antiPattern') or '').strip(),
            'fixPattern': str(r.get('fixPattern') or '').strip(),
            'tags': [str(t) for t in (r.get('tags') or []) if str(t).strip()],
            'evidenceSummary': str(r.get('evidenceSummary') or '').strip(),
            'boundary': str(r.get('boundary') or '预防性检查建议，待人工审核，未验证跨任务收益。').strip(),
            'evidenceRefs': trace_bundle.get('evidenceRefs') or [],
            'status': 'draft',
            'model': res['model'],
            'generatedAt': now,
        })
    return {'rules': normalized, 'model': res['model'], 'latency_ms': res['latency_ms']}


def preflight_check(cfg, task_description, rules):
    user_prompt = json.dumps({'newTask': task_description, 'approvedRules': rules}, ensure_ascii=False)
    res = call_llm(cfg, PREFLIGHT_SYSTEM_PROMPT, user_prompt, max_tokens=1100)
    parsed = extract_json_block(res['content'])
    parsed['model'] = res['model']
    parsed['generatedAt'] = time.strftime('%Y-%m-%d %H:%M:%S')
    parsed['latency_ms'] = res['latency_ms']
    return parsed


def load_run_bundle_from_js(run_id, label):
    p = HERE / 'evidence' / f'{run_id}.js'
    text = p.read_text(encoding='utf-8')
    marker = f'window.ORBIT_EVIDENCE[{json.dumps(label)}]='
    idx = text.find(marker)
    if idx == -1:
        raise RuntimeError(f'无法解析证据文件 {p}')
    payload = text[idx + len(marker):].rstrip(';\n ')
    return json.loads(payload)


def batch_generate(cfg, target_run='all'):
    orbit_text = (HERE / 'data.js').read_text(encoding='utf-8')
    orbit = json.loads(orbit_text.removeprefix('window.ORBIT = ').rstrip(';\n'))
    cache = load_cache()
    runs = [r for r in orbit['runs'] if target_run == 'all' or r['label'] == target_run]
    for r in runs:
        raw = load_run_bundle_from_js(r['id'], r['label'])
        evals = raw.get('evaluations') or []
        diffs = raw.get('diffs') or []
        rounds = raw.get('rounds') or []
        for idx, e in enumerate(evals):
            if e.get('evaluation', {}).get('status') != 'FAIL':
                continue
            rd = rounds[idx] if idx < len(rounds) else {}
            packet = {
                'run': r['label'],
                'kind': 'evaluation',
                'evalIndex': idx + 1,
                'name': e.get('name'),
                'step': e.get('step'),
                'status': e.get('evaluation', {}).get('status'),
                'failedGates': [k for k, v in (e.get('evaluation', {}).get('gates') or {}).items() if v is False],
                'metrics': e.get('evaluation', {}).get('metrics') or {},
                'diffsInNextRound': [{'path': d['path'], 'patch': d['patch'][:1500]} for d in diffs[:3]],
                'roundOutcome': rd.get('outcome'),
            }
            key = f"{r['label']}:evaluation:{r['label']}:eval:{idx}"
            print(f'Summarizing {key} ...')
            cache['summaries'][key] = summarize_event(cfg, packet)
        trace_bundle = {
            'run': r['label'],
            'sourceId': f"{r['label']}:run",
            'evaluations': [{'index': i + 1, 'step': e['step'], 'name': e['name'], 'status': e['evaluation']['status'], 'failed': [k for k, v in e['evaluation']['gates'].items() if v is False]} for i, e in enumerate(evals)],
            'diffs': [{'old': d['old'], 'new': d['new'], 'path': d['path'], 'patch': d['patch'][:2000]} for d in diffs[:4]],
            'evidenceRefs': [{'run': r['label'], 'type': 'evaluation', 'id': f"{r['label']}:eval:{i}", 'label': f"{r['label']} 评测 {i+1}"} for i in range(len(evals))],
        }
        print(f"Extracting high-level rules for {r['label']} ...")
        extracted = extract_rules(cfg, trace_bundle)
        cache['rules'] = [x for x in cache['rules'] if x.get('run') != r['label']] + extracted['rules']
        save_cache(cache)
    print(f"DONE: saved {len(cache['summaries'])} summaries and {len(cache['rules'])} rules to {CACHE_PATH}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--test', action='store_true', help='Test configured LLM connection')
    parser.add_argument('--batch', metavar='RUN', help='Batch generate real summaries & rules (all|Baseline|L1|L2|L3|L4)')
    args = parser.parse_args()
    cfg = load_config()
    if args.test:
        print(json.dumps(test_connection(cfg), ensure_ascii=False, indent=2))
    elif args.batch:
        batch_generate(cfg, args.batch)
    else:
        print(json.dumps(public_config(cfg), ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()
