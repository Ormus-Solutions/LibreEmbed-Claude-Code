#!/usr/bin/env python3
"""Pre-Tool-Use safety check. Reads the hook input (JSON) on stdin.

Prints a "deny" decision for STM32 operations that can permanently change or wipe
a chip: option-byte writes, read-protection changes, and mass erase.
Prints an "ask" decision for anything else that flashes, erases, resets or halts a
target, for files that may hold secrets, and for tools with destructive names.
Prints nothing when no check matches. Standard library only, Python 3.8+.

This reads command text, not behaviour: a script can hide a flash command. Give
your own flash scripts a confirmation step, and back this with permission rules.
"""
import json
import re
import sys

I = re.IGNORECASE
SHELL_TOOLS = {"bash", "powershell"}

# Commands that only read or record text. Naming a flash tool in one is harmless.
TEXT_ONLY = {"grep", "rg", "echo", "printf", "cat", "git", "ls", "man", "which", "type",
             "head", "tail", "less", "wc", "tee", "write-output", "get-content", "select-string"}
SHELLS = {"sh", "bash", "zsh", "dash", "eval", "source", "xargs", "pwsh", "powershell", "iex",
          "invoke-expression"}
INTERPRETERS = SHELLS | {"python", "python3", "py", "uv", "poetry", "pipenv", "cmd", "node", "."}
PREFIXES = {"sudo", "env", "time", "nohup", "command", "exec", "winpty", "&"}

CUBE = r"STM32_?Programmer_?CLI(?:\.exe)?\b"
OPT = r"(?:^|[\s\"'(])"
END = r"(?![\w-])"

DENY = [
    (CUBE + r".*" + OPT + r"(?:-ob|--optionbytes)" + END + r"(?!\s+displ\b)", "writes option bytes"),
    (CUBE + r".*" + OPT + r"(?:-rdu|--readunprotect|-lockRDP\d|-unlockRDP\d|-tzenreg|--tzenreg)" + END,
     "changes read protection"),
    (CUBE + r".*" + OPT + r"(?:-e|--erase)\s+[\"']?all\b", "mass-erases the chip"),
    (r"\bdfu-util\b.*\b(?:mass-erase|unprotect)\b", "mass-erases or unprotects the chip"),
    (r"\bopenocd\b.*\b(?:mass_erase|option_write|option_load)\b", "mass-erases the chip or writes option bytes"),
    (r"\bopenocd\b.*\bstm32\w+\s+(?:un)?lock\b", "changes read protection"),
    (r"\bst-flash\b.*--area[=\s]+opt", "writes option bytes"),
    (r"\bst-flash\b(?:\s+--?\S+)*\s+erase\s*(?:$|[\"'])", "mass-erases the chip"),
    (r"\bpyocd\b.*\berase\b.*\s(?:-c|--chip|--mass|--mass-erase)\b", "mass-erases the chip"),
    (r"\bstm32flash\b.*\s(?-i:-[jkuo])\b", "changes protection or mass-erases the chip"),
]

FLASH_WORD = r"(?:flash|erase|program|upload|dfu|burn|reset|halt)"
TARGET_NAME = r"(?!test)(?:\w+[-_:])*" + FLASH_WORD + r"(?:[-_:]\w+)*(?=$|[\s\"'])"

ASK = [
    CUBE + r".*" + OPT + r"(?:-c|--connect|-w\d*|--write|-d|--download|-e|--erase|-ob|-rst|-hardRst|-halt|-run|-s|-g|--start|--go)" + END,
    r"\bopenocd\b(?!\s+(?:-v|--version|-h|--help)\s*$)",
    r"\bst-flash\b.*\s(?:write|erase|reset)\b",
    r"\bst-util\b",
    r"\bstm32flash\b.*\s-\w",
    r"\bpyocd\b.*\s(?:flash|load|erase|reset|commander|cmd|gdbserver|gdb|run)\b",
    r"\bnrfjprog\b.*--(?:program|eraseall|erasepage|recover|reset|halt)\b",
    r"\besptool(?:\.py)?\b.*\s(?:write[-_]flash|erase[-_]flash|erase[-_]region)\b",
    r"\bidf\.py\b.*\s(?:flash|app-flash|erase[-_]flash)\b",
    r"\bwest\b.*\s(?:flash|debug|attach)\b",
    r"\bdfu-util\b.*(?:\s(?-i:-D|-e|-R)|--download|--detach|--reset|:leave)",
    r"\bavrdude\b.*-U\s*[a-z]+:w:",
    r"\bpicotool\s+(?:load|erase|reboot)\b",
    r"\b(?:pio|platformio)\s+run\b.*(?:-t|--target)\s*(?:upload|erase)",
    r"\bJLink(?:Exe|GDBServer\w*|\.exe)?(?=$|[\s\"'])",
    r"\bgdb(?:-multiarch)?(?:\.exe)?\b.*(?:\bload\b|\bmon(?:itor)?\b|\btarget\s+(?:extended-)?remote\b)",
    r"\bcmake\b.*\s(?:--target|-t)[\s=].*?(?<![\w-])" + TARGET_NAME,
    r"\b(?:make|ninja)(?:\.exe)?\b.*\s" + TARGET_NAME,
]
SCRIPT = r"(?:^|[\s/\\\"'])(?!test)[\w-]*(?:flash|dfu|burn|erase|upload)[\w-]*\.(?:py|sh|ps1|bat|cmd)\b"

