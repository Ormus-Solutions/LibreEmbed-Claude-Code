# 入门：你的第一个 Claude Code 单片机项目

[English](beginner.md) | 简体中文

你写过 C，也许在 Arduino 上点亮过 LED。现在你想进阶到真正的 MCU，配上 GCC 工具链和硬件调试器，并让 Claude Code 做你的思考搭档。这条路径带你从“我买了一块 Nucleo”走到“在 FreeRTOS 上运行 blinky”，每一步都有代理帮忙。

## 你将构建什么

一个运行在 STM32 Nucleo-64 真实开发板上的 blinky 项目（任意型号都可以：F401、F411、F446、L476）。blinky 会作为一个 FreeRTOS 任务运行，另有第二个任务通过中断读取按键并翻转 LED。完成时，你会得到一个自己亲手烧录的固件镜像，其中的代码是 Claude Code 帮你编写和调试的。

为什么这很重要：Arduino 与“真正的嵌入式”之间的差别在于工具链、调试器、RTOS 和工程纪律。这条路径会跨过这四道边界。

## 前置条件

- C 语言编程：指针、结构体、函数指针、位操作
- Linux 或 macOS 开发主机（Windows + WSL2 也可以，但原生环境更简单）
- 约 20 到 30 美元的硬件：Nucleo-64 开发板内置板载 ST-Link 调试器，不需要单独的调试探头

## 第 0 步：安装工具链

```bash
# Linux (Ubuntu / Debian)
sudo apt update
sudo apt install gcc-arm-none-eabi gdb-multiarch openocd

# macOS
brew install --cask gcc-arm-embedded
brew install openocd

# Both
arm-none-eabi-gcc --version   # Should print: arm-none-eabi-gcc (...) 12.x or 13.x or newer
openocd --version             # Should print: Open On-Chip Debugger 0.11 or newer
```

安装 Claude Code（如果还没有安装）：
- 见 https://docs.claude.com/en/docs/claude-code

安装 LibreEmbed 插件（如果还没有安装）：
```bash
git clone https://github.com/HermeticOrmus/LibreEmbed-Claude-Code.git ~/projects/LibreEmbed-Claude-Code
cd ~/projects/LibreEmbed-Claude-Code
./setup.sh
```

或者在 Claude Code 中：先执行 `/plugin marketplace add HermeticOrmus/LibreEmbed-Claude-Code`，再对每个需要的插件执行 `/plugin install <plugin>@libre-embed`。

重启 Claude Code，让它加载这些插件。

## 第 1 步：购买硬件

推荐：**STM32 Nucleo-64 (F411RE)**，在 Mouser、Digi-Key 或 Adafruit 约 15 美元。通过 USB 提供内置的 ST-Link 调试器。

备选：任何其他 Nucleo-64。代码在整个系列之间可移植，只需稍微调整引脚。

把开发板插到 USB 上。PWR LED（绿色）应该亮起。Linux + macOS：板载 ST-Link 会枚举为一个 USB 设备。用 `lsusb`（Linux）确认，你应该看到 `STMicroelectronics ST-LINK/V2.1`。

## 第 2 步：用 Claude Code 搭建项目骨架

在 Claude Code 会话中：

```
/cortex-m scaffold a bare-metal project for STM32F411RE using GCC ARM and Make. Include linker script, startup code, vector table, and a simple main that blinks LD2 (PA5).
```

预期输出：
- `Makefile`，包含 `arm-none-eabi-gcc` 调用、优化选项，输出 ELF + HEX + BIN
- `linker.ld`，包含适用于 F411RE 的内存区域（512 KB Flash @ 0x08000000，128 KB SRAM @ 0x20000000）
- `startup_stm32f411xe.s`，包含向量表 + Reset_Handler + 默认的故障处理函数
- `main.c`，包含 GPIOA 的 RCC 时钟使能、把 PA5 配置为输出的 GPIO 模式设置，以及一个用忙等待延时翻转 PA5 的循环

不要接受样板代码。如果链接脚本是通用的 ARM Cortex-M 脚本，没有 F411 特有的内存映射，那就是错的。让 Claude 修改。

构建：

```bash
make
```

你应该在输出目录中看到 `firmware.elf`、`firmware.hex`、`firmware.bin`。

## 第 3 步：烧录 + 运行

让 OpenOCD 连接板载 ST-Link：

```bash
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg
```

在另一个终端中烧录：

```bash
arm-none-eabi-gdb firmware.elf
(gdb) target remote :3333
(gdb) load
(gdb) continue
```

LD2（PA5 旁边的绿色 LED）应该闪烁。如果没有：

```
/debug-embedded LD2 isn't blinking. I built and flashed STM32F411RE with the scaffolded code. OpenOCD connects fine. What's the diagnosis?
```

