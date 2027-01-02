import importlib.util
import json
import os
import shutil
import subprocess
import tempfile
import textwrap
import unittest
from pathlib import Path
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location(
    "workflow_decision", ROOT / "tools" / "repo" / "workflow_decision.py"
)
decision = importlib.util.module_from_spec(spec)
spec.loader.exec_module(decision)


class WorkflowDecisionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.repo = Path(self.temp.name)
        self.git("init", "-q")
        self.git("config", "user.name", "Test")
        self.git("config", "user.email", "test@example.invalid")
        self.write("README.md", "first")
        self.base = self.commit("initial")
        self.installer = self.asset(decision.INSTALLER, 11)
        self.source = self.asset(decision.SOURCE, 12)
        self.record = {
            "schema": 1, "version": "1.2.3", "commit": self.base,
            "installer": self.identity(self.installer),
            "source": self.identity(self.source),
        }

    def git(self, *args):
        return subprocess.run(
            ["git", "-C", str(self.repo), *args], check=True,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        ).stdout.decode().strip()

    def write(self, name, content):
        path = self.repo / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")

    def commit(self, name):
        self.git("add", "-A")
        self.git("commit", "-qm", name)
        return self.git("rev-parse", "HEAD")

    def asset(self, name, asset_id):
        return {"name": name, "id": asset_id, "size": 42,
                "digest": "sha256:" + "a" * 64, "state": "uploaded"}

    def identity(self, asset):
        return {"name": asset["name"], "assetId": asset["id"],
                "size": asset["size"], "digest": asset["digest"]}

    def release(self):
        return {"id": 1, "tag_name": "dev", "draft": False, "prerelease": True,
                "target_commitish": self.base,
                "assets": [self.installer, self.source],
                "body": "<!-- solstice-dev-record\n" + json.dumps(self.record) + "\n-->"}

    def run_dev(self, head, release=None, assets=None, tag=None):
        release = self.release() if release is None else release
        assets = [self.installer, self.source] if assets is None else assets
        def remote(repo, ref):
            return head if ref == "refs/heads/main" else (tag or self.base)
        def github(path):
            return release if path == "releases/tags/dev" else assets
        with patch.object(decision, "remote_ref", side_effect=remote), \
                patch.object(decision, "github", side_effect=github):
            return decision.decide_dev(self.repo, "push", head)

    def test_pr_docs_site_and_mixed_changes(self):
        self.write("README.md", "docs")
        docs = self.commit("docs")
        self.assertTrue(decision.docs_only(self.repo, self.base, docs))
        self.write("docs/site/guide/get-started.md", "site")
        site = self.commit("site")
        self.assertTrue(decision.docs_only(self.repo, self.base, site))
        self.write("src/example.cpp", "code")
        mixed = self.commit("code")
        self.assertFalse(decision.docs_only(self.repo, self.base, mixed))
        self.assertFalse(decision.docs_only(self.repo, mixed, mixed))

    def test_new_site_page_is_safe_but_site_config_and_other_docs_are_not(self):
        self.write("docs/site/guide/new-topic.md", "page")
        page = self.commit("new page")
        self.assertTrue(decision.docs_only(self.repo, self.base, page))
        self.write("docs/site/.vitepress/config.js", "config")
        config = self.commit("config")
        self.assertFalse(decision.docs_only(self.repo, page, config))
        self.write("docs/ARCHITECTURE.md", "architecture")
        shared = self.commit("shared docs")
        self.assertFalse(decision.docs_only(self.repo, config, shared))

    def test_spec_prose_skips_but_structured_and_mixed_changes_build(self):
        self.write("docs/specs/example.md", "prose")
        prose = self.commit("spec prose")
        self.assertTrue(decision.docs_only(self.repo, self.base, prose))
        self.assertEqual(self.run_dev(prose), "skip")
        self.write("docs/specs/fixture.json", "{}")
        structured = self.commit("structured")
        self.assertFalse(decision.docs_only(self.repo, prose, structured))
        self.assertEqual(self.run_dev(structured), "build")
        self.write("docs/specs/example.md", "new prose")
        self.write("src/example.cpp", "code")
        mixed = self.commit("mixed")
        self.assertFalse(decision.docs_only(self.repo, structured, mixed))
        self.assertEqual(self.run_dev(mixed), "build")
        self.write("docs/specs/.private.md", "hidden")
        hidden = self.commit("hidden")
        self.assertFalse(decision.docs_only(self.repo, mixed, hidden))

    def test_rename_from_site_to_code_requires_build(self):
        self.write("docs/site/new.md", "content")
        before = self.commit("page")
        self.git("mv", "docs/site/new.md", "code.md")
        after = self.commit("move out")
        self.assertFalse(decision.docs_only(self.repo, before, after))

    def test_unshipped_code_then_docs_requires_build(self):
        self.write("src/example.cpp", "code")
        self.commit("failed code build")
        self.write("README.md", "docs")
        docs = self.commit("docs after code")
        self.assertEqual(self.run_dev(docs), "build")

    def test_consistent_release_allows_docs_only(self):
        self.write("docs/site/index.md", "site")
        head = self.commit("site")
        self.assertEqual(self.run_dev(head), "skip")

    def test_incomplete_release_cannot_skip(self):
        self.write("README.md", "docs")
        head = self.commit("docs")
        cases = []
        release = self.release()
        release["body"] = "Dev publication is incomplete"
        cases.append((release, [self.installer, self.source], None))
        cases.append((self.release(), [self.installer], None))
        cases.append((self.release(), [self.installer, self.source, self.source], None))
        cases.append((self.release(), [dict(self.installer, digest="sha256:" + "b" * 64), self.source], None))
        cases.append((self.release(), [self.installer, self.source,
                                      self.asset("Solstice-dev-transaction-old.json", 13)], None))
        cases.append((self.release(), [self.installer, self.source], "b" * 40))
        missing_from_updater = self.release()
        missing_from_updater["assets"] = [self.source]
        cases.append((missing_from_updater, [self.installer, self.source], None))
        for release, assets, tag in cases:
            with self.subTest(release=release, assets=assets, tag=tag):
                with self.assertRaises(ValueError):
                    self.run_dev(head, release, assets, tag)
        del self.record["source"]
        with self.assertRaises(ValueError):
            self.run_dev(head)

    def test_stale_event_and_manual_dispatch(self):
        self.write("README.md", "docs")
        head = self.commit("docs")
        with patch.object(decision, "remote_ref", return_value=head), \
                patch.object(decision, "github", side_effect=AssertionError("unexpected release read")):
            self.assertEqual(decision.decide_dev(self.repo, "push", self.base), "stale")
            self.assertEqual(decision.decide_dev(self.repo, "workflow_dispatch", self.base), "build")

    def test_unknown_history_falls_back_to_build(self):
        self.write("README.md", "docs")
        head = self.commit("docs")
        output = self.repo / "output"
        with patch.dict(os.environ, {"GITHUB_OUTPUT": str(output), "GITHUB_EVENT_NAME": "push",
                                     "GITHUB_SHA": head}), \
                patch.object(decision, "remote_ref", return_value="f" * 40), \
                patch.object(decision.sys, "argv", ["decision", "dev", str(self.repo)]):
            decision.main()
        self.assertEqual(output.read_text().strip(), "decision=build")

    def test_workflow_wiring_and_stable_triggers(self):
        pr = (ROOT / ".github/workflows/build-and-test.yml").read_text()
        dev = (ROOT / ".github/workflows/dev-release.yml").read_text()
        stable = (ROOT / ".github/workflows/release.yml").read_text()
        self.assertIn("  pull_request:", pr)
        self.assertNotIn("  push:", pr)
        self.assertIn("success:skip:skipped|success:build:success)", pr)
        self.assertIn("needs: [decide, windows-x64]", pr)
        self.assertIn("needs: decide", dev)
        self.assertIn("ref: ${{ github.sha }}", dev)
        self.assertIn("cancel-in-progress: false", dev)
        self.assertIn("github.event_name == 'push'", dev)
        self.assertIn('- "v*"', stable)
        self.assertIn('- "release-test-*"', stable)
        self.assertIn("workflow_dispatch:", stable)

    @unittest.skipUnless(shutil.which("bash"), "Git Bash is required to exercise the gate")
    def test_pr_gate_result(self):
        workflow = (ROOT / ".github/workflows/build-and-test.yml").read_text()
        block = workflow.rsplit("        run: |\n", 1)[1]
        script = textwrap.dedent(block)
        for decide_result, choice, build_result, expected in [
            ("success", "skip", "skipped", 0),
            ("success", "build", "success", 0),
            ("success", "build", "failure", 1),
            ("success", "build", "cancelled", 1),
            ("failure", "skip", "skipped", 1),
            ("success", "skip", "failure", 1),
        ]:
            env = dict(os.environ, DECIDE_RESULT=decide_result, DECISION=choice,
                       BUILD_RESULT=build_result)
            result = subprocess.run(["bash", "-c", script], env=env, capture_output=True)
            self.assertEqual(result.returncode, expected, (decide_result, choice, build_result))


if __name__ == "__main__":
    unittest.main()
