# 进阶：为定制电路板做 bring-up

[English](intermediate.md) | 简体中文

你的桌上有一块已贴片的 PCB。晶振频率正确，电源轨测得干净。现在你需要写出第一版确认电路板工作正常的固件。这就是 bring-up：按正确的顺序，通过软件有条不紊地验证硬件的一门功夫，而 Claude Code 就是你的 bring-up 搭档。

## 你将学到什么

- 能及早发现问题的 bring-up 顺序
- 如何写出确认每个子系统正常的最小固件
- 如何在 bring-up 过程中使用 `/cortex-m`、`/comm-bus` 和 `/debug-embedded` 代理
- 如何解读硬件给出的迹象（不闪的 LED、无法枚举的外设、返回 0xFF 的传感器）

## 你需要准备

- 你的定制电路板（自己设计或团队设计）
- 一台装好工具链、可以正常工作的开发主机（搭建方法见 [beginner.zh-CN.md](beginner.zh-CN.md)）
- 一个调试探头（J-Link、ST-Link 或 CMSIS-DAP）
- 一块万用表：必不可少
- 一台示波器：对 bring-up 来说几乎必不可少
- 一台逻辑分析仪：很有用，尤其是 Saleae 或 Saleae 同级别的产品
- 几个小时不受打扰的时间

## bring-up 顺序

bring-up 有正确的顺序。不按顺序做，就会遇到伪装成软件 bug 的硬件 bug，而这个软件 bug 又伪装成硬件 bug。顺序如下：

1. **电源轨**：要测量，不要假设
2. **MCU 心跳**：以已知频率翻转一个 GPIO，用示波器观察
3. **时钟**：验证实际的时钟频率
4. **调试接口**：让 OpenOCD 稳定连接
5. **控制台**：UART 输出，从这里开始你就可以用 printf 调试
6. **外设**：一次一个，从最简单的开始

跳过其中任何一步都是得不偿失。

## 第 0 步：接通电源之前

用万用表，在电路板断电的状态下：

- 确认 VCC 与 GND 之间没有短路
- 确认每条电源轨（3.3V、1.8V 等）的输入引脚与 GND 之间没有短路
- 确认稳压器的输入与原理图一致

如果其中任何一项不通过，先修好硬件再接电源。给短路的电路板上电会烧毁元件。

## 第 1 步：电源轨

接通电源。用万用表在稳压器输出端和 MCU 的 VDD 引脚处测量每条电源轨：

- 3.3V 电源轨：读数应在 3.25V 到 3.35V 之间
- 1.8V 电源轨：读数应在 1.78V 到 1.82V 之间
- VCAP / VCAP_1 / VCAP_2：在 STM32H7 上通常是 1.2V

如果任何一条电源轨不对：
- 电压不对 → 稳压器配置错误，或反馈电阻不对
- 电压正确但带载后跌落 → 稳压器供不出所需的电流
- 振荡 → 稳压器补偿不对（电容的容值、位置）

电源正确之前不要继续。

## 第 2 步：MCU 心跳

写出以已知频率翻转一个 GPIO 的最小固件。除了必需的外设，不要使能任何其他外设。

```
/cortex-m write the smallest possible bring-up firmware for STM32F411RE (or whatever your MCU is) that toggles PB5 at 1 Hz. Use HSI as the clock source (no external crystal needed). Skip everything else.
```

烧录它。用示波器观察 PB5。你应该看到干净的 1 Hz 方波。

如果没有：
- MCU 没有运行：电源、复位或启动模式的问题
- MCU 在运行但 GPIO 没有翻转：外设时钟、GPIO 模式配置，或引脚不对
- GPIO 在翻转但频率不对：时钟不是你以为的那个频率

这是 bring-up 中最常见的故障点。不要跳过示波器验证。

## 第 3 步：时钟

心跳在 HSI（内部 RC，约 16 MHz）上工作之后，启用外部晶振：

```
/cortex-m extend the bring-up firmware to enable HSE (8 MHz external crystal) and configure the PLL for 100 MHz system clock. Verify SystemCoreClock matches.
```

关键在于：使能 PLL 之后，固件必须等到 PLL_RDY 置位再切换时钟源。否则切换会悄无声息地失败，你仍然运行在 HSI 上。

```c
// Enable HSE
RCC->CR |= RCC_CR_HSEON;
while (!(RCC->CR & RCC_CR_HSERDY));  // Wait for HSE stable

// Configure PLL: HSE 8 MHz × 100 / 4 / 2 = 100 MHz
RCC->PLLCFGR = (8 << 0)                  // PLLM = 8
             | (200 << 6)                // PLLN = 200
             | (0 << 16)                 // PLLP = 0 (divider = 2)
             | (RCC_PLLCFGR_PLLSRC_HSE); // Source = HSE

// Enable PLL
RCC->CR |= RCC_CR_PLLON;
while (!(RCC->CR & RCC_CR_PLLRDY));

// Set flash latency for 100 MHz (3 wait states)
FLASH->ACR = FLASH_ACR_LATENCY_3WS | FLASH_ACR_PRFTEN;

// Switch to PLL as system clock
RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL);
```

再次用示波器观察 PB5 来验证：它现在应该以不同的频率翻转（因为延时是按 HSI 调的）。

如果 PLL 不起振：通常是晶振没有振荡。用示波器观察 OSC_IN，应该是 8 MHz、约 1 Vpp 的正弦波。

## 第 4 步：调试接口

经过入门路径的步骤，OpenOCD 应该已经可以工作。如果你的定制电路板使用非标准的 SWD 引脚排列，确认 SWCLK + SWDIO 到 MCU 的连通性。

