#!/usr/bin/env bash
# -----------------------------------------------------------------------------
# go.sh — the one-liner Grid Theory dev loop.
#
#     ./go.sh              Debug build, install, auval, tee log
#     ./go.sh --release    Release build (still ad-hoc signed locally)
#     ./go.sh --logic      Same as default, then open/reactivate Logic Pro
#     ./go.sh --release --logic
#
# All the heavy lifting lives in tools/clean-build.sh — this wrapper just
# forwards args, then optionally bounces Logic so it re-scans and picks up
# the fresh bundle.
# -----------------------------------------------------------------------------
set -uo pipefail

REPO_ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$REPO_ROOT"

OPEN_LOGIC=0
PASSTHRU_ARGS=()
for arg in "$@"; do
    case "$arg" in
        --logic) OPEN_LOGIC=1 ;;
        *)       PASSTHRU_ARGS+=("$arg") ;;
    esac
done

bash "$REPO_ROOT/tools/clean-build.sh" ${PASSTHRU_ARGS[@]+"${PASSTHRU_ARGS[@]}"}
rc=$?

if [[ $rc -ne 0 ]]; then
    echo "[go.sh] tools/clean-build.sh exited non-zero ($rc) — see _local/build.log"
    exit $rc
fi

if [[ $OPEN_LOGIC -eq 1 ]]; then
    echo ""
    echo "[go.sh] Bouncing Logic Pro so it re-scans AUs..."
    osascript -e 'tell application "Logic Pro" to quit' 2>/dev/null || true
    sleep 1
    open -a "Logic Pro"
    echo "[go.sh] Logic Pro opened."
fi

echo ""
echo "[go.sh] Done. Log: _local/build.log"
