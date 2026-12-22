# Code completion for Python
---

CodeLite uses two tools for Python:

- [basedpyright][1]: completion, automatic imports, type checks, hover tips and "go to definition"
- [ruff][2]: common mistakes, unused imports, quick fixes and formatting

## Set up

Open a Python file and click **Set up Python** in the bar below the editor, or open `Preferences` > `Python` and
click **Install...**. CodeLite downloads the tools (about 100 MB) into its own user folder. You need Python 3 and an
internet connection. You do not need `sudo`, `pip` or any configuration file, and your own Python packages are not changed.

Use the same button later to update the tools.

## Settings

All the settings are in `Preferences` > `Python`: type checks, common mistakes, formatting, format on save, line length
and the Python program to use.

If your project has a `pyproject.toml`, `ruff.toml` or `pyrightconfig.json` file, the settings in that file are used first.

## Virtual environments

CodeLite looks for a folder named `.venv`, `venv` or `env` next to your file, and then in the folders above it. The
packages in it are used for completion and by **Run**. To use another one, set the Python program in `Preferences` > `Python`.

[1]: https://docs.basedpyright.com
[2]: https://docs.astral.sh/ruff/
