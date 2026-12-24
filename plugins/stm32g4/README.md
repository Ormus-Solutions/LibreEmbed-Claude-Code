# STM32G4

> Facts that hold only for the STM32G4 family, each with its ST source.

The other plugins stay family-neutral. This one holds what would be wrong on another chip: memory maps, flash
pages, vector table alignment, DMAMUX setup, FDCAN limits, and what changes when porting from an STM32F4.

There is one skill, `stm32g4`, and no agent or command. Claude loads it when the work is for a G4 part.
For another family, leave this plugin out and add a similar one.

## Install

```text
/plugin marketplace add lucvt001/LibreEmbed-Claude-Code
/plugin install stm32g4@libre-embed
```
