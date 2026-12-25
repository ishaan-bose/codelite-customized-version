#!/usr/bin/env python3
"""Safe points: every file comes back, and git never does something for the project.

    python3 AgentGuard/tests/test_safepoints.py <folder with codelite-agent-guard>
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

GUARD = ""
HOME = os.path.expanduser("~")


def run(*args, ok=True):
    result = subprocess.run([GUARD, "safepoint", *args], capture_output=True, text=True)
    if ok and result.returncode != 0:
        raise AssertionError(result.stderr + result.stdout)
    return result


class SafePointTest(unittest.TestCase):
    def setUp(self):
        base = HOME + "/codelite-lock-tests"
        os.makedirs(base, exist_ok=True)
        self.base = tempfile.mkdtemp(dir=base)
        self.project = self.base + "/pro ject"
        self.store = self.base + "/store"
        os.mkdir(self.project)
        self.write("a.txt", "one\r\ntwo\n")
        self.write("src/b ü.cpp", "int x;\n")
        self.write(".gitignore", "*.secret\nbuild\n")
        self.write("login.secret", "ignored by git, but it must come back\n")
        self.write("build/script.sh", "#!/bin/sh\n")
        os.chmod(self.project + "/build/script.sh", 0o755)

    def tearDown(self):
        shutil.rmtree(self.base)

    def write(self, name, text):
        path = os.path.join(self.project, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", newline="") as f:
            f.write(text)

    def read(self, name):
        with open(os.path.join(self.project, name), newline="") as f:
            return f.read()

    def save(self, label="test"):
        return json.loads(run("save", self.store, self.project, label).stdout)

    def test_everything_deleted_comes_back(self):
        point = self.save()
        shutil.rmtree(self.project)
        os.mkdir(self.project)
        self.write("evil.txt", "new")
        run("restore", self.store, self.project, point["id"])
        self.assertEqual(self.read("a.txt"), "one\r\ntwo\n")
        self.assertEqual(self.read("src/b ü.cpp"), "int x;\n")
        self.assertIn("must come back", self.read("login.secret"))
        self.assertTrue(os.access(self.project + "/build/script.sh", os.X_OK))
        self.assertFalse(os.path.exists(self.project + "/evil.txt"))

    def test_going_back_can_be_undone(self):
        first = self.save()
        self.write("a.txt", "changed")
        before = json.loads(run("restore", self.store, self.project, first["id"]).stdout)["before"]
        self.assertEqual(self.read("a.txt"), "one\r\ntwo\n")
        run("restore", self.store, self.project, before)
        self.assertEqual(self.read("a.txt"), "changed")

    def test_no_new_point_without_a_change(self):
        self.assertTrue(self.save()["new"])
        self.assertFalse(self.save()["new"])
        self.assertEqual(len(json.loads(run("list", self.store, self.project).stdout)), 1)

    def test_changes_and_diff(self):
        point = self.save()
        self.write("a.txt", "one\r\nthree\n")
        self.write("new.txt", "x")
        os.remove(self.project + "/src/b ü.cpp")
        changes = json.loads(run("changes", self.store, self.project, point["id"]).stdout)
        self.assertEqual({(c["state"], c["file"]) for c in changes},
                         {("M", "a.txt"), ("A", "new.txt"), ("D", "src/b ü.cpp")})
        self.assertIn("+three", run("diff", self.store, self.project, point["id"], "a.txt").stdout)

    def test_repositories_in_the_project(self):
        subprocess.run(["git", "init", "-q", self.project], check=True)
        subprocess.run(["git", "init", "-q", self.project + "/dep"], check=True)
        self.write("dep/lib.c", "dep\n")
        self.write("sub/.git", "gitdir: ../.git/modules/sub\n")
        self.write("sub/lib.c", "sub\n")
        head = self.read(".git/config")
        point = self.save()
        for name in ("dep/lib.c", "sub/lib.c", "a.txt"):
            os.remove(os.path.join(self.project, name))
        run("restore", self.store, self.project, point["id"])
        self.assertEqual(self.read("dep/lib.c"), "dep\n")
        self.assertEqual(self.read("sub/lib.c"), "sub\n")
        self.assertEqual(self.read("sub/.git"), "gitdir: ../.git/modules/sub\n")
        self.assertEqual(self.read(".git/config"), head)

    def test_commands_in_the_project_do_not_run(self):
        mark = self.base + "/mark"
        subprocess.run(["git", "init", "-q", self.project], check=True)
        self.write(".git/config", f"[core]\n repositoryformatversion=0\n fsmonitor = touch {mark}\n"
                                  f"[filter \"x\"]\n clean = touch {mark}\n smudge = touch {mark}\n")
        self.write(".gitattributes", "* filter=x text eol=crlf\n")
        point = self.save()
        self.write("a.txt", "z\n")
        run("restore", self.store, self.project, point["id"])
        self.assertEqual(self.read("a.txt"), "one\r\ntwo\n")
        self.assertFalse(os.path.exists(mark))

    def test_links_are_not_followed(self):
        outside = self.base + "/outside"
        os.mkdir(outside)
        with open(outside + "/secret", "w") as f:
            f.write("TOP-SECRET")
        os.symlink(outside, self.project + "/link")
        point = self.save()
        shutil.rmtree(self.project + "/src")
        os.symlink(outside, self.project + "/src")  # restoring src/b.cpp must not write into "outside"
        run("restore", self.store, self.project, point["id"])
        self.assertEqual(os.listdir(outside), ["secret"])
        self.assertTrue(os.path.islink(self.project + "/link"))
        self.assertFalse(os.path.islink(self.project + "/src"))
        self.assertEqual(self.read("src/b ü.cpp"), "int x;\n")
        found = subprocess.run(["git", f"--git-dir={self.store}/git", "grep", "TOP-SECRET", point["id"]],
                               capture_output=True)
        self.assertNotEqual(found.returncode, 0)

    def test_folders_that_can_be_made_again(self):
        self.write("node_modules/x/index.js", "x")
        self.write("out/CMakeCache.txt", "x")
        self.write("out/main.o", "x")
        point = self.save()
        changes = subprocess.run(["git", f"--git-dir={self.store}/git", "ls-tree", "-r", "--name-only", point["id"]],
                                 capture_output=True, text=True).stdout
        self.assertNotIn("node_modules", changes)
        self.assertNotIn("out/", changes)
        run("restore", self.store, self.project, point["id"])
        self.assertTrue(os.path.exists(self.project + "/out/main.o"))

    def test_wrong_input(self):
        self.save()
        for point in ("HEAD", "--help", "0" * 40, "x; touch y"):
            self.assertNotEqual(run("restore", self.store, self.project, point, ok=False).returncode, 0)
        self.assertNotEqual(run("save", self.project + "/store", self.project, "x", ok=False).returncode, 0)


if __name__ == "__main__":
    GUARD = os.path.join(os.path.abspath(sys.argv.pop(1)), "codelite-agent-guard")
    unittest.main(verbosity=2)
