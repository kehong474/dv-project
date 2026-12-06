"""数据管线的公共工具：路径、哈希、文本长度、校验记录。"""
import hashlib
import json
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
ROOT = HERE.parent
BASE = ROOT / 'data' / 'DSH数据_GNC运行'
OUT = HERE / 'data'

CHECKS = []


def check(run, name, ok, detail=''):
    """记录一条一致性校验结果；页面的“数据质量”面板和文档都引用它。"""
    CHECKS.append({'run': run, 'name': name, 'ok': bool(ok), 'detail': str(detail)})
    return bool(ok)


def read_jsonl(p):
    rows = []
    with open(p, encoding='utf-8') as f:
        for line in f:
            if line.strip():
                rows.append(json.loads(line))
    return rows


def read_json(p):
    return json.loads(Path(p).read_text(encoding='utf-8-sig'))


def sha256(b):
    return hashlib.sha256(b).hexdigest()


def u16(s):
    """JS 字符串长度（UTF-16 码元数），页面按它切分 token。"""
    return len(s.encode('utf-16-le')) // 2


def msg_text(message):
    return ''.join(b.get('text', '') for b in message.get('content', []))


def run_dirs():
    return sorted(p for p in BASE.glob('deepseek-*') if p.is_dir())


def run_label(name):
    return 'Baseline' if 'baseline' in name else name.split('-')[1].upper()


def native_file(run_dir):
    return next(run_dir.glob('native/**/session.v4.jsonl'))


def norm_path(p):
    """Windows / WSL 绝对路径 → 相对工程根（D:/Codes/gnc-bench）的 posix 路径。"""
    if not p:
        return p
    q = p.replace('\\', '/')
    q = re.sub(r'^[A-Za-z]:/+Codes/gnc-bench/?', '', q)
    q = re.sub(r'^/mnt/[a-z]/Codes/gnc-bench/?', '', q)
    q = re.sub(r'/+', '/', q).strip('/')
    return q or '.'


def path_area(p, run_id):
    """把访问路径归到少数几个有解释意义的区域。"""
    own = 'runs/' + run_id
    if p == own or p.startswith(own + '/'):
        rest = p[len(own) + 1:]
        for name in ('candidate', 'trials', 'dev'):
            if rest == name or rest.startswith(name + '/'):
                return name
        return 'run'
    if p.startswith('runs'):
        return 'runs-other'
    if p.startswith('runtime/aignc/v2_mini'):
        return 'template'
    if p.startswith('runtime/aignc/GNC_Corelib'):
        return 'corelib'
    if p.startswith('runtime/aignc/42'):
        return 'sim42'
    if p.startswith('runtime'):
        return 'runtime'
    if p.startswith('common'):
        return 'common'
    if p.startswith('data'):
        return 'taskdata'
    return 'other'


def dumps(obj):
    return json.dumps(obj, ensure_ascii=False, separators=(',', ':'))
