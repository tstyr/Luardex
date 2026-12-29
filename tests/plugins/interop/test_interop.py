"""Linux subprocess tests. Only the Windows host and external data are simulated."""
import io
import json
import os
from pathlib import Path
import select
import subprocess
import sys
import time
import unittest

from jsonschema import Draft202012Validator
from referencing import Registry, Resource

from flow.plugin import Plugin, project, serve


HERE = Path(__file__).resolve().parent
SDK = HERE.parents[2] / "sdk/schemas"
FIXTURES = HERE.parent / "fixtures/v0"
TARGET = Path(os.environ.get("CARGO_TARGET_DIR", HERE / "rust/target"))
COMMANDS = {
    "flow": [sys.executable, HERE / "flow/plugin.py"],
    "widget": ["node", HERE / "widget/plugin.mts", "glazewm",
               sys.executable, "-c", "import sys; sys.stdout.buffer.write(open(sys.argv[1],'rb').read())",
               HERE / "widget/workspaces.json"],
    "rust": [TARGET / "debug/power-probe"],
    "csharp": ["dotnet", HERE / "csharp/bin/Release/net10.0/PowerProbe.dll"],
}


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


schemas = {p.name: read(p) for p in SDK.glob("*.schema.json")}
registry = Registry().with_resources((k, Resource.from_contents(v)) for k, v in schemas.items())


def validator(name):
    return Draft202012Validator(schemas[name + ".schema.json"], registry=registry)


def frames(name):
    return [json.loads(line) for line in (FIXTURES / f"{name}.jsonl").read_bytes().splitlines()]


def frame(method, number=None, **params):
    msg = {"jsonrpc": "2.0", "method": method, "params": params}
    if number is not None:
        msg["id"] = number
    return msg


def encode(msg):
    return json.dumps(msg, ensure_ascii=False).encode() + b"\r\n"


class Host:
    """One live pipe pair. Keep the input open until shutdown to catch missing flushes."""

    def __init__(self, case, name, command=None):
        self.case = case
        self.manifest = read(HERE / name / "plugin.json")
        self.child = subprocess.Popen(command or COMMANDS[name], stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, bufsize=0)
        case.addCleanup(self.close)
        self.buffer = b""

    def close(self):
        if self.child.poll() is None:
            self.child.kill()
        self.child.wait(timeout=5)
        self.child.stdin.close()
        self.child.stdout.close()

    def send(self, msg):
        validator("protocol").validate(msg)
        self.child.stdin.write(encode(msg))

    def receive(self):
        deadline = time.monotonic() + 5  # Test watchdog, not a simulation of Windows timings.
        while b"\n" not in self.buffer:
            pipe = self.child.stdout
            self.case.assertTrue(select.select([pipe], [], [], max(0, deadline - time.monotonic()))[0],
                                 "plugin did not flush a frame")
            data = pipe.read(65538)
            self.case.assertTrue(data, "plugin exited mid-session")
            self.buffer += data
        line, self.buffer = self.buffer.split(b"\n", 1)
        self.case.assertLessEqual(len(line.removesuffix(b"\r")), 65536)
        msg = json.loads(line.decode("utf-8"))
        validator("protocol").validate(msg)
        return msg

    def call(self, msg, code=None):
        self.send(msg)
        response = self.receive()
        self.case.assertEqual(response["id"], msg["id"])
        if code is not None:
            self.case.assertEqual(response["error"]["code"], code)
            return
        result = response["result"]
        if msg["method"] == "render":
            validator("view" if msg["params"]["target"] == "widget" else "render").validate(result)
        if msg["method"] == "search":
            validator("search").validate(result)
            ids = [item["id"] for item in result["results"]]
            self.case.assertEqual(len(ids), len(set(ids)))
        return result

    def start(self):
        p = {"apiVersion": 0, "id": self.manifest["id"], "features": self.manifest["requires"]}
        self.case.assertEqual(self.call(frame("initialize", 1, **p))["apiVersion"], 0)

    def invalidated(self):
        notice = self.receive()
        self.case.assertNotIn("id", notice)
        self.case.assertEqual(notice["method"], "invalidate")

    def status(self):
        result = self.call(frame("render", 10, target="widget", widget="status"))
        return result["view"]["children"][0]["text"]

    def topbar(self):
        return self.call(frame("render", 11, target="topbar"))["items"][0]["text"]

    def stop(self):
        self.send(frame("shutdown"))
        self.case.assertEqual(self.child.wait(timeout=5), 0)
        self.case.assertEqual(self.buffer + self.child.stdout.read(), b"")