代理会沿着一棵诊断树逐项排查：时钟是否在运行，GPIOA 是否已使能，PA5 是否真的处于输出模式，延时是否足够长，翻转操作是否被编译器优化掉了？

## 第 4 步：加入 FreeRTOS

现在从裸机进阶到 RTOS：

```
/rtos add FreeRTOS to my bare-metal STM32F411RE project. I want two tasks: a blinky task on LD2 (PA5) and an idle health task. Use the FreeRTOS Cortex-M4F port.
```

预期输出：
- 把 FreeRTOS Kernel 克隆或 vendor 到项目中的说明（`FreeRTOS-Kernel/` 子目录）
- `FreeRTOSConfig.h`，包含适用于 F411RE 的设置（configCPU_CLOCK_HZ = 100 MHz、configTOTAL_HEAP_SIZE、configUSE_PREEMPTION = 1、configCHECK_FOR_STACK_OVERFLOW = 2）
- 对 `main.c` 的修改：创建任务 + 调用 `vTaskStartScheduler()`
- blinky 任务的代码，使用正确的 `vTaskDelay()` 而不是忙等待
- 构建系统的更新，用于编译 FreeRTOS 源码

重新构建 + 烧录。LD2 应该闪烁，并由 RTOS 调度器控制。

## 第 5 步：加入带中断的按键任务

现在为用户按键（PC13 上的 B1）使用 EXTI 中断：

```
/cortex-m add an EXTI interrupt on PC13 (the Nucleo user button B1, active low with internal pull-up). The interrupt should notify a FreeRTOS task that toggles a global flag. The blinky task should check the flag and change its blink rate.
```

预期输出：
- 把 PC13 配置为带上拉的输入的 GPIO 设置
- 把 EXTI13 路由到 PC13 的 SYSCFG 配置
- EXTI line 15-10 的 IRQ 处理函数，其中调用 `vTaskNotifyGiveFromISR`
- 按键任务：执行 `ulTaskNotifyTake(pdTRUE, portMAX_DELAY)`，然后翻转标志
- 读取该标志的 blinky 任务

重新构建 + 烧录。按下 B1，LED 的闪烁频率应该改变。

## 第 6 步：调试出问题的地方

它会出问题。嵌入式代码第一次总会出问题。常见故障：

- **中断触发了，但任务没有收到通知**：通常是 NVIC 优先级配置错误（高于 `configMAX_SYSCALL_INTERRUPT_PRIORITY`）
- **任务从不运行**：栈太小，或者优先级低于另一个始终就绪的任务
- **hard fault**：通常是无效指针或栈溢出

出问题时：

```
/debug-embedded The interrupt fires (I see the LED toggle when I add code to the ISR), but my button task never wakes up. What am I missing?
```

代理会检查 NVIC 优先级、FreeRTOS 配置以及任务通知 API 的用法。这正是 Claude Code 擅长的那类调试：带你走完那条你还没有直觉的因果链。

## 你学到了什么

走完这条路径后，你应该理解：

- 裸机 C 与 RTOS 之间的边界
- 链接脚本和启动代码为什么重要
- GPIO + EXTI 在寄存器层面如何工作（你在生成的骨架代码中见过）
- NVIC 优先级的作用，尤其是在 RTOS 环境中
- 任务之间如何通过通知进行通信
- 如何用 GDB + OpenOCD 调试

此外：如何在嵌入式约束下使用 Claude Code。这套插件中的代理针对嵌入式做了调校：它们会询问硬件细节，会建议测量步骤，不会凭空编造。

## 常见的坑

1. **GCC 版本不匹配**：较旧的 arm-none-eabi-gcc 版本缺少较新的 CMSIS 头文件。更新到 12.x 或 13.x。
2. **Linux 上的 OpenOCD 权限**：ST-Link 需要 udev 规则。大多数发行版自带一条；如果没有，使用 OpenOCD 的 contrib/ 中的 `99-openocd.rules`。
3. **优化删掉了你的代码**：`-O0` 保留所有代码；如果 `delay()` 只是一个计数器，`-O2` 可能把它内联成空操作。使用 `__NOP()` 或正确的 SysTick 延时。
4. **FreeRTOS 任务的栈太小**：默认的 128 字对简单任务可能够用，但如果你调用 printf 或 HAL 函数，就要加大。`/rtos` 代理可以帮你确定栈的大小。

## 下一步：[进阶：为定制电路板做 bring-up](intermediate.zh-CN.md)

你用的是一块所有连线都已为你接好的 Nucleo。下一步：在你（或你的团队）设计的电路板上让固件跑起来，这时的 bring-up 步骤除了检验软件，还要检验硬件是否正确。
