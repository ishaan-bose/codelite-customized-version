# Rust projects
A folder with `Cargo.toml` is a Rust project. CodeLite knows how to build, test and run it, no command is needed.
- Build: `codelite-tools build`, or `build clean`. Likely mistakes: `codelite-tools build clippy`. Debug or Release: `codelite-tools build-type`.
- Start: `codelite-tools run`. Tests: `codelite-tools build tests`. Both only if the user allowed you to run the project.
- `codelite-tools status` shows the targets (programs, libraries, examples, tests) of all packages.
- You can edit `Cargo.toml`, but not the libraries in it: `codelite-tools add-library "<name>" "<reason>"` opens Build > Add Library for the user, with the library from crates.io selected. Use the exact name. The user chooses the version and the features, and only the user can download it. Say in the chat which features you need, for example `derive` for `serde`. The window then writes `Cargo.toml` and `Cargo.lock`.
- `codelite-tools libraries installed` shows the names and versions that are on this computer. They are read-only for you, and shared by all projects of the user. Their source code is in the folder `registry/src` of Cargo, so you can read how to use them.
- In your own shell, `cargo` works without internet (`cargo check --offline`). A message like "attempting to make an HTTP request" or "Read-only file system" means that a library is not downloaded: ask the user to choose Build. CodeLite then shows what it would download.
