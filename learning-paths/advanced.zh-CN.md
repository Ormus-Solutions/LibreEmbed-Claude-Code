# 高级：交付能在现场存活的固件

[English](advanced.md) | 简体中文

你的固件在实验台上能工作。你可以烧录它、调试它、演示它。但除非从第一天起就为存活而设计，否则这一切在真实环境中遇到真实用户时都撑不住。这条路径讲的是这样一些模式：它们把能够交付的固件，与带着现场投诉退回工程部门的固件区分开来。

## 你将学到什么

- 不会让设备变砖的 OTA 升级模式
- 能捕获真实故障（而不只是完全卡死）的看门狗 + 恢复模式
- 固件的 CI/CD：自动化的构建、测试和发布
- 长期支持：版本管理、弃用、多固件部署
- 来自量产设备的遥测 + 崩溃上报
- 现场调试：在一台你无法亲手接触的设备上诊断问题

## OTA 升级模式

### 双 bank Flash

参考架构：

```
Flash layout:
  0x0800_0000 — 0x0801_FFFF  Bootloader (128 KB)
  0x0802_0000 — 0x080F_FFFF  Slot A (firmware bank 1, 896 KB)
  0x0810_0000 — 0x081F_FFFF  Slot B (firmware bank 2, 896 KB)
  0x0820_0000 — 0x0820_FFFF  Persistent state (which slot is active, signatures, etc.)
```

升级流程：
1. 设备当前从 Slot A 运行
2. Bootloader 在持久化状态中记录“active slot = A”
3. 应用程序把新固件下载到 Slot B
4. 应用程序向持久化状态写入“active slot = B (pending)”
5. 应用程序校验 Slot B 的签名
6. 应用程序复位设备
7. Bootloader 读取持久化状态，发现 Slot B 处于 pending，于是验证 Slot B
8. Bootloader 把 Slot B 标记为已提交，并执行 Slot B
9. 新固件运行；如果它干净地启动并在 N 秒内报到，就被认为是好的
10. 如果新固件没有报到：Bootloader 在下次复位时回退到 Slot A

这就是**带回滚的 A/B** 模式。用户无法通过打断升级让设备变砖：总有一份此前已知良好的固件可以回退。

### 实现概要

使用 `/bootloader` 代理：

```
/bootloader design A/B firmware update for STM32F411RE with 1 MB Flash, using the persistent state pattern above. Include rollback on first-boot failure detection.
```

预期输出：
- Bootloader + Slot A + Slot B 的链接脚本（各自有不同的内存基地址）
- Bootloader 的 main：读取持久化状态，校验活动 slot 的签名，跳转到应用程序
- 应用程序：下载新固件、校验、写入持久化状态、复位
- 首次启动检测：持久化状态中有一个“试运行”标志；如果应用程序没有在 N 秒内清除它，Bootloader 会在下次启动时回退

### 密码学签名

绝不接受未签名的固件。Bootloader 必须在执行固件之前校验固件签名。

最低要求：SHA-256 哈希 + ECDSA 签名（P-256）。

构建流水线：
1. 把固件编译为 .bin
2. 计算 SHA-256 哈希
3. 用厂商私钥对哈希签名（私钥离线保存，放在 HSM 或 YubiKey 中）
4. 把签名 + manifest 加在固件二进制文件的前面
5. Bootloader 用固定在其中的厂商公钥校验签名

校验一侧使用 mbedTLS 或 libtomcrypt。

## 看门狗 + 恢复模式

模式的层级：

### 模式 1：心跳看门狗（入门路径已讲）

已经讲过：低优先级任务每 N ms 喂一次 IWDG。

### 模式 2：按任务汇总健康状态（进阶路径已讲）

每个任务上报心跳；只有当所有心跳都是最近的，中央看门狗任务才喂狗。

### 模式 3：欠压 + 看门狗协同

```c
// On boot
if (RCC->CSR & RCC_CSR_WWDGRSTF) {
    log_event("Watchdog reset");
    record_crash_metadata();
}
if (RCC->CSR & RCC_CSR_IWDGRSTF) {
    log_event("Independent watchdog reset");
    record_crash_metadata();
}
if (RCC->CSR & RCC_CSR_BORRSTF) {
    log_event("Brownout reset");
}
RCC->CSR |= RCC_CSR_RMVF;  // Clear flags
```

