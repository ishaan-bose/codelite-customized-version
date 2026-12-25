#!/bin/bash
# Installs what CodeLite needs to run AI agents safely. Only needed when you want to use AI agents.
#
#   scripts/install-agent-tools.sh
#
# It does three things (it asks for your password through sudo):
#   1. Installs these Ubuntu/Debian packages: bubblewrap, socat, git, libsecret-tools, golang-go
#   2. Builds Smokescreen, the gate that decides which internet addresses an agent can reach, in the fixed version of
#      AgentGuard/gate/go.sum, and installs it as /usr/local/bin/codelite-agent-gate
#   3. Only when Ubuntu forbids bubblewrap: adds a small AppArmor file that allows it
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SUDO="sudo"
[ "$(id -u)" = 0 ] && SUDO=""

echo "== 1/3 Packages"
missing=()
for package in bubblewrap socat git libsecret-tools golang-go; do
    dpkg -s "$package" >/dev/null 2>&1 || missing+=("$package")
done
if command -v go >/dev/null 2>&1; then
    # Any Go from 1.21 on works: it loads the version that the gate needs by itself
    keep=()
    for package in "${missing[@]}"; do [ "$package" = golang-go ] || keep+=("$package"); done
    missing=("${keep[@]}")
fi
if [ "${#missing[@]}" -gt 0 ]; then
    $SUDO apt-get update
    $SUDO apt-get install -y "${missing[@]}"
fi

echo "== 2/3 Internet gate"
work="$(mktemp -d)"
trap 'chmod -R u+w "$work"; rm -rf "$work"' EXIT
cp "$ROOT/AgentGuard/gate/go.mod" "$ROOT/AgentGuard/gate/go.sum" "$work/"
# go.sum holds the fingerprints: a changed download is refused
(cd "$work" && GOTOOLCHAIN=auto GOFLAGS=-mod=readonly CGO_ENABLED=0 \
    go build -trimpath -ldflags="-s -w" -o codelite-agent-gate github.com/stripe/smokescreen)
$SUDO install -m 755 "$work/codelite-agent-gate" /usr/local/bin/codelite-agent-gate

echo "== 3/3 Permission for bubblewrap"
try_lock() { bwrap --unshare-all --ro-bind / / --proc /proc -- /bin/true 2>/dev/null; }
if [ "$(id -u)" != 0 ] && ! try_lock; then
    if [ ! -d /etc/apparmor.d ]; then
        echo "bubblewrap is not allowed on this system, and this script does not know why."
        exit 1
    fi
    $SUDO tee /etc/apparmor.d/codelite-bwrap >/dev/null <<'PROFILE'
# Added by scripts/install-agent-tools.sh of CodeLite: lets bubblewrap make its lock.
# To undo it: sudo rm /etc/apparmor.d/codelite-bwrap && sudo systemctl reload apparmor
abi <abi/4.0>,
include <tunables/global>

profile codelite-bwrap /usr/bin/bwrap flags=(unconfined) {
  userns,
}
PROFILE
    $SUDO apparmor_parser -r /etc/apparmor.d/codelite-bwrap
    if ! try_lock; then
        echo "bubblewrap is still not allowed. AI agents can not be started in CodeLite."
        exit 1
    fi
fi

echo "Done. AI agents can now be started in CodeLite."
