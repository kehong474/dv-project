"""Cluster agent steps semantically and emit data for the orbit / nebula prototype.

Run from the project root:
    /opt/miniconda3/envs/ART1422/bin/python code/orbit/semantic_build.py

Inputs : native session logs (reasoning text), analysis/steps.json, analysis/calls.json,
         explorer/data/summary.json (round segmentation).
Output : code/orbit/data.js  (window.ORBIT = {...})
"""
import glob
import json
import re
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np
import umap
from sklearn.cluster import KMeans
from sklearn.decomposition import TruncatedSVD
from sklearn.feature_extraction.text import TfidfVectorizer
from sklearn.metrics import silhouette_score
from sklearn.preprocessing import normalize

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / 'data' / 'DSH数据_GNC运行'
OUT = Path(__file__).resolve().parent / 'data.js'
REASON_CAP = 2000   # characters of reasoning used per step
ARG_CAP = 400       # characters of each call's arguments used
SEED = 7
MODEL = Path(__file__).resolve().parent / 'model'   # intfloat/multilingual-e5-small
NAMES = Path(__file__).resolve().parent / 'names.json'


def rows(obj):
    if isinstance(obj, list):
        return obj
    return [r for v in obj.values() for r in (v if isinstance(v, list) else [v])]


def num(v, default=0.0):
    try:
        return float(v)
    except (TypeError, ValueError):
        return default


def as_text(v):
    return v if isinstance(v, str) else json.dumps(v, ensure_ascii=False)


def truthy(v):
    return v is True or str(v) == 'True'


def exit_code(v):
    if v is None or str(v) in ('None', ''):
        return None
    return int(float(v))


summary = json.load(open(ROOT / 'explorer' / 'data' / 'summary.json'))
steps_raw = rows(json.load(open(ROOT / 'analysis' / 'steps.json')))
calls_raw = rows(json.load(open(ROOT / 'analysis' / 'calls.json')))

calls_by = defaultdict(list)
for c in calls_raw:
    calls_by[(c['run'], int(num(c['step'])))].append(c)

# reasoning / visible text per step from the native logs
texts = {}
for run in summary['runs']:
    path = glob.glob(str(DATA / run['id'] / 'native' / '*' / '*' / 'session.v4.jsonl'))[0]
    for line in open(path):
        r = json.loads(line)
        if r['type'] != 'assistant/message':
            continue
        content = r['data']['message']['content']
        reasoning = '\n'.join(b.get('text', '') for b in content if b['type'] == 'reasoning')
        visible = '\n'.join(b.get('text', '') for b in content if b['type'] == 'text')
        texts[(run['label'], r['data']['step'])] = (reasoning.strip(), visible.strip())

records = []
for s in steps_raw:
    run, step = s['run'], int(num(s['step']))
    reasoning, visible = texts.get((run, step), ('', ''))
    calls = calls_by.get((run, step), [])
    doc = [reasoning[:REASON_CAP], visible[:REASON_CAP]]
    for c in calls:
        doc.append(f"{c['tool']} {as_text(c['arguments'])[:ARG_CAP]}")
    records.append(dict(run=run, step=step, s=s, calls=calls, reasoning=reasoning, visible=visible,
                        doc='\n'.join(d for d in doc if d)))

docs = [r['doc'] or 'empty' for r in records]


def embed(texts):
    """Mean-pooled multilingual-e5-small sentence vectors (local model, no network)."""
    import torch
    from transformers import AutoModel, AutoTokenizer
    tok = AutoTokenizer.from_pretrained(str(MODEL)); model = AutoModel.from_pretrained(str(MODEL)).eval()
    out = []
    for i in range(0, len(texts), 16):
        b = tok(['query: ' + t for t in texts[i:i + 16]], padding=True, truncation=True, max_length=512,
                return_tensors='pt')
        with torch.no_grad():
            h = model(**b).last_hidden_state
        m = b['attention_mask'].unsqueeze(-1)
        out.append(((h * m).sum(1) / m.sum(1)).numpy())
    return np.vstack(out)


