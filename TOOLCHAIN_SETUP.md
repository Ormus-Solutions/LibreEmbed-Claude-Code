# Toolchain setup for STM32G4 firmware

Checked 2026-12-24. Installed and tested on the Mac only. The other platforms' package names and downloads were
looked up but not tried.

## What is needed

| Tool | Version | Why |
|---|---|---|
| Arm GNU Toolchain (`arm-none-eabi`) | **14.3.rel1, the same everywhere** | Compiler, linker, GDB |
| CMake | 3.25 or newer | Build system with presets |
| Ninja | 1.11 or newer | Runs the build |
| Python | 3.10 or newer | Helper scripts and the safety hook. The hook also runs on 3.9 |
| Git | Any recent | Source control |
| A normal C compiler | Any recent | Runs unit tests on the computer |
| `dfu-util` | 0.11 | Flashing over USB |
| cppcheck | Optional | Static analysis |
| STM32CubeProgrammer | 2.23 or newer | ST's own flashing tool, also over USB |

**Why 14.3.rel1:** Arm publishes it for all four platforms. Homebrew and winget only offer other versions, so install
this one from Arm directly.

Arm GCC downloads. All start with
`https://gitlab.arm.com/api/v4/projects/tooling%2Fgnu-toolchains-for-arm/packages/generic/gnu-toolchain/14.3.rel1/`

| Platform | File | SHA-256 |
|---|---|---|
| macOS arm64 | `arm-gnu-toolchain-14.3.rel1-darwin-arm64-arm-none-eabi.tar.xz` | `30f4d08b219190a37cded6aa796f4549504902c53cfc3c7e044a8490b6eba1f7` |
| Windows x86_64 | `arm-gnu-toolchain-14.3.rel1-mingw-w64-x86_64-arm-none-eabi.zip` | `864c0c8815857d68a1bbba2e5e2782255bb922845c71c97636004a3d74f60986` |
| Linux x86_64 | `arm-gnu-toolchain-14.3.rel1-x86_64-arm-none-eabi.tar.xz` | `8f6903f8ceb084d9227b9ef991490413014d991874a1e34074443c2a72b14dbd` |
| Linux arm64 | `arm-gnu-toolchain-14.3.rel1-aarch64-arm-none-eabi.tar.xz` | `2d465847eb1d05f876270494f51034de9ace9abe87a4222d079f3360240184d3` |

## macOS (Apple Silicon)

```bash
xcode-select --install        # C compiler and Git; skip if already installed
brew install cmake ninja dfu-util cppcheck
```

```bash
V=14.3.rel1; F=arm-gnu-toolchain-$V-darwin-arm64-arm-none-eabi
mkdir -p ~/toolchains && cd ~/toolchains
curl -fLO "https://gitlab.arm.com/api/v4/projects/tooling%2Fgnu-toolchains-for-arm/packages/generic/gnu-toolchain/$V/$F.tar.xz"
shasum -a 256 $F.tar.xz       # compare with the table
tar -xJf $F.tar.xz && rm $F.tar.xz
echo "export PATH=\"\$HOME/toolchains/$F/bin:\$PATH\"" >> ~/.zshrc
```

The system Python is 3.9. For the scripts that need 3.10: `brew install python@3.13`.

## Windows (x86_64)

In PowerShell:

```powershell
winget install Kitware.CMake Ninja-build.Ninja Git.Git Python.Python.3.13 MSYS2.MSYS2
C:\msys64\usr\bin\pacman -S --noconfirm mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cppcheck
```

1. Download the Arm GCC zip from the table and check it with `Get-FileHash <file>`.
2. Unpack it to a short path without spaces, such as `C:\toolchains`.
3. Add its `bin` folder and `C:\msys64\ucrt64\bin` to your user `Path`.
4. Install STM32CubeProgrammer. It also installs the USB driver for flashing, so `dfu-util` is not needed.

Git for Windows matters twice: Claude Code's hooks run through its Bash. In Python's installer, make sure `python` works in
a new terminal. The `python3` that comes with Windows only opens the Microsoft Store.

## Linux (x86_64 and arm64)

Ubuntu 24.04 or Debian 12 and newer:

```bash
sudo apt install build-essential cmake ninja-build git python3 dfu-util cppcheck xz-utils curl
```

```bash
V=14.3.rel1; F=arm-gnu-toolchain-$V-$(uname -m)-arm-none-eabi   # x86_64 or aarch64
mkdir -p ~/toolchains && cd ~/toolchains
curl -fLO "https://gitlab.arm.com/api/v4/projects/tooling%2Fgnu-toolchains-for-arm/packages/generic/gnu-toolchain/$V/$F.tar.xz"
sha256sum $F.tar.xz           # compare with the table
tar -xJf $F.tar.xz && rm $F.tar.xz
echo "export PATH=\"\$HOME/toolchains/$F/bin:\$PATH\"" >> ~/.bashrc
```

Allow USB flashing without `sudo` (`0483:df11` is ST's USB bootloader):

```bash
echo 'SUBSYSTEM=="usb", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="df11", MODE="0660", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/70-stm32-dfu.rules
sudo udevadm control --reload-rules
```

## STM32CubeProgrammer

Download it from [st.com](https://www.st.com/en/development-tools/stm32cubeprog.html). ST asks you to accept a licence, so install it yourself.

- **macOS:** version 2.23 is the first that runs natively on Apple Silicon.
- **Linux arm64:** ST announced a package for Raspberry Pi OS and Ubuntu from version 2.23. Check the release note; otherwise use `dfu-util`.
- Never use it to change option bytes or read protection, or to mass-erase.

ST's list: [system requirements for 2.23](https://dev.st.com/stm32cube-docs/prog/2.23.0/en/docs/markup/CubeProg_How_To_Start/CubeProg_System_Requirements.html).

## Check the installation

```bash
arm-none-eabi-gcc --version   # must say 14.3.Rel1
cmake --version && ninja --version && python3 --version
```

On Windows, use `python --version`.

## Installed on this Mac, 2026-12-24

CMake 4.5.2, Ninja 1.13.2, dfu-util 0.11, cppcheck 2.23.0, and Arm GCC 14.3.rel1 in `~/toolchains` (checksum matched).
Not installed: Python 3.10 or newer, STM32CubeProgrammer.
