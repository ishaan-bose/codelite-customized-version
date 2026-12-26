# Packages
Rust libraries: `codelite-tools add-library "<name>" "<reason>"`, see `codelite-tools help rust`. Python or Node packages for the project: `codelite-tools download` (the user is asked). Put Python packages in a folder of the project: `python3 -m venv .venv && .venv/bin/pip install <names>`.
System packages (apt) need the password of the user. Give the user the exact command for their own terminal, for example `sudo apt install libcurl4-openssl-dev`, and say what it is for. Never ask for the password.
