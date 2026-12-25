# 快速开始

[English](QUICK_START.md) | 简体中文

二十分钟，从克隆仓库到“在 Claude Code 的帮助下，让 blinky 在真实 MCU 上跑起来”。

## 你将做什么

1. 安装插件
2. 在 Claude Code 中使用 `/rtos` 代理，为一个真实开发板项目设计任务结构
3. 验证代理的输出符合嵌入式约束

## 你需要准备

- Linux 或 macOS 开发主机（Windows + WSL2 也可以）
- 已安装 GCC ARM 工具链（`arm-none-eabi-gcc --version` 能正常运行）
- 一个调试探头：J-Link、ST-Link 或任何兼容 CMSIS-DAP 的探头（也可以直接借一块带板载 ST-Link 的 Nucleo 开发板）
- 一块目标 MCU 开发板：STM32F4 Discovery、Nucleo，或任何引出了 SWD 的 ARM Cortex-M 开发板
- 已安装 Claude Code

如果你还没有硬件：一块 STM32 Nucleo-64 开发板（任意型号）约 15 美元，带板载 ST-Link，配合这些插件开箱即用。`/cortex-m` 代理针对 Nucleo 系列做了调校。

## 1. 克隆 + 安装

在 Claude Code 中添加插件市场，并安装本演练用到的插件：

```text
/plugin marketplace add HermeticOrmus/LibreEmbed-Claude-Code
/plugin install rtos-patterns@libre-embed
/plugin install arm-cortex-m@libre-embed
/plugin install communication-buses@libre-embed
```

或者克隆仓库，在终端中安装全部插件：

```bash
git clone https://github.com/HermeticOrmus/LibreEmbed-Claude-Code.git ~/projects/LibreEmbed-Claude-Code
cd ~/projects/LibreEmbed-Claude-Code
./setup.sh
```

`setup.sh` 把本地仓库注册为 `libre-embed` 插件市场，并通过 Claude Code CLI 安装全部 15 个插件以及可选的 `libre-embed-hooks`（需要 `claude` 和 `jq` 在你的 `PATH` 中）。安装后重启 Claude Code。

确认：

```bash
claude plugin list | grep -c '@libre-embed'
# Should print 16 after ./setup.sh (15 plugins plus libre-embed-hooks)
```

### 在 Grok Build 中安装

Grok Build 加载的是同样的插件目录。在终端中：

```bash
grok plugin marketplace add HermeticOrmus/LibreEmbed-Claude-Code
grok plugin install rtos-patterns@LibreEmbed-Claude-Code
grok plugin install arm-cortex-m@LibreEmbed-Claude-Code
grok plugin install communication-buses@LibreEmbed-Claude-Code
```

也可以直接从插件目录安装单个插件：`grok plugin install HermeticOrmus/LibreEmbed-Claude-Code#plugins/rtos-patterns`。在本地克隆中，`./setup.sh --grok` 会通过 `grok` CLI 安装全部 16 个插件，`grok plugin list` 会列出它们。`libre-embed-hooks` 插件使用的钩子格式 Grok Build 支持，但尚未在真实的 Grok 会话中验证，所以在那里不要指望烧录前的确认提示。

## 2. 在固件项目根目录打开 Claude Code

如果你还没有项目，先搭一个：

```bash
mkdir ~/projects/sensor-logger && cd ~/projects/sensor-logger
git init
```

在这个目录中打开 Claude Code。

## 3. 与 RTOS 代理对话

在 Claude Code 会话中：

```
/rtos design a FreeRTOS task structure for a sensor logger that samples a 3-axis accelerometer at 1 kHz over SPI and writes to a SD card via SDIO every 200 ms
```

代理的回答中应该包含：

- 一张任务图，**至少**有三个任务：SPI 采样任务（最高优先级，时间关键）、SD 写入任务（中等优先级，受吞吐量限制）、看门狗/心跳任务（最低优先级）
- IPC 的选择：很可能是采样任务与写入任务之间的一个 FreeRTOS 队列，容量按 1 kHz × 6 字节/采样点、≥ 200 ms 的缓冲计算，约 1200 字节
- 关于优先级反转风险的说明（SD 写入任务持有一个互斥锁，而采样任务可能在等待它）
- 一条考虑到真实开发板的约束（用 DMA 驱动 SPI，把采样任务占用的 CPU 时间降到最低）

如果代理给出的是没有真实数字的泛泛回答，说明插件没有正确安装。重新运行 `./setup.sh` 再试一次。

## 4. 用 communication-buses 代理编写驱动

```
/comm-bus write an SPI driver in C for the LSM6DSO IMU on STM32F4 using HAL_SPI_TransmitReceive with DMA. Configure for 10 MHz, mode 0, 8-bit data
```

预期输出：

- 初始化函数，正确使能 GPIO 和 SPI 的时钟
- DMA stream 的选择（DMA1 还是 DMA2，哪些 stream 与 SPI1 配对）
- 带 CS GPIO 翻转的读/写辅助函数
- 考虑到 LSM6DSO 的 CS 自动递增行为

## 5. 出问题时使用 debug-trace 代理

这是你打交道最多的代理。

```
/debug-embedded I'm reading 0xFF from every register on the LSM6DSO. SPI is configured for mode 0, 10 MHz. CS is bouncing on the scope. What's wrong?
```

预期的推理链：

- CS 抖动通常意味着 CS 线在两次传输之间悬空，或者缺少上拉电阻
- 每个寄存器都读到 0xFF，是 MISO 悬空（没有从设备驱动这条线）时的读取结果
- 可能的根本原因：CS 从未拉低（配置错误），或者从设备没有上电/没有时钟
- 诊断步骤：用示波器同时观察 SCLK 和 CS，确认 CS 拉低的时长正确

## 6. 准备好烧录时

这套插件不会自动烧录。这是有意为之：烧录未经测试的固件可能让设备变砖。插件会建议烧录命令，但由你来执行。

`setup.sh` 还会安装可选的 `libre-embed-hooks` 插件。它的工具调用前钩子会在烧录和擦除命令（OpenOCD `program`、`st-flash write`、`west flash`、`idf.py flash`、`pyocd flash` 等）之前，以及文件工具访问密钥或机密文件之前请求确认。用 `./setup.sh --no-safety-hooks` 可以跳过它，之后也可以用 `claude plugin disable libre-embed-hooks@libre-embed` 关闭它。

## 迭代

全部 15 个插件的使用模式都一样：

1. 向相关的代理描述问题
2. 代理给出结构化的回答，其中考虑了真实的嵌入式约束
3. 你对照自己硬件的实际情况进行验证
4. 你动手实现，并就具体的调试或改进与代理反复迭代

## 接下来

- **[入门](learning-paths/beginner.zh-CN.md)**：完整的第一个 MCU 演练，从“我买了一块 Nucleo”到“在 RTOS 上运行 blinky”
- **[进阶](learning-paths/intermediate.zh-CN.md)**：根据原理图为定制电路板做 bring-up
- **[高级](learning-paths/advanced.zh-CN.md)**：交付能在现场存活一年的固件

## 故障排查

- 代理的回答很泛 / 不针对嵌入式 → `setup.sh` 失败了；重新运行并验证
- 无法识别 `/rtos` → 插件已安装，但没有重启 Claude Code；重启后用 `claude plugin list` 检查
- 所有命令都能用，但代理的回答过于简短 → 你的 Claude Code 版本可能较旧；agent-mode 需要 Claude Code v1.x+

其他问题见 [TROUBLESHOOTING.md](TROUBLESHOOTING.md)。