Bootloader 记录上一次复位的原因。如果现场频繁出现看门狗复位，说明你有一个真实的问题。如果频繁出现欠压，说明电源的容量不足。

### 模式 4：由看门狗触发的固件回退

把 OTA 与看门狗结合起来：如果新固件在 5 分钟内造成 3 次看门狗复位，Bootloader 就回退到上一版固件。这能抓住实验室 QA 漏掉的固件 bug。

## 固件的 CI/CD

### 构建流水线

```yaml
# GitHub Actions example
name: firmware-ci
on: [push, pull_request]
jobs:
  build:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v4
      - name: Install ARM toolchain
        run: |
          sudo apt update
          sudo apt install gcc-arm-none-eabi
      - name: Build
        run: make BUILD_TYPE=release
      - name: Lint
        run: make lint
      - name: Unit tests (host)
        run: make test-host
      - name: Build size check
        run: |
          arm-none-eabi-size build/firmware.elf
          # Fail if .text exceeds 80% of flash
      - name: Upload artifacts
        uses: actions/upload-artifact@v4
        with:
          name: firmware
          path: build/firmware.bin
```

### 主机端单元测试

嵌入式代码可以在主机上用 Unity、Ceedling 或 cmocka 测试，硬件部分用 mock 代替。适用于：

- 纯逻辑（状态机、解析器、校验器）
- 协议实现（CBOR 解析器、数据包成帧）
- 算法代码（滤波、传感器融合）

不能在主机上测试的内容：
- 任何涉及真实硬件外设的代码
- 依赖时序的代码
- DMA + cache 的交互

这些需要目标板上的测试（见下文第 3 步）。

### 硬件在环（HIL）测试

HIL 测试台是一套治具，包括：
- 目标板
- 一个测试控制器（Raspberry Pi 或另一颗 MCU）
- 把外设回环（UART RX↔TX、SPI master↔slave），用于回显测试
- 模拟传感器（用 DAC 输出冒充传感器电压）
- 以程序控制的方式给目标板断电再上电

CI 在每个 PR 上运行一小组快速的 HIL 测试；完整的 HIL 测试集每晚运行。

### 发布流水线

1. 给一个提交打上 `v1.2.3` 标签
2. CI 构建固件，并用发布密钥（与开发密钥分开）签名
3. CI 上传到发布产物的存储（S3、GitHub Releases 等）
4. 发布负责人把它推进到金丝雀阶段（1% 的设备）
5. 观察金丝雀 N 小时；指标显示没有回归
6. 发布负责人把它推进到分阶段发布（在数天内依次 10%、50%、100%）
7. 任何在升级后崩溃的设备都会自动回退到上一个版本

## 长期支持

### 版本管理

使用 semver：`MAJOR.MINOR.PATCH`。把它固化到固件中：

```c
#define FW_VERSION_MAJOR 1
#define FW_VERSION_MINOR 4
#define FW_VERSION_PATCH 2

const char *fw_version_string(void) {
    static char s[16];
    snprintf(s, sizeof(s), "%d.%d.%d",
             FW_VERSION_MAJOR, FW_VERSION_MINOR, FW_VERSION_PATCH);
    return s;
}
```

每次设备报到时都上报版本。云端知道每台设备运行的是哪个版本。这对诊断和发布管理很有用。

### 多固件部署

如果你有多个 SKU（不同的传感器、不同的市场），按 SKU 管理版本：

```c
#define FW_SKU "sensor-node-eu"
```

云端的 OTA manifest 可以按 SKU 分发升级。不要把欧盟版固件发给美国的设备。

### 弃用

当你要去掉一个功能时：公告、弃用、移除。不要让用户措手不及。

```c
#if FW_VERSION_MAJOR < 2
// Old API still available
#endif

#if FW_VERSION_MAJOR >= 2
// New API
#endif
```