def semantic_doc(r):
    """What the step is about: reasoning first, then each call as tool + its key argument."""
    parts = [(r['reasoning'] or r['visible'])[:1200]]
    for c in r['calls']:
        parts.append(f"{c['tool']}: {as_text(c['arguments'])[:300]}")
    return '\n'.join(p for p in parts if p) or 'empty'


tfidf = TfidfVectorizer(analyzer='char_wb', ngram_range=(2, 4), sublinear_tf=True, min_df=2,
                        max_features=30000).fit_transform(docs)
base = normalize(TruncatedSVD(n_components=50, random_state=SEED).fit_transform(tfidf))
raw = embed([semantic_doc(r) for r in records])
emb = normalize(raw - raw.mean(0))          # centring removes the shared "everything is similar" direction
# cluster in a 10-d UMAP space (as BERTopic does); report quality in the original space too
low = umap.UMAP(n_neighbors=15, n_components=10, min_dist=0.0, metric='cosine', random_state=SEED).fit_transform(emb)

print('k  sil(umap10)  sil(e5 cosine)  | sil(tfidf baseline, own kmeans)')
scores = {}; orig = {}
for k in range(5, 13):
    lab = KMeans(n_clusters=k, n_init=20, random_state=SEED).fit_predict(low)
    scores[k] = silhouette_score(low, lab); orig[k] = silhouette_score(emb, lab, metric='cosine')
    bl = KMeans(n_clusters=k, n_init=20, random_state=SEED).fit_predict(base)
    print(k, round(scores[k], 3), round(orig[k], 3), '|', round(silhouette_score(base, bl, metric='cosine'), 3),
          'largest', np.bincount(lab).max())
K = max(scores, key=scores.get)
labels = KMeans(n_clusters=K, n_init=20, random_state=SEED).fit_predict(low)
print('chosen k =', K)
# second level: a cluster holding more than a fifth of all steps is split once more
for big in [k for k in range(K) if (labels == k).sum() > 0.2 * len(labels)]:
    idx = np.where(labels == big)[0]
    best = max(range(2, 5), key=lambda j: silhouette_score(
        low[idx], KMeans(n_clusters=j, n_init=20, random_state=SEED).fit_predict(low[idx])))
    sub = KMeans(n_clusters=best, n_init=20, random_state=SEED).fit_predict(low[idx])
    for j in range(1, best):
        labels[idx[sub == j]] = K; K += 1
    print(f'split cluster of {len(idx)} steps into {best}: {np.bincount(sub).tolist()}')
split_sil = (float(silhouette_score(low, labels)), float(silhouette_score(emb, labels, metric='cosine')))
print('final k =', K, 'silhouette umap10 / e5:', [round(v, 3) for v in split_sil])

xy = umap.UMAP(n_neighbors=15, min_dist=0.25, metric='cosine', random_state=SEED).fit_transform(emb)
xy = (xy - xy.min(0)) / (xy.max(0) - xy.min(0))

# keywords per cluster: word-level tf-idf of the concatenated cluster text
word = TfidfVectorizer(token_pattern=r'[A-Za-z_][A-Za-z_0-9\.]{2,}|[一-鿿]{2,4}', max_df=0.6,
                       sublinear_tf=True, max_features=8000)
cluster_docs = [' '.join(d for d, l in zip(docs, labels) if l == k) for k in range(K)]
wm = word.fit_transform(cluster_docs).toarray()
vocab = np.array(word.get_feature_names_out())
# order clusters by mean position in the run so colours read roughly "early -> late"
pos = defaultdict(list)
run_len = Counter(r['run'] for r in records)
for r, l in zip(records, labels):
    pos[l].append(r['step'] / run_len[r['run']])
order = sorted(range(K), key=lambda k: np.mean(pos[k]))
remap = {old: new for new, old in enumerate(order)}

