# Test CodeLite on a virtual screen

`cl-screen.sh` runs CodeLite on a screen that only exists in memory, sends keys and clicks to it, and takes
pictures. Use it on a machine without a desktop (Ubuntu 24.04). It keeps its own settings in `/tmp/cl-screen`,
so your `~/.codelite` does not change.

```bash
./scripts/screen-test/cl-screen.sh setup                  # once: packages and clangd
PATH=/usr/lib/ccache:$PATH ./build.sh                     # add --cmake after adding files
(cd .build-release && sudo make install)                  # CodeLite needs /usr/share/codelite

S=./scripts/screen-test/cl-screen.sh
$S reset                                                  # start as on a new computer
$S start /tmp/test/main.cpp
$S key ctrl+g; $S type 12; $S key Return
$S type "std::vec"; sleep 1; $S shot /tmp/popup.png 700x400+200+100
$S stop
```

- A new installation shows the "Welcome!" wizard first. `$S windows` prints its position; close it with a click.
- Wait a few seconds after `start`: clangd must read the file before it can complete.
- Look at a part of the screen (`WxH+X+Y`), not at the full picture, when you only need the popup.
- To check the result of an edit, save with `ctrl+s` and compare the file. It is quicker than a picture.
