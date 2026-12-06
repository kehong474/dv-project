"""Local ORBIT static + optional OpenAI-compatible LLM proxy server (stdlib only).

Usage from project root:
  python3 code/orbit/server.py --port 8766 --bind 127.0.0.1
Open:
  http://127.0.0.1:8766/code/orbit/index.html
"""
import argparse
import functools
import json
import sys
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))

import llm_assist  # noqa: E402


class OrbitHandler(SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header('Cache-Control', 'no-cache')
        super().end_headers()

    def _read_json(self):
        length = int(self.headers.get('Content-Length') or 0)
        raw = self.rfile.read(length) if length > 0 else b'{}'
        return json.loads(raw.decode('utf-8') or '{}')

    def _send_json(self, status, payload):
        body = json.dumps(payload, ensure_ascii=False).encode('utf-8')
        self.send_response(status)
        self.send_header('Content-Type', 'application/json; charset=utf-8')
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == '/api/llm/config':
            cfg = llm_assist.load_config()
            return self._send_json(200, llm_assist.public_config(cfg))
        if self.path == '/api/llm/cache':
            return self._send_json(200, llm_assist.load_cache())
        return super().do_GET()

    def do_POST(self):
        try:
            data = self._read_json()
        except Exception as e:
            return self._send_json(400, {'error': f'请求 JSON 解析失败：{e}'})
        try:
            if self.path == '/api/llm/config':
                pub = llm_assist.save_config(data)
                return self._send_json(200, pub)
            if self.path == '/api/llm/test':
                cfg = llm_assist.load_config(data.get('config'))
                return self._send_json(200, llm_assist.test_connection(cfg))
            if self.path == '/api/llm/summarize':
                cfg = llm_assist.load_config(data.get('config'))
                packet = data.get('packet') or {}
                cache_key = data.get('cacheKey') or ''
                result = llm_assist.summarize_event(cfg, packet)
                if cache_key:
                    cache = llm_assist.load_cache()
                    cache['summaries'][cache_key] = result
                    llm_assist.save_cache(cache)
                return self._send_json(200, {'cacheKey': cache_key, 'summary': result})
            if self.path == '/api/llm/extract-rules':
                cfg = llm_assist.load_config(data.get('config'))
                bundle = data.get('traceBundle') or {}
                result = llm_assist.extract_rules(cfg, bundle)
                cache = llm_assist.load_cache()
                existing_ids = {r.get('id') for r in cache['rules']}
                for rule in result['rules']:
                    if rule['id'] not in existing_ids:
                        cache['rules'].append(rule)
                llm_assist.save_cache(cache)
                return self._send_json(200, result)
            if self.path == '/api/llm/preflight':
                cfg = llm_assist.load_config(data.get('config'))
                result = llm_assist.preflight_check(cfg, data.get('taskDescription') or '', data.get('rules') or [])
                return self._send_json(200, result)
            return self._send_json(404, {'error': f'未知接口：{self.path}'})
        except Exception as e:
            return self._send_json(502, {'error': str(e)})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bind', default='127.0.0.1')
    parser.add_argument('--port', type=int, default=8766)
    args = parser.parse_args()
    handler = functools.partial(OrbitHandler, directory=str(ROOT))
    server = ThreadingHTTPServer((args.bind, args.port), handler)
    print(f'ORBIT server running at http://{args.bind}:{args.port}/code/orbit/index.html (LLM proxy enabled)', flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == '__main__':
    main()