class Contract(unittest.TestCase):
    def test_published_fixtures(self):
        for name in ("valid", "negotiation", "invalid"):
            for msg in frames(name):
                with self.subTest(name=name, msg=msg):
                    self.assertEqual(validator("protocol").is_valid(msg), name != "invalid")

    def test_manifests_and_tool_scripts(self):
        for name in COMMANDS:
            manifest = read(HERE / name / "plugin.json")
            validator("manifest").validate(manifest)
            self.assertEqual("search" in manifest["contributes"], "launcher:query" in manifest["permissions"])
        for path in (HERE / "power-test.json", HERE / "flow/test.json"):
            validator("script").validate(read(path))

    def test_negotiation_and_errors(self):
        for name in COMMANDS:
            for fixture in ("valid", "negotiation"):  # no features / extra keys
                with self.subTest(name=name, fixture=fixture):
                    host = Host(self, name)
                    host.child.stdin.write(b"\n{broken}\n" + b"".join(map(encode, frames("invalid"))))
                    host.call(frame("render", 9, target="topbar"), -32602)
                    host.call(frame("initialize", 2, apiVersion=1, id="example.plugin"), -32602)
                    self.assertEqual(host.call(frames(fixture)[0]), {"apiVersion": 0})
                    host.send(frame("future.notice"))
                    host.call(frame("future.call", 2147483647), -32601)
                    host.stop()

    def test_unterminated_eof_and_byte_boundary(self):
        init = encode(frames("valid")[0])
        # A rejected request must not consume the one successful initialization.
        padded = b" " * (65536 - len(init) + 2) + init
        for name, command in COMMANDS.items():
            with self.subTest(name=name):
                data = b"\xef\xbb\xbf" + init + b" " + padded + padded + init.rstrip()
                result = subprocess.run(command, input=data, stdout=subprocess.PIPE, check=True, timeout=5)
                self.assertEqual([json.loads(line) for line in result.stdout.splitlines()],
                                 [frames("valid")[1]])

    def test_power_before_and_after_event(self):
        event = read(HERE / "power-test.json")["steps"][0]
        for name in ("rust", "csharp"):
            with self.subTest(name=name):
                host = Host(self, name)
                host.start()
                self.assertEqual(host.topbar(), "—")
                for data, expected in [(event["data"], "72%"), ({"source": "ac", "resumes": 0}, "—")]:
                    host.send(frame("event", name=event["name"], data=data))
                    host.invalidated()
                    self.assertEqual(host.topbar(), expected)
                host.stop()