clusters = []
for old in order:
    members = [r for r, l in zip(records, labels) if l == old]
    tools = Counter(c['tool'] for r in members for c in r['calls'])
    clusters.append(dict(
        id=remap[old], count=len(members),
        terms=[str(t) for t in vocab[np.argsort(-wm[old])[:8]]],
        tools=tools.most_common(4),
        runs=dict(Counter(r['run'] for r in members)),
        meanPos=round(float(np.mean(pos[old])), 3)))
    idx = [i for i, l in enumerate(labels) if l == old]
    centre = low[idx].mean(0)
    near = [idx[j] for j in np.argsort(((low[idx] - centre) ** 2).sum(1))[:4]]
    clusters[-1]['samples'] = [dict(run=records[i]['run'], step=records[i]['step'],
                                    text=semantic_doc(records[i])[:260]) for i in near]
    for smp in clusters[-1]['samples']:
        print('     ·', smp['run'], smp['step'], smp['text'][:200].replace('\n', ' | '))
    print(f"C{remap[old]} n={len(members):3d} pos={clusters[-1]['meanPos']:.2f} "
          f"tools={tools.most_common(3)} terms={clusters[-1]['terms']}")

by_run = defaultdict(list)
for r, l, p in zip(records, labels, xy):
    s = r['s']
    errors = []
    for c in r['calls']:
        code = exit_code(c.get('explicit_exit_code'))
        if truthy(c.get('is_error')) or code not in (None, 0):
            errors.append(dict(tool=c['tool'], exit=code, isError=truthy(c.get('is_error')),
                               tail=as_text(c.get('result_tail') or c.get('result_excerpt') or '')[-300:]))
    by_run[r['run']].append(dict(
        step=r['step'], t=num(s['elapsed_s']), dur=num(s['total_step_s']),
        out=num(s['output_tokens']), ctx=num(s['context_tokens']),
        cluster=remap[l], x=round(float(p[0]), 4), y=round(float(p[1]), 4),
        tools=[c['tool'] for c in r['calls']],
        args=[as_text(c['arguments'])[:200] for c in r['calls']],
        errors=errors, hasText=bool(r['reasoning'] or r['visible']),
        reason=(r['reasoning'] or r['visible'])[:700]))

runs = []
for run in summary['runs']:
    steps = sorted(by_run[run['label']], key=lambda d: d['step'])
    rounds = [dict(index=r['index'], name=r['name'], kind=r['kind'], status=r['status'],
                   failedCount=r['failedCount'], gateCount=r['gateCount'], outcome=r['outcome'],
                   firstStep=r['firstStep'], lastStep=r['lastStep'], failedGates=r['failedGates'])
              for r in run['rounds']]
    feedback = {r['lastStep']: r for r in rounds}
    for d in steps:
        r = feedback.get(d['step'])
        d['eval'] = dict(status=r['status'], failed=r['failedCount'], name=r['name']) if r else None
        # a non-zero exit on a FAIL feedback step is the evaluation itself, not an operation error
        if r and r['status'] == 'FAIL':
            d['errors'] = [e for e in d['errors'] if e['isError']]
    runs.append(dict(label=run['label'], id=run['id'], steps=steps, rounds=rounds, tail=run['tail']))
    print(run['label'], 'steps', len(steps), 'opError steps', sum(bool(d['errors']) for d in steps),
          'rounds', [(r['status'], r['failedCount']) for r in rounds])

names = json.load(open(NAMES)) if NAMES.exists() else {}
if names.get('k') == K:
    for c in clusters:
        c['name'] = names['names'][c['id']]
payload = dict(k=K, silhouette=round(split_sil[0], 3), silhouetteOriginal=round(split_sil[1], 3),
               clusters=clusters, runs=runs,
               method='multilingual-e5-small sentence vectors -> UMAP 10d -> KMeans; UMAP 2d for layout')
OUT.write_text('window.ORBIT = ' + json.dumps(payload, ensure_ascii=False) + ';\n', encoding='utf-8')
print('wrote', OUT, OUT.stat().st_size, 'bytes')