bring-up 中常见的 SWD 问题：
- 没有引出 SWO 引脚：无法获得 ITM trace。计划在下一版中加上。
- SWD 线上的串联电阻太大：可能劣化信号。标准值是 22Ω。
- SWCLK + SWDIO 所在的连接器接触抖动：把连接固定好。

## 第 5 步：控制台

你需要一路 UART 输出，这样从这里开始就可以用 printf 调试。这是继示波器之后最有用的 bring-up 工具。

```
/comm-bus add UART2 at 115200 8N1 to my STM32F411RE bring-up firmware. Use PA2 (TX) and PA3 (RX). Make printf go to UART2 via _write retarget.
```

预期输出：
- APB1 上 USART2 的初始化，波特率 115200
- `_write` 系统调用的实现，循环执行 `USART2->DR = c; while (!(USART2->SR & USART_SR_TXE));`
- 关于关闭缓冲的说明（在 main 中调用 `setvbuf(stdout, NULL, _IONBF, 0);`）

接上一个 3.3V 逻辑电平的 USB-UART 适配器（FTDI、CP2102、CH340）。把适配器的 RX 接到 MCU 的 PA2。以 115200 打开一个终端。

```c
printf("Bring-up firmware v0.1\r\n");
printf("System clock: %lu Hz\r\n", SystemCoreClock);
```

你应该在终端中看到这些输出。如果没有：

- 波特率不对：核对 USART_BRR 的计算
- 引脚的复用功能不对：STM32F4 的 USART2 需要 AF7
- TX 引脚不在复用功能模式：检查该引脚的 GPIO MODER

## 第 6 步：一次一个外设

现在逐个启用外设。按关键程度排序：

1. **外部晶振 RTC**（如果有）：提供计时
2. **外部 Flash**（如果有）：提供存储
3. **传感器**：通常是 I2C 或 SPI
4. **射频 / 通信**：通常是 SPI 或 UART
5. **执行器 / 输出**：PWM、DAC

对每一个：

```
/comm-bus bring up I2C1 on PB6 (SCL) + PB7 (SDA) at 400 kHz for an LSM6DSO IMU at address 0x6B. Just verify WHOAMI returns 0x6C.
```

然后确认读取 WHOAMI 返回了预期的值：

```c
uint8_t whoami;
i2c_read_reg(LSM6DSO_ADDR, LSM6DSO_WHO_AM_I_REG, &whoami, 1);
printf("LSM6DSO WHO_AM_I: 0x%02X (expected 0x6C)\r\n", whoami);
```

如果读到 0xFF：从设备没有响应。按 `/debug-embedded` 给出的诊断树逐项排查。

如果读到错误的值：地址不对，或者你不小心把芯片配置进了某种会改变 WHO_AM_I 的模式。

如果读到 0x6C：成功。继续下一个外设。

## 第 7 步：bring-up 报告

所有外设都报告正常之后，写一份 bring-up 报告。它不只是走流程：它记录了你测试了什么、什么能用、什么不能用，以及什么让你感到意外。

```
Board: SensorNode rev A, S/N 001
Date: 2026-05-23
Engineer: <name>

Power rails:
  - 3.3V at MCU VDD: 3.31V ✓
  - 1.8V at sensor VCC: 1.79V ✓

Clock:
  - HSE 8 MHz: oscillates correctly, ~1.1 Vpp on OSC_IN ✓
  - PLL at 100 MHz: verified via toggle rate ✓

Debug:
  - SWD connection reliable ✓
  - SWO pin broken out — pending for next rev (open in this rev)

Console:
  - UART2 at 115200 baud working, printf retargeted ✓

Peripherals:
  - LSM6DSO IMU on I2C1 @ 0x6B: WHO_AM_I = 0x6C ✓
  - W25Q128 SPI flash on SPI1: JEDEC ID = 0xEF4018 ✓
  - SX1262 LoRa radio on SPI2: status reg read 0x12 (unexpected — investigate)

Open items:
  - Add SWO breakout in rev B
  - SX1262 status reg returning 0x12 — possibly held in reset; verify NRST line
```

## 你学到了什么

- bring-up 的顺序很重要；不按顺序做，会让硬件 bug 伪装成软件 bug
- 电源 → 心跳 → 时钟 → 调试 → 控制台 → 外设，是稳妥的顺序
- 每一步都用示波器验证，能在问题叠加之前把它们抓出来
- bring-up 就是迭代：动手、测量、判断、下一步
- LibreEmbed 中的代理为帮助你而做了调校：它们会询问硬件细节，而不是凭空编造

## 常见的坑

1. **Flash 延迟（latency）与更高的时钟不匹配** → MCU 能运行，但对 Flash 的访问会随机失败。症状：切换到 PLL 之后出现 hard fault。
2. **电路板上没有连接 VBAT** → 某些外设（RTC）会莫名其妙地失效。用示波器观察 VBAT。
3. **晶振负载电容不对** → 晶振不起振，或者起振后漂移。按数据手册的推荐值匹配，通常是 18-22 pF。
4. **I2C 缺少上拉电阻** → 总线悬空；读到的是随机数据，而不是 0xFF。加上外部 4.7 kΩ 上拉电阻。
5. **引脚冲突** → 两个外设争用同一个引脚。STM32CubeMX 或仔细的原理图评审可以发现这个问题；在 bring-up 中，它表现为一个外设只有在另一个被禁用时才能工作。

## 下一步：[高级：交付能在现场存活的固件](advanced.zh-CN.md)

你已经完成了电路板的 bring-up。下一步：交付能在现场存活一年的固件：不会让设备变砖的 OTA 升级、能捕获真实故障的看门狗模式、固件的 CI/CD、长期支持模式。