# The stm32g4 template's flash script only checks the image with --dry-run. Plain arguments only, so that no
# quote, variable or substitution can hide a second command. A redirect such as 2>&1 is split off as " 2>".
DRY_RUN = (r"(?:(?:python3?|py(?: -3)?)(?:\.exe)? )?(?:[\w.:-]*[/\\])*flash_dfu\.py(?: [\w./\\:=-]+)*"
           r" --dry-run(?: [\w./\\:=-]+)*(?: 2>)?")

DENY_TOOL = r"option_?bytes?|lock_?chip|mass_?erase|chip_?erase|erase_?stm32|read_?(?:un)?protect"
ASK_MCP = r"flash|erase|halt|reset"
ASK_TOOL = r"delete|remove|drop|destroy|force"


def split_commands(text):
    """Split on ; & | and newlines outside quotes. Returns [(command, piped_into_next)]."""
    out, cur, quote, i = [], "", "", 0
    while i < len(text):
        c = text[i]
        if c == "\\" and quote != "'" and i + 1 < len(text) and text[i + 1] in "\"'\\;&| ":
            cur += text[i:i + 2]
            i += 2
            continue
        if quote:
            quote = "" if c == quote else quote
            cur += c
        elif c in "\"'":
            quote = c
            cur += c
        elif c in ";&|\n":
            two = text[i:i + 2]
            out.append((cur, c == "|" and two != "||"))
            i += 2 if two in ("&&", "||", "|&") else 1
            cur = ""
            continue
        else:
            cur += c
        i += 1
    out.append((cur, False))
    return [(s.strip(), p) for s, p in out if s.strip()]


def first_word(cmd):
    for w in cmd.split():
        w = w.strip("\"'(){}")
        if not w or re.match(r"^\w+=", w) or w.lower() in PREFIXES:
            continue
        name = re.split(r"[/\\]", w)[-1].lower() or w
        return re.sub(r"(?<=\w)[\d.]+$|\.exe$", "", name) or name
    return ""


def drop_text_heredocs(text):
    """Remove the body of heredocs that only write text (cat, tee), keep the rest."""
    lines, out, i = text.split("\n"), [], 0
    while i < len(lines):
        line = lines[i]
        out.append(line)
        m = re.search(r"<<-?\s*([\"']?)(\w+)\1", line)
        i += 1
        if m:
            parts = [first_word(c) for c, _ in split_commands(line)]
            keep = any(p not in TEXT_ONLY for p in parts)
            while i < len(lines) and lines[i].strip() != m.group(2):
                if keep:
                    out.append(lines[i])
                i += 1
            i += 1
    return "\n".join(out)


def check_command(command):
    command = re.sub(r"[\\`]\r?\n", " ", command)
    segments = split_commands(drop_text_heredocs(command))
    ask = None
    for n, (seg, piped) in enumerate(segments):
        word = first_word(seg)
        substitutes = "$(" in seg or "`" in seg or "<(" in seg
        feeds_shell = piped and n + 1 < len(segments) and first_word(segments[n + 1][0]) in SHELLS
        if word in TEXT_ONLY and not substitutes and not feeds_shell:
            continue
        flat = " ".join(seg.split())
        for pattern, what in DENY:
            if re.search(pattern, flat, I):
                return "deny", ("LibreEmbed: blocked, because this command %s. That can permanently change or "
                                "wipe the chip. If it is really intended, run it yourself in a terminal." % what)
        if re.fullmatch(DRY_RUN, flat):
            continue
        if any(re.search(p, flat, I) for p in ASK):
            ask = flat
        elif re.search(SCRIPT, flat, I) and (word in INTERPRETERS or re.search(SCRIPT, word, I)):
            ask = flat
    if ask:
        return "ask", ("LibreEmbed: this command can flash, erase, reset or halt a connected target. Confirm the "
                       "board, that a reset is safe for what it controls, and that the image passed its tests.")
    return None


def check_file(tool, target):
    base = re.split(r"[/\\]", target)[-1]
    if re.match(r"^\.env\.(example|sample|template)$", base, I):   # Templates carry no secrets
        return None
    if re.search(r"^\.env($|\.)|\.(pem|key|p12|pfx)$", base, I) or re.search(r"credentials|secret", target, I):
        return "ask", ("LibreEmbed: %s targets a file that may hold secrets or signing keys (%s). Confirm before "
                       "it is read or changed." % (tool, base))
    return None


def decide(data):
    tool = data["tool_name"]
    args = data.get("tool_input") or {}
    if tool.lower().startswith("mcp__"):
        if re.search(DENY_TOOL, tool, I):
            return "deny", ("LibreEmbed: blocked, because %s can permanently change or wipe the chip. If it is "
                            "really intended, run it yourself." % tool)
        if re.search(ASK_MCP, tool.split("__")[-1], I):
            return "ask", "LibreEmbed: %s may flash, erase, reset or halt a target. Confirm before it runs." % tool
    if tool.lower() in SHELL_TOOLS and args.get("command"):
        found = check_command(str(args["command"]))
        if found:
            return found
    target = args.get("file_path") or args.get("notebook_path") or args.get("path")
    if target:
        found = check_file(tool, str(target))
        if found:
            return found
    if re.search(ASK_TOOL, tool, I):
        return "ask", "LibreEmbed: the tool name %s suggests a destructive operation. Confirm before it runs." % tool
    return None


def main():
    try:
        result = decide(json.loads(sys.stdin.buffer.read().decode("utf-8")))
    except Exception as exc:   # Never let a bug or odd input turn the check off silently
        result = "ask", "LibreEmbed: the safety check could not read this call (%s). Confirm before it runs." % (
            type(exc).__name__)
    if result:
        print(json.dumps({"hookSpecificOutput": {
            "hookEventName": "PreToolUse",
            "permissionDecision": result[0],
            "permissionDecisionReason": result[1]}}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
