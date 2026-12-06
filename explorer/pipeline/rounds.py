"""Segment a session into validation rounds.

A round is the block of model steps that ends with the step in which one
evaluation's feedback was observed. It starts right after the previous
evaluation's feedback step (or at step 1). Steps after the last evaluation form
the tail. Membership is by step number; the split between "work" and
"validation" inside a round is by time, using the evaluation launch time.
Nothing here is inferred from text: outcomes come from gate booleans, changes
from tool calls and from adjacent formal trial snapshots.
"""
from collections import Counter
from .common import check

CATEGORIES = ('read', 'change', 'shell', 'job', 'skill')


def _failed(evaluation):
    return sorted(k for k, v in evaluation['gates'].items() if v is False)


def segment(session, artifacts):
    label = session['label']; steps = session['steps']; calls = session['calls']
    by_seq = {c['seq']: c for c in calls}
    evaluations = artifacts['evaluations']; diffs = artifacts['diffs']
    check(label, '每次评测都能定位到反馈步骤', all(e['step'] is not None for e in evaluations))
    order = [e['step'] for e in evaluations]
    check(label, '评测反馈步骤严格递增', order == sorted(set(order)))
    rounds = []; previous = None; first = 1
    for index, e in enumerate(evaluations):
        ev = e['evaluation']; last = e['step']; partial = bool(e.get('gatesPartial'))
        members = [s for s in steps if first <= s['step'] <= last]
        inside = [c for c in calls if first <= c['step'] <= last]
        work = [c for c in inside if c['start'] < e['start']]
        failed = _failed(ev)
        item = dict(
            index=index, name=e['name'], kind=e['kind'], gatesPartial=partial, status=ev['status'],
            failedGates=failed, failedCount=len(failed), gateCount=None if partial else len(ev['gates']),
            firstStep=first, lastStep=last, start=members[0]['start'], evalStart=e['start'], end=members[-1]['end'],
            launchStep=by_seq[e['launchSeq']]['step'] if e.get('launchSeq') in by_seq else None,
            feedbackSeq=e['seq'], stepCount=len(members),
            counts={k: sum(c['category'] == k for c in work) for k in CATEGORIES},
            validationCounts={k: sum(c['category'] == k for c in inside if c['start'] >= e['start']) for k in CATEGORIES},
            errors=sum(bool(c['error']) for c in inside),
            nonzeroExits=sum(c['exitCode'] not in (None, 0) for c in inside),
            resultChars=sum(c['resultChars'] for c in inside),
            contextStart=members[0]['context'], contextEnd=members[-1]['context'],
            outputTokens=sum(s['usage']['outputTokens'] for s in members),
            changeTimes=[c['start'] for c in inside if c['category'] == 'change'],
            problemTimes=[c['start'] for c in inside if c['error'] or c['exitCode'] not in (None, 0)])
        touched = {}
        for c in inside:
            if c['category'] != 'change' or not c['path']:
                continue
            row = touched.setdefault(c['path'], dict(path=c['path'], calls=0, seqs=[], failed=0))
            row['calls'] += 1; row['seqs'].append(c['seq']); row['failed'] += bool(c['error'])
        item['touched'] = sorted(touched.values(), key=lambda r: -r['calls'])
        snapshot = []
        for d in diffs:
            if d['new'] != e['name']:
                continue
            body = [l for l in d['patch'].split('\n') if not l.startswith(('+++', '---'))]
            snapshot.append(dict(path=d['path'], old=d['old'], added=sum(l.startswith('+') for l in body),
                                 removed=sum(l.startswith('-') for l in body)))
        item['snapshot'] = snapshot
        if previous is None:
            item.update(previous=None, previousFeedbackStep=None, fixed=[], still=[], newFailures=[],
                        metricsIdentical=None, outcome='first')
        else:
            pe = previous['evaluation']; before = set(_failed(pe)); now = set(failed)
            comparable = not partial and not previous.get('gatesPartial')
            identical = (pe.get('metrics') == ev.get('metrics')) if comparable and pe.get('metrics') and ev.get('metrics') else None
            if pe['status'] == 'PASS':
                outcome = 'confirm' if ev['status'] == 'PASS' else 'regress'
            elif ev['status'] == 'PASS':
                outcome = 'resolved'
            elif not comparable:
                outcome = 'unknown'
            elif len(now) < len(before):
                outcome = 'partial'
            elif len(now) > len(before):
                outcome = 'regress'
            else:
                outcome = 'unchanged'
            item.update(previous=previous['name'], previousStatus=pe['status'], previousFailedCount=len(before),
                        previousFeedbackStep=first,
                        # Only gates observed as true count as fixed; a partial gate list observes nothing per gate.
                        fixed=sorted(g for g in before if ev['gates'].get(g) is True),
                        still=sorted(before & now), newFailures=sorted(now - before),
                        unobserved=sorted(g for g in before if g not in ev['gates']),
                        metricsIdentical=identical, outcome=outcome)
        rounds.append(item); previous = e; first = last + 1
    rest = [s for s in steps if s['step'] >= first]
    tail = dict(firstStep=first, lastStep=steps[-1]['step'], start=rest[0]['start'], end=rest[-1]['end'],
                stepCount=len(rest)) if rest else None
    covered = sum(r['stepCount'] for r in rounds) + (tail['stepCount'] if tail else 0)
    check(label, '回合与收尾恰好覆盖全部模型步骤', covered == len(steps), f'{covered}/{len(steps)}')
    check(label, '回合内调用数与全部调用一致',
          sum(sum(r['counts'].values()) + sum(r['validationCounts'].values()) for r in rounds)
          + sum(c['step'] >= first for c in calls) == len(calls))
    return dict(rounds=rounds, tail=tail)
