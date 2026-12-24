#!/usr/bin/env bash
# Pre-Tool-Use Hook - Embedded Systems
# Runs pre-tool-use.py with whichever Python 3 works. The checks live there.
#
# If none works, this asks for confirmation instead of doing nothing: a safety
# check that is silently off is worse than one that is not installed. On Windows,
# python3 is often a stub that only opens the Microsoft Store, so a name on PATH
# is not enough. Each candidate has to run.
INPUT="$(cat)"
SCRIPT="$(dirname "$0")/pre-tool-use.py"

for PY in "python3" "python" "py -3"; do
  # shellcheck disable=SC2086  # "py -3" has to split into two words
  if OUT="$(printf '%s' "$INPUT" | $PY -I "$SCRIPT" 2>/dev/null)"; then
    [[ -z "$OUT" ]] || printf '%s\n' "$OUT"
    exit 0
  fi
done

printf '%s\n' '{"hookSpecificOutput":{"hookEventName":"PreToolUse","permissionDecision":"ask","permissionDecisionReason":"LibreEmbed: the safety check needs Python 3 and could not run. Install it, or confirm each call yourself."}}'
exit 0
