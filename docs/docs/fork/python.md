# Python

Python works like C++ and Rust in this fork: New Project, Run, Debug, tests and Add Library.

## Set up

Use `Tools` > `Set Up Python...`, or tick **Python** in `Tools` > `Set Up This Computer...`. CodeLite downloads
into your home folder (about 80 MB, no password):

- [uv](https://docs.astral.sh/uv/): makes environments and installs libraries. A uv that you already have is used.
- [basedpyright](https://docs.basedpyright.com): completion, types, hover tips, go to definition
- [ruff](https://docs.astral.sh/ruff/): common mistakes, unused imports, quick fixes, formatting
- [debugpy](https://github.com/microsoft/debugpy): the debugger

If the computer has no Python, uv downloads one. CodeLite never installs a library for the whole system.

## New project

`New Python Project...` (start page, side bar or `File` menu) makes `main.py`, `pyproject.toml`, `.gitignore` and the
project's own environment in the folder `.venv`.

## Add a library

`Libraries` side bar > `Add Library...`, or the bar above the code after an `import` that is not found, or
++alt+enter++ on that line. The window searches the names on [pypi.org](https://pypi.org) (the list is kept on your
computer and refreshed after two weeks) and shows the description, version, licence and size before anything happens.
It knows that some names differ, for example `import cv2` needs `opencv-python`. Anyone can publish on pypi.org, so
check the name.

The library goes into the project's `.venv` and is written into `pyproject.toml` (or `requirements.txt`).

## Run, debug and test

- ++ctrl+f5++ runs and ++f5++ debugs, with the project's own Python. With `pyproject.toml` or another file in front,
  they start `main.py`.
- A run icon is next to every `def test_...`. It has **Run Test** and **Debug Test**. CodeLite uses `pytest` if the
  project has it, and offers to add it when a test needs it.
- `Run` > `Run All Tests` runs all tests of the project.

## A project from someone else

A `.venv` holds programs. For a project that you did not make here, CodeLite asks **Do you trust this project?**
before it runs the Python of that folder to complete your code. **Not Now** uses the Python of your computer.

## AI agents

With AI on, an agent can start the Python debugger inside its lock, and see the installed libraries. To add a library,
it opens the Add Python Library window and you decide.

## What you get

- Completion with help text and the name of the module, and **automatic imports**
- Errors while you type, in the text and in the [Problems tab](problems-and-language-tools.md)
- **Quick fixes** with ++ctrl+period++, for example "from pathlib import Path"
- **Format Document** with ++alt+shift+f++, and formatting on save if you want it
- Peek, call hierarchy, rename and grey unused code
- [Run and debug](run-and-debug.md) with ++ctrl+f5++ and ++f5++, also for a single file

## Settings

All are in `Settings` > `Code`.

| Setting | Default | What it does |
|---|---|---|
| Use these tools for Python | On | Off: other Python servers that CodeLite switched off come back |
| Check types | Basic | Off, Basic, Standard or Strict |
| Show code style warnings | On | The warnings of ruff |
| Python program | Empty | Empty: CodeLite finds Python and virtual environments |
| Format Python files with ruff | On | Off: ruff never formats |
| Format when a file is saved | Off | |
| Longest line | 88 | Longer lines are split when the file is formatted |

If the project has a `pyproject.toml`, `ruff.toml` or `pyrightconfig.json` file, the settings in that file count first.

## Environments

CodeLite looks for a folder named `.venv`, `venv` or `env` next to the file, then in the folders above it. Several
projects, each with its own environment, can be open at the same time.

**Limit:** if **one** CodeLite workspace has several Python projects with their own environments, they share the Python
of the active tab.
