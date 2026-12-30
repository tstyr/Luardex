"""Check the published SDK schemas and the JSON shipped with samples and templates."""
import json
import unittest
from pathlib import Path

from jsonschema import Draft202012Validator
from referencing import Registry, Resource


ROOT = Path(__file__).resolve().parents[2]
SCHEMAS = ROOT / "sdk/schemas"


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


class SdkSchemaTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.schemas = {path.name: read_json(path) for path in sorted(SCHEMAS.glob("*.schema.json"))}
        # Resolve the relative references in the SDK with local files. Registry defaults to no retrieval.
        cls.registry = Registry().with_resources(
            (name, Resource.from_contents(schema)) for name, schema in cls.schemas.items()
        )
        cls.script_validator = cls.validator_for("script.schema.json")

    @classmethod
    def validator_for(cls, name):
        return Draft202012Validator(cls.schemas[name], registry=cls.registry)

    def test_schemas(self):
        for name, schema in self.schemas.items():
            with self.subTest(schema=name):
                Draft202012Validator.check_schema(schema)

    def check_fixtures(self, filename, validator):
        for folder in ("samples/plugins", "sdk/templates"):
            paths = sorted((ROOT / folder).glob(f"*/{filename}"))
            self.assertTrue(paths, f"No {filename} files in {folder}")
            for path in paths:
                with self.subTest(path=path.relative_to(ROOT)):
                    validator.validate(read_json(path))

    def test_manifests(self):
        self.check_fixtures("plugin.json", self.validator_for("manifest.schema.json"))

    def test_manifest_cases(self):
        # The same file is read by the parser of the application in tests/PluginAuthoringScenario.cpp.
        validator = self.validator_for("manifest.schema.json")
        document = read_json(ROOT / "tests/plugins/fixtures/manifest-cases.json")
        names = [case["name"] for case in document["cases"]]
        self.assertEqual(len(names), len(set(names)))
        for case in document["cases"]:
            with self.subTest(case=case["name"]):
                self.assertEqual(case["schema"], validator.is_valid({**document["base"], **case["with"]}))
                # A manifest that the host takes must not look wrong in an editor. The other way round needs a reason.
                self.assertEqual(case["schema"] != case["host"], "why" in case)
                self.assertFalse(case["host"] and not case["schema"])

    def test_script_fixtures(self):
        self.check_fixtures("test.json", self.script_validator)

    def check_step(self, expected, **step):
        with self.subTest(step=step):
            self.assertEqual(expected, self.script_validator.is_valid({"steps": [step]}))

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
