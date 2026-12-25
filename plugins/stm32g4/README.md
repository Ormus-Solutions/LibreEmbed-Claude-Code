# STM32G4

> Facts that hold only for the STM32G4 family, each with its ST source.

The other plugins stay family-neutral. This one holds what would be wrong on another chip: memory maps, flash
pages, vector table alignment, DMAMUX setup, FDCAN limits, and what changes when porting from an STM32F4.

| Skill | Contents |
|---|---|
| `stm32g4` | Family facts and porting from an STM32F4 |
| `g4-peripherals` | Clock, FDCAN, DMAMUX, UART DMA, SPI, ADC, flash, IWDG, with drivers |
| `g4-can-stacks` | CANopenNode and DroneCAN with FreeRTOS, two buses, command timeouts |
| `g4-build-flash` | CMake template, host tests, image size check, USB flashing and logs |

The last three are for G473 and G474. There is no agent or command. Claude loads a skill when the work is for a G4 part.
The code was compiled for both parts, and the CAN code and the tools were tested on a PC. Nothing was run on hardware.
For another family, leave this plugin out and add a similar one.

## Permission prompts

The skills tell Claude to write, build and test without asking, and to ask only about choices that change the code. They pre-approve file
edits and the template's build commands, but Claude Code ends that with your next message. To keep it for a project, merge
[`claude-settings.json`](skills/g4-build-flash/references/claude-settings.json) into that project's `.claude/settings.json`.

Flashing a board is not pre-approved. The flash script still needs a person to type the confirmation.

## Install

```text
/plugin marketplace add lucvt001/LibreEmbed-Claude-Code
/plugin install stm32g4@libre-embed
```
