#!/usr/bin/env bash
# Tests for the optional plugin plugins/libre-embed-hooks. Run by scripts/check.sh.
# It feeds each hook the JSON that Claude Code sends on stdin and reads what the hook prints:
#   pre-tool-use.sh   asks (permissionDecision "ask") before a flash or erase command and before
#                     a file tool touches a secrets file, and prints nothing otherwise
#   post-tool-use.sh  reports a file left empty by a Write, and prints nothing otherwise
#   session-start.sh  prints one context line in a firmware project, and none elsewhere
# Needs bash and jq. Writes only to a scratch folder that is removed on exit.
# Prints one line per failed case, then "test-hooks.sh: N of N cases passed". Exit 1 on a failure.
set -euo pipefail
cd "$(dirname "$0")/.."
command -v jq >/dev/null || { echo "test-hooks.sh: jq is not on PATH" >&2; exit 2; }
HOOKS="$PWD/plugins/libre-embed-hooks/hooks"
SCRATCH="$(mktemp -d)"
trap 'rm -rf "$SCRATCH"' EXIT

TOTAL=0
PASSED=0
pass() { TOTAL=$((TOTAL + 1)); PASSED=$((PASSED + 1)); }
fail() { TOTAL=$((TOTAL + 1)); echo "FAIL $*"; }

# pre_case EXPECT TOOL KEY VALUE: EXPECT is "ask" or "none" (no output). Exit code 0 in both.
pre_case() {
  local expect="$1" tool="$2" key="$3" value="$4" out rc=0 got
  out="$(jq -cn --arg t "$tool" --arg k "$key" --arg v "$value" \
           '{tool_name: $t, tool_input: {($k): $v}}' | bash "$HOOKS/pre-tool-use.sh")" || rc=$?
  if [[ -z "$out" ]]; then
    got="none"
  else
    got="$(jq -r '.hookSpecificOutput.permissionDecision // "other"' <<<"$out" 2>/dev/null)" || got="other"
  fi
  if [[ "$rc" -eq 0 && "$got" == "$expect" ]]; then
    pass
  else
    fail "pre-tool-use.sh: $tool $key=$value: expected $expect, got $got (exit $rc)"
  fi
}

# Bash commands: the expectation is the first word, the command is what follows the first " | ".
while IFS= read -r row; do
  [[ -n "$row" ]] || continue
  expect="${row%% *}"
  pre_case "$expect" Bash command "${row#* | }"
done <<'TABLE'
ask  | openocd -f interface/stlink.cfg -f target/stm32f4x.cfg -c "program build/fw.elf verify reset exit"
ask  | st-flash write build/fw.bin 0x8000000
ask  | st-flash erase
ask  | west flash
ask  | idf.py flash
ask  | idf.py -p /dev/ttyUSB0 flash monitor
ask  | pyocd flash build/fw.hex
ask  | pyocd erase --chip
ask  | nrfjprog --program fw.hex --sectorerase
ask  | nrfjprog -f nrf52 --eraseall
ask  | esptool.py write_flash 0x1000 fw.bin
ask  | esptool write-flash 0x1000 fw.bin
ask  | STM32_Programmer_CLI -c port=SWD -w fw.bin 0x08000000
ask  | dfu-util -a 0 -s 0x08000000 -D fw.bin
ask  | avrdude -p m328p -c arduino -U flash:w:fw.hex
ask  | picotool load fw.uf2
ask  | pio run -t upload
ask  | platformio run --target upload
ask  | JLinkExe -device STM32F407VG -CommanderScript flash.jlink
ask  | make flash
ask  | cd build && make flash
none | make
none | west build -b nucleo_f401re
none | idf.py build
none | openocd -f board/st_nucleo_f4.cfg
none | st-flash --version
none | grep -r flash src/
none | git commit -m "fix flash write"
none | pyocd list
none | echo make flashy
TABLE

# File tools: expectation, tool, input key, path. The hook reads the path only; no file is opened.
while read -r expect tool key path; do
  [[ -n "$expect" ]] || continue
  pre_case "$expect" "$tool" "$key" "$path"
done <<'TABLE'
ask  Read  file_path /p/.env
none Read  file_path /p/.env.example
ask  Edit  file_path /p/keys/signing.pem
ask  Write file_path /p/sign.key
ask  Read  file_path /p/src/credentials.c
none Read  file_path /p/src/main.c
ask  Grep  path      /p/secrets
TABLE

# post-tool-use.sh: a Write that left the file empty is reported; a file with content is not.
post_out() {
  jq -cn --arg f "$1" '{tool_name: "Write", tool_input: {file_path: $f}}' | bash "$HOOKS/post-tool-use.sh"
}
: >"$SCRATCH/empty.txt"
echo "content" >"$SCRATCH/full.txt"

rc=0
out="$(post_out "$SCRATCH/empty.txt")" || rc=$?
ctx="$(jq -r '.hookSpecificOutput.additionalContext // empty' <<<"$out" 2>/dev/null)" || ctx=""
if [[ "$rc" -eq 0 && "$ctx" == *"$SCRATCH/empty.txt is empty after the Write"* ]]; then
  pass
else
  fail "post-tool-use.sh: Write of an empty file: expected additionalContext that says the file is empty, got '$out' (exit $rc)"
fi

rc=0
out="$(post_out "$SCRATCH/full.txt")" || rc=$?
if [[ "$rc" -eq 0 && -z "$out" ]]; then
  pass
else
  fail "post-tool-use.sh: Write of a file with content: expected no output, got '$out' (exit $rc)"
fi

# session-start.sh: one context line in a folder with platformio.ini, none in an empty folder.
start_out() {
  (cd "$1" && jq -cn --arg d "$1" '{cwd: $d, hook_event_name: "SessionStart"}' | bash "$HOOKS/session-start.sh")
}
mkdir "$SCRATCH/firmware" "$SCRATCH/plain"
: >"$SCRATCH/firmware/platformio.ini"

rc=0
out="$(start_out "$SCRATCH/firmware")" || rc=$?
if [[ "$rc" -eq 0 && "$out" == *"Embedded firmware project detected"* && "$(wc -l <<<"$out")" -eq 1 ]]; then
  pass
else
  fail "session-start.sh: folder with platformio.ini: expected one line with 'Embedded firmware project detected', got '$out' (exit $rc)"
fi

rc=0
out="$(start_out "$SCRATCH/plain")" || rc=$?
if [[ "$rc" -eq 0 && "$out" != *"Embedded firmware project detected"* ]]; then
  pass
else
  fail "session-start.sh: empty folder: expected no 'Embedded firmware project detected' line, got '$out' (exit $rc)"
fi

echo "test-hooks.sh: $PASSED of $TOTAL cases passed"
[[ "$PASSED" -eq "$TOTAL" ]]
