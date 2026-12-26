"""Check the SDK script schema with python3 tests/portable/test_plugin_script_schema.py (requires jsonschema)."""
import json
import unittest
from pathlib import Path

from jsonschema import Draft202012Validator


ROOT = Path(__file__).resolve().parents[2]
SCHEMA = ROOT / "sdk/schemas/script.schema.json"


class PluginScriptSchemaTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
        Draft202012Validator.check_schema(schema)
        cls.validator = Draft202012Validator(schema)

    def check_step(self, expected, **step):
        with self.subTest(step=step):
            self.assertEqual(expected, self.validator.is_valid({"steps": [step]}))

    def test_samples_and_templates(self):
        fixtures = []
        for directory in ("samples/plugins", "sdk/templates"):
            fixtures.extend(sorted((ROOT / directory).glob("*/test.json")))
        self.assertTrue(fixtures)
        for path in fixtures:
            with self.subTest(path=path.relative_to(ROOT)):
                self.validator.validate(json.loads(path.read_text(encoding="utf-8-sig")))

    def test_search(self):
        self.check_step(False, do="search")
        for length in (0, 1, 256, 257):
            self.check_step(1 <= length <= 256, do="search", query="a" * length)

    def test_step_shape(self):
        for action in ("press", "panel", "close-panel", "widget", "hide-widget", "activate", "quick-action"):
            self.check_step(False, do=action)
            self.check_step(True, do=action, id="sample")
        self.check_step(False, do="settings")
        self.check_step(True, do="settings", values={})
        self.check_step(False, do="event", name="")
        self.check_step(True, do="event", name="theme.changed")
        self.check_step(False, do="topbar", id="sample")

    def test_use(self):
        self.check_step(False, do="use", id="sample")
        self.check_step(False, do="use", id="sample", widget="w", panel="p")
        self.check_step(False, do="use", id="sample", panel="p", committed=True)
        self.check_step(False, do="use", id="sample", panel="p", text="", value=True)
        self.check_step(False, do="use", id="sample", panel="p", item="a", value=True)
        self.check_step(True, do="use", id="sample", panel="p", text="", committed=True)
        self.check_step(True, do="use", id="sample", widget="w")

    def test_wait_and_redraw(self):
        self.check_step(False, do="wait")
        self.check_step(False, do="wait", redraw=False)
        self.check_step(False, do="wait", redraw=True, ms=5)
        self.check_step(True, do="wait", redraw=False, ms=5)
        self.check_step(True, do="wait", redraw=True, within=5)
        self.check_step(False, do="press", id="sample", within=5)
        self.check_step(True, do="press", id="sample", redraw=True, within=5)


if __name__ == "__main__":
    unittest.main()
