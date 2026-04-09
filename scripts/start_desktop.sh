#!/usr/bin/env bash
# ============================================================================
# start_desktop.sh — Launch Richard GUI desktop session.
#
# Usage:
#   From a Linux virtual console (tty1, tty2, etc.):
#     ./scripts/start_desktop.sh
#
#   The desktop will take over the current TTY.  Press Ctrl+Alt+Backspace
#   to exit.  If the desktop crashes, the script restores the terminal.
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${RGUI_BUILD_DIR:-${REPO_DIR}/build}"
DESKTOP_BIN="${RGUI_DESKTOP_BIN:-${BUILD_DIR}/rgui_demo_desktop}"
LOG_FILE="${RGUI_DESKTOP_LOG:-${BUILD_DIR}/rgui_desktop.log}"

if [[ ! -x "${DESKTOP_BIN}" ]]; then
  echo "Desktop binary not found: ${DESKTOP_BIN}" >&2
  echo "Build first: cmake -S . -B build && cmake --build build -j" >&2
  exit 1
fi

export RGUI_SESSION_BIN_DIR="${RGUI_SESSION_BIN_DIR:-${BUILD_DIR}}"

# Restore terminal state on exit — covers both normal shutdown and crashes.
restore_terminal() {
  # Restore keyboard mode to unicode (undo K_OFF / K_RAW).
  if command -v kbd_mode >/dev/null 2>&1; then
    kbd_mode -u 2>/dev/null || true
  fi

  # Force VT back to text mode in case KDSETMODE was not reverted.
  if [ -w /dev/tty0 ]; then
    printf '\e[?25h' >/dev/tty0 2>/dev/null || true
  fi

  # Reset terminal line discipline.
  stty sane 2>/dev/null || true
  reset 2>/dev/null || true
}
trap restore_terminal EXIT INT TERM

mkdir -p "$(dirname -- "${LOG_FILE}")"

echo "Starting Richard GUI desktop..."
echo "  Binary: ${DESKTOP_BIN}"
echo "  Log:    ${LOG_FILE}"
echo "  Press Ctrl+Alt+Backspace to exit."
echo ""

# Run the desktop directly on the current TTY.  stdout/stderr go to the
# log file, but stdin stays connected so /dev/tty works inside the process.
"${DESKTOP_BIN}" >>"${LOG_FILE}" 2>&1
EXIT_CODE=$?

echo ""
if [ "${EXIT_CODE}" -eq 0 ]; then
  echo "Desktop exited normally."
else
  echo "Desktop exited with code ${EXIT_CODE}.  Check ${LOG_FILE} for details."
fi
