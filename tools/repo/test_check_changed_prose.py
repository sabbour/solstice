#!/usr/bin/env python3
"""Test changed-prose revision and line selection."""

import contextlib
import io
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import check_changed_prose


ROOT = Path(__file__).resolve().parents[2]


class CheckChangedProseTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(
            prefix=".prose-test-", dir=ROOT
        )
        self.repo = Path(self.temporary.name)
        self.git("init", "--initial-branch=main")
        self.git("config", "user.email", "test@example.com")
        self.git("config", "user.name", "Test")

    def tearDown(self):
        self.temporary.cleanup()

    def git(self, *arguments):
        result = subprocess.run(
            ["git", *arguments],
            cwd=self.repo,
            check=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        return result.stdout.decode("utf-8").strip()

    def commit(self, message):
        self.git("add", ".")
        self.git("commit", "-m", message)
        return self.git("rev-parse", "HEAD")

    def test_head_content_matches_diff_line_numbers(self):
        path = self.repo / "README.md"
        path.write_text(
            "".join(f"Base line {number}\n" for number in range(1, 21)),
            encoding="utf-8",
        )
        base = self.commit("Add base file")

        self.git("checkout", "-b", "feature")
        with path.open("a", encoding="utf-8") as output:
            output.write("This change may improve the editor.\n")
        feature = self.commit("Add feature prose")

        self.git("checkout", "main")
        original = path.read_text(encoding="utf-8")
        prefix = "".join(
            f"Main line {number}\n" for number in range(1, 11)
        )
        path.write_text(prefix + original, encoding="utf-8")
        self.commit("Advance main")

        with patch.object(check_changed_prose, "ROOT", self.repo):
            paths = check_changed_prose.changed_paths(base, feature)
            lines = check_changed_prose.added_lines(paths[0], base, feature)
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                hits = check_changed_prose.scan(paths[0], lines, feature)

        self.assertEqual(hits, 1)
        self.assertIn("README.md:21", output.getvalue())
        self.assertIn('"may"', output.getvalue())

    def test_worktree_uses_merge_base(self):
        (self.repo / "README.md").write_text("Base\n", encoding="utf-8")
        base = self.commit("Add base file")
        with (self.repo / "README.md").open("a", encoding="utf-8") as output:
            output.write("Main changed\n")
        self.commit("Advance main")
        self.git("checkout", "-b", "feature", base)

        with patch.object(check_changed_prose, "ROOT", self.repo):
            merge_base = check_changed_prose.comparison_base("main", None)

        self.assertEqual(merge_base, base)


if __name__ == "__main__":
    unittest.main()
