# LibreEmbed Hooks

> Optional safety hooks for firmware work: a confirmation before flash, erase, and secret-file operations, embedded project detection at session start, and a check for empty files after edits.

## Overview

Firmware work has two expensive mistakes that an agent can make in one tool call: writing the wrong image to the board on your desk, and reading or rewriting a signing key. This plugin puts a confirmation in front of both, and blocks the STM32 commands that can permanently change or wipe a chip. It is separate from the fifteen knowledge plugins so you can leave it out, and it stays silent unless one of its checks matches.

Claude Code sends every hook its input as JSON on stdin. The scripts in `hooks/` read that JSON, `pre-tool-use` with Python 3 and the other two with `jq`, and `hooks/hooks.json` registers them through `${CLAUDE_PLUGIN_ROOT}`.

## What each hook does

| Event | Script | Behavior |
|---|---|---|
| `SessionStart` | `session-start.sh` | When the working directory looks like firmware (for example `platformio.ini`, a Zephyr `prj.conf`, an ESP-IDF `sdkconfig`, a linker script, a `.ioc` file, `FreeRTOSConfig.h`, or `arm-none-eabi` in the build files), prints one context line asking Claude to read the target MCU, toolchain, and RTOS from the project files, and to ask only for what they do not say. Prints nothing otherwise. |
| `PreToolUse` | `pre-tool-use.sh`, `pre-tool-use.py` | Returns `deny` for STM32 option-byte writes, read-protection changes, and mass erase (STM32CubeProgrammer, `dfu-util`, OpenOCD, `st-flash`, pyOCD, `stm32flash`, and MCP tools named for them). Returns `ask` before a file tool touches `.env` files (templates such as `.env.example` excluded), `.pem`, `.key`, `.p12`, or `.pfx` files, or any path containing `credentials` or `secret`; before a Bash or PowerShell command that flashes, erases, resets, or halts a target (OpenOCD `program`, `st-flash write`, `STM32_Programmer_CLI -w`, `pyocd flash`, `nrfjprog --program`, `esptool write_flash`, `idf.py flash`, `west flash`, `dfu-util -D`, `avrdude -U ...:w:`, `picotool load`, `pio run -t upload`, `make flash`, `cmake --build ... --target flash`, J-Link, GDB `load`, and scripts named like `flash.py`, but not the `stm32g4` template's `flash_dfu.py --dry-run`, which writes nothing); and before any tool whose name contains delete, remove, drop, destroy, or force. Exits 0 with no output otherwise. |
| `PostToolUse` | `post-tool-use.sh` | After `Write` or `Edit`, tells Claude when the file is empty, and the first time firmware source (`.c`, `.h`, `.cpp`, `.s`, `.ld`, `.dts`, and similar) changes in a session, reminds it to rebuild and run the tests before flashing. The once-per-session marker lives in `$TMPDIR`, never in the plugin directory. |

No hook writes log files. Without `jq` on your `PATH`, the `SessionStart` and `PostToolUse` hooks do nothing. The safety check does not go quiet: without a working Python 3, or with input it cannot read, it asks before every call it covers.

## Install

```text
/plugin marketplace add lucvt001/LibreEmbed-Claude-Code
/plugin install libre-embed-hooks@libre-embed
```

From a terminal: `claude plugin install libre-embed-hooks@libre-embed`. The repo's `./setup.sh` installs it with the other plugins; `./setup.sh --no-safety-hooks` leaves it out.

To turn it off later: `claude plugin disable libre-embed-hooks@libre-embed`.

## Test

The decision table lists every command the check must block, ask about, or allow. Commands are passed as text and never run:

```bash
python3 tests/test_pre_tool_use.py
```

By hand:

```bash
echo '{"tool_name":"Bash","tool_input":{"command":"west flash"}}' | bash hooks/pre-tool-use.sh
echo '{"tool_name":"Read","tool_input":{"file_path":"keys/signing.pem"}}' | bash hooks/pre-tool-use.sh
echo '{"cwd":"'"$PWD"'"}' | bash hooks/session-start.sh
```

The first two print the `ask` decision as JSON; the third prints a context line only inside a firmware project.

## Limitations

- The check reads command text, not behavior. It cannot see what a script or a build target does, so a script whose name does not mention flashing passes silently. Give your own flash scripts a confirmation step, and add its name to `SCRIPT` or `ASK` in `pre-tool-use.py`.
- Treat it as one layer. Add permission deny rules in your project's `.claude/settings.json` for the commands you never want run.
- A blocked command can still be run by you, in your own terminal.
