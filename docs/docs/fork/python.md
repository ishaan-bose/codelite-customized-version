# Python

Base CodeLite needs a language server that you install and configure yourself. This fork does it with one button.

## Set up

Open a Python file and click **Set up Python** in the message, or use `Settings` > `Code` > `Python tools` >
**Install...**. CodeLite downloads two free tools (about 100 MB) into its own folder, `~/.codelite/python-tools`:

- [basedpyright](https://docs.basedpyright.com): completion, types, hover tips, go to definition
- [ruff](https://docs.astral.sh/ruff/): common mistakes, unused imports, quick fixes, formatting

You need Python 3 and an internet connection. You do not need `sudo` or `pip`, and your own Python packages are not changed.
Use the same button later (**Update...**) to get new versions.

## What you get

- Completion with help text and the name of the module, and **automatic imports**
- Errors while you type, in the text and in the [Problems tab](problems-and-language-tools.md)
- **Quick fixes** with ++ctrl+period++, for example "from pathlib import Path"
- **Format Document** with ++alt+shift+f++, and formatting on save if you want it
- Peek, call hierarchy, rename and grey unused code
- [Run and debug](run-and-debug.md) with ++ctrl+f5++ and ++f5++, without a project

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

## Virtual environments

CodeLite looks for a folder named `.venv`, `venv` or `env` next to the file, then in the folders above it. Its packages are
used for completion, Run and Debug. Several projects, each with its own environment, can be open at the same time.

**Limits**

- After `pip install`, a new package can keep its error mark until CodeLite is started again.
- Debug uses the `debugpy` of the system, so the virtual environment needs the same Python version.
- If **one** CodeLite workspace has several Python projects with their own environments, they share the Python of the
  active tab.