已弃用的 API 继续可用 6 到 12 个月，给用户留出迁移的时间。硬性移除只在主版本号升级时进行。

## 遥测 + 崩溃上报

### 应该记录什么

- 启动（附带复位原因）
- 看门狗复位（附带各任务最后的心跳状态）
- hard fault（附带 PC、LR、故障状态寄存器）
- 外设错误（I2C bus-off、UART overrun 等）
- OTA 事件（下载开始、完成、已校验、已应用）
- 电池电量（如果适用）

以较低的频率汇总到云端（每小时一次，或在出错时）。

### 不应该记录什么

- 用户数据
- 传感器读数（它们走数据流水线，不走遥测流水线）
- 任何需要用户明确同意的内容

### 崩溃上报

当设备崩溃（hard fault、未处理的异常）时，故障处理函数应该：

1. 把 PC、LR、SP、故障状态保存到持久化存储（RTC 备份寄存器，或 Flash 扇区）
2. 复位

启动时：
1. Bootloader / 应用程序检查持久化的崩溃数据
2. 如果存在，发送到云端遥测
3. 清除

`/debug-embedded` 中的代理可以帮你编写故障处理函数。STM32 ARM Cortex-M 有文档完善的模式。

## 现场调试

当设备在现场行为异常时，你无法实际接触到它。可用的工具：

- **遥测日志**：设备一直在做什么
- **远程调整日志级别**：下发命令让设备暂时把日志级别设为 DEBUG
- **远程获取崩溃转储**：请求设备最近一次的崩溃转储
- **按需 coredump**：很少用到，但用于关键 bug：请求一份完整的内存快照

从第一天起就把这些做进固件。出了问题之后再加，比一开始就为它们做设计更难。

### 现场调试工作流

```
Customer: "My device stopped working at 14:00 UTC yesterday."

You:
1. Pull device telemetry from cloud
2. Find logs from 13:55 - 14:05 UTC
3. Identify last event before silence (often a watchdog reset followed by a crash dump)
4. Read the crash dump's PC + LR → identify which function crashed
5. Reproduce in lab if possible
6. Fix, queue for next release
```

只有当遥测 + 崩溃上报 + 日志获取都已做进固件时，这套工作流才行得通。尽早把它们做出来。

## 你学到了什么

- 固件升级需要密码学校验 + 回滚
- 设计得当的看门狗能捕获的不只是完全卡死
- 嵌入式的 CI/CD 与任何其他软件的 CI/CD 看起来一样，只是多了针对目标板的测试台
- 长期支持需要版本管理 + 按 SKU 的 manifest + 弃用纪律
- 遥测 + 崩溃上报是第一天就要有的功能，而不是“以后再加”
- 现场调试靠的是设计，不是英雄主义

## 仍然困难的部分

这套插件不能取代以下方面的深厚专业知识：

- 安全认证（IEC 61508、DO-178C、ISO 26262）：见 `/safety` 插件和专门的行业资料
- 合规 + 法规（FCC、CE、各地区的准入认证）
- 生产测试治具 + 产品测试
- 供应链（元器件采购、第二供应源、停产管理）

这些都是完整的学科。这套插件中的代理帮你编写固件；它们不能帮你把产品交付出去。要做到这一点，你需要在具体领域有经验的人。

## 接下来往哪走

- **回馈贡献**：真实开发板的示例 + 完整做出来的 HIL 测试台原理图，对新人来说十分宝贵。见 [CONTRIBUTING.md](../CONTRIBUTING.md)。
- **深化特定插件**：这套插件包有 15 个插件；深度不一。[CHANGELOG.md](../CHANGELOG.md) 中的成熟度矩阵记录了哪些插件的深度已经完整，哪些还需要打磨。
- **搭配其他 Libre-X-Claude-Code 仓库**：
  - [LibreUIUX-Claude-Code](https://github.com/HermeticOrmus/LibreUIUX-Claude-Code)：当你的嵌入式产品有配套的移动端或 Web UI 时
  - [LibreGEO-Claude-Code](https://github.com/HermeticOrmus/LibreGEO-Claude-Code)：当你产品的营销网站需要在 AI 搜索中获得排名时
