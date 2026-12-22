#!/bin/bash
# Run CodeLite on a virtual screen and drive it from a shell (Ubuntu). See README.md in this folder.
# The settings of the test are in $CL_TEST_HOME, so your own ~/.codelite is not touched.
export DISPLAY=${CL_TEST_DISPLAY:-:77}
export LC_ALL=C.UTF-8
CL_TEST_HOME=${CL_TEST_HOME:-/tmp/cl-screen}
STATE_DIR=${CL_TEST_HOME}/state

function usage() {
  cat <<EOF
Usage: $(basename $0) <command> [args]
  setup              Install the packages for the build and for the screen (needs sudo)
  start [file...]    Start the screen, the window manager and CodeLite
  stop               Close CodeLite (only the one that this script started)
  stop-all           Close CodeLite and the screen
  reset              Delete the test settings (CodeLite starts as on a new computer)
  key <keys...>      Press keys, for example: key ctrl+space Down Tab
  type <text>        Type text
  shot <file> [WxH+X+Y]   Take a picture of the screen, or of a part of it
  windows            List the windows and their positions
  click <x> <y> [button]  Click on the screen
  focus              Give the focus to the main window
EOF
}

function is_running() { [ -f "${STATE_DIR}/$1.pid" ] && kill -0 "$(cat "${STATE_DIR}/$1.pid")" 2>/dev/null; }

function stop_one() {
  if is_running "$1"; then
    # setsid made it the leader of its own group: this also stops its child processes
    kill -- "-$(cat "${STATE_DIR}/$1.pid")"
    for _ in $(seq 20); do
      is_running "$1" || break
      sleep 0.2
    done
    is_running "$1" && kill -9 -- "-$(cat "${STATE_DIR}/$1.pid")"
  fi
  rm -f "${STATE_DIR}/$1.pid"
}

function start_one() {
  local name=$1
  shift
  setsid "$@" >"${STATE_DIR}/${name}.log" 2>&1 &
  echo $! >"${STATE_DIR}/${name}.pid"
}

CMD=$1
shift
case "${CMD}" in
setup)
  sudo apt-get update
  sudo DEBIAN_FRONTEND=noninteractive apt-get install -y libgtk-3-dev libssh-dev libsqlite3-dev libhunspell-dev \
    libmysqlclient-dev libpq-dev libedit-dev flex bison gdb lldb clang-format ccache pkg-config \
    xvfb xdotool wmctrl openbox xterm gnome-terminal imagemagick x11-utils xclip dbus-x11 fonts-dejavu fonts-noto-color-emoji adwaita-icon-theme
  pip install --break-system-packages clangd==21.1.8
  # gnome-terminal is a Python script here. It fails when the default python3 has no "gi" module
  if ! python3 -c 'import gi' 2>/dev/null && [ -x /usr/bin/python3.12 ]; then
    printf '#!/bin/sh\nexec /usr/bin/python3.12 /usr/bin/gnome-terminal "$@"\n' |
      sudo tee /usr/local/bin/gnome-terminal >/dev/null
    sudo chmod +x /usr/local/bin/gnome-terminal
  fi
  ;;
start)
  mkdir -p "${STATE_DIR}" "${CL_TEST_HOME}/home"
  if ! is_running xvfb; then
    start_one xvfb Xvfb ${DISPLAY} -screen 0 1600x1000x24
    sleep 1
    start_one wm openbox
  fi
  stop_one codelite
  HOME=${CL_TEST_HOME}/home XDG_CONFIG_HOME= start_one codelite dbus-run-session -- codelite "$@"
  for _ in $(seq 60); do
    xdotool search --onlyvisible --class codelite >/dev/null 2>&1 && break
    sleep 0.5
  done
  ;;
stop) stop_one codelite ;;
stop-all)
  stop_one codelite
  stop_one wm
  stop_one xvfb
  ;;
reset)
  is_running codelite && stop_one codelite
  # .cache/doc is a mount of the desktop portal and cannot be deleted
  rm -rf "${CL_TEST_HOME}/home" 2>/dev/null || true
  ;;
key) xdotool key --clearmodifiers --delay ${CL_KEY_DELAY:-50} "$@" ;;
type) xdotool type --delay 60 -- "$1" ;;
shot) import -window root ${2:+-crop $2 +repage} "$1" ;;
windows)
  for id in $(xdotool search --onlyvisible --name '.+' 2>/dev/null); do
    echo "${id} $(xdotool getwindowgeometry ${id} | tr -s ' \n' ' ') '$(xdotool getwindowname ${id})'"
  done
  ;;
click) xdotool mousemove "$1" "$2" click "${3:-1}" ;;
focus) xdotool search --onlyvisible --name CodeLite windowactivate 2>/dev/null ;;
*)
  usage
  exit 1
  ;;
esac
