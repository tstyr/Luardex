"""API 0 search over an offline projection of Flow Result objects."""
import json
import sys
from pathlib import Path


def fits(text, limit):
    if not isinstance(text, str) or not text or any(ord(c) < 32 or ord(c) == 127 for c in text):
        return False
    try:
        return len(text.encode("utf-16-le")) <= limit * 2
    except UnicodeEncodeError:
        return False


def project(rows):
    if not isinstance(rows, list):
        return []
    ranked = []
    for index, row in enumerate(rows):
        if not isinstance(row, dict) or not fits(row.get("Title"), 80):
            continue
        result = {"id": f"row-{index}", "title": row["Title"]}
        if fits(row.get("SubTitle"), 160):
            result["description"] = row["SubTitle"]
        score = row.get("Score")
        ranked.append((score if type(score) is int else 0, result))
    return [result for _, result in sorted(ranked, key=lambda pair: -pair[0])]


def error(code):
    return {"error": {"code": code, "message": "Request rejected"}}


class Plugin:
    def __init__(self, rows):
        self.rows = project(rows)
        self.ready = False
        self.generation = None
        self.visible = {}
        self.label = "未選択"

    def request(self, method, params):
        if method == "initialize" and not self.ready:
            version = params.get("apiVersion")
            if type(version) is not int or version != 0 or not fits(params.get("id"), 64):
                return error(-32602)
            self.ready = True
            return {"result": {"apiVersion": 0}}
        if method not in ("render", "search"):
            return error(-32601)
        if not self.ready:
            return error(-32602)
        if method == "render":
            if params.get("target") != "topbar":
                return error(-32602)
            return {"result": {"items": [{"type": "text", "text": self.label}]}}

        query, generation = params.get("query"), params.get("generation")
        limit = params.get("limit", 8)
        if (not fits(query, 256) or type(generation) is not int or generation < 0
                or type(limit) is not int or limit < 1):
            return error(-32602)
        matches = []
        needle = query.casefold()
        for row in self.rows:
            if needle in row["title"].casefold():
                matches.append(row)
                if len(matches) == min(8, limit):
                    break
        self.generation = generation
        self.visible = {r["id"]: r["title"] for r in matches}
        return {"result": {"results": matches}}

    def notify(self, method, params):
        generation = params.get("generation")
        if type(generation) is not int or generation != self.generation:
            return
        if method == "search.cancel":
            self.visible.clear()
        key = params.get("id")
        if method == "search.activate" and isinstance(key, str) and key in self.visible:
            # Demonstrate selection locally. Never execute a supplied action or path.
            self.label = self.visible[key]
            self.visible.clear()
            return {"method": "invalidate", "params": {}}


def reject_constant(value):
    raise ValueError(value)


def serve(plugin, source, sink):
    for raw in source:
        if not raw.endswith(b"\n"):
            break
        line = raw[:-1].removesuffix(b"\r")
        if not line or len(line) > 65536:
            continue
        try:
            msg = json.loads(line.decode("utf-8"), parse_constant=reject_constant)
        except (ValueError, RecursionError):
            continue
        if not isinstance(msg, dict) or msg.get("jsonrpc") != "2.0" or "result" in msg or "error" in msg:
            continue
        method, params = msg.get("method"), msg.get("params", {})
        if not isinstance(method, str) or not method or not isinstance(params, dict):
            continue
        if "id" in msg:
            number = msg["id"]
            if type(number) is not int or not 1 <= number <= 2147483647:
                continue
            reply = {"id": number, **plugin.request(method, params)}
        elif method == "shutdown":
            break
        else:
            reply = plugin.notify(method, params)
        if reply:
            data = json.dumps({"jsonrpc": "2.0", **reply}, ensure_ascii=False)
            sink.write(data.encode("utf-8") + b"\n")
            sink.flush()


if __name__ == "__main__":
    rows = json.loads(Path(__file__).with_name("results.json").read_text(encoding="utf-8"))
    serve(Plugin(rows), sys.stdin.buffer, sys.stdout.buffer)