class Flow(unittest.TestCase):
    def test_selection_and_cancellation(self):
        host = Host(self, "flow")
        host.start()
        self.assertEqual(host.topbar(), "未選択")
        for n in (1, 2):
            result = host.call(frame("search", 30+n, query="メモ", limit=n, generation=n))
            self.assertEqual([r["title"] for r in result["results"]], ["公開メモ", "開発メモ"][:n])
        host.send(frame("search.activate", generation=1, id="row-1"))
        host.send(frame("search.activate", generation=2, id="row-2"))  # not returned
        host.send(frame("search.cancel", generation=2))
        host.send(frame("search.activate", generation=2, id="row-1"))
        self.assertEqual(host.topbar(), "未選択")
        host.call(frame("search", 33, query="メモ", generation=3))
        host.send(frame("search.cancel", generation=2))
        host.send(frame("search.activate", generation=3, id="row-1"))
        host.invalidated()
        self.assertEqual(host.topbar(), "公開メモ")
        host.stop()

    def test_schema_alone_permits_host_rejections(self):
        # maxLength counts code points. The host counts UTF-16 units and checks IDs.
        overlong = {"id": "item", "title": "😀" * 41}
        duplicate = {"id": "item", "title": "ok"}
        validator("search").validate({"results": [overlong]})
        validator("search").validate({"results": [duplicate, duplicate]})
        self.assertEqual(project([{"Title": overlong["title"]}]), [])

    def test_projection(self):
        rows = [None, {"Title": "A\nB"}, {"Title": "😀"*41},
                {"Title": "😀"*40, "SubTitle": "x"*161, "Action": "ignore"}]
        self.assertEqual(project(rows), [{"title": "😀"*40, "id": "row-3"}])
        plugin = Plugin([{"Title": "identical"}]*10)
        plugin.request("initialize", {"id": "a.b", "apiVersion": 0})
        result = plugin.request("search", {"query": "ID", "limit": 99, "generation": 1})["result"]
        self.assertEqual(len({r["id"] for r in result["results"]}), 8)
        validator("search").validate(result)

    def test_framing_and_utf16(self):
        init = encode(frames("valid")[0])
        source = io.BytesIO(b"\xef\xbb\xbf" + init + b"\xff\n" + b" "*65536 + init + init + init.rstrip())
        sink = io.BytesIO()
        serve(Plugin([]), source, sink)
        self.assertEqual([json.loads(line) for line in sink.getvalue().splitlines()], [frames("valid")[1]])
        host = Host(self, "flow")
        host.start()
        host.call(frame("search", 20, query="😀"*129, generation=2), -32602)
        self.assertEqual(host.call(frame("search", 21, query="😀"*128, generation=3)), {"results": []})
        host.stop()


class Widget(unittest.TestCase):
    def widget(self, fmt, script):
        return Host(self, "widget", ["node", HERE / "widget/plugin.mts", fmt, sys.executable, "-c", script])

    def test_glazewm_multi_monitor(self):
        host = Host(self, "widget")
        host.start()
        host.send(frame("widget.shown", widget="status"))
        host.invalidated()
        self.assertEqual(host.status(), "開発")
        host.send(frame("action", widget="status", id="refresh"))
        host.invalidated()
        host.stop()

    def test_script_formats_and_failures(self):
        cases = [
            ("string", "print('OK')", "OK"),
            ("json", "print('{\"text\":\"23°C\"}')", "23°C"),
            ("json", "print('{')", "形式エラー"),
            ("string", "print('😀'*65)", "形式エラー"),
            ("string", "print('a\\nb')", "形式エラー"),
            ("string", "raise SystemExit(1)", "取得失敗"),
            ("string", "import sys; sys.stdout.buffer.write(b'\\xff')", "形式エラー"),
            ("glazewm", """print('{"success":true,"data":{"workspaces":[]}}')""", "形式エラー"),
            ("glazewm", "print('{\"success\":false}')", "形式エラー"),
        ]
        for fmt, script, expected in cases:
            with self.subTest(fmt=fmt, script=script):
                host = self.widget(fmt, script)
                host.start()
                host.send(frame("widget.shown", widget="status"))
                host.invalidated()
                self.assertEqual(host.status(), expected)
                host.stop()

    def test_render_and_hide_during_work(self):
        host = self.widget("string", "import time; time.sleep(20); print('late')")
        host.start()
        host.send(frame("widget.shown", widget="status"))
        self.assertEqual(host.status(), "…")
        host.send(frame("widget.hidden", widget="status"))
        host.send(frame("action", widget="status", id="refresh"))
        self.assertEqual(host.status(), "…")
        host.stop()


if __name__ == "__main__":
    unittest.main()
