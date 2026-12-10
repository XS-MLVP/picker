# 安装 Picker

如果你想试手里的代码或某个 PR，**从这份源码编译 Picker**。`pip install uc-picker` 安装的是已发布版本，构建方式可能与当前分支不同。只想安装发行版时，请看本页的「使用 pip 安装」。

## 准备工具

| 工具 | 要求或用途 |
| --- | --- |
| C++ 编译器 | 支持 C++20，例如 GCC 11 或更新版本 |
| CMake 3.20+、GNU Make、Git | 编译 Picker 本身并获取依赖 |
| Ninja 1.10+ | 编译导出的工程 |
| Python 和开发头文件 | 构建 Python 扩展；编译和运行使用同一个 Python 环境 |
| SWIG | 4.2 或更新版本，用于生成语言绑定 |
| Verilator | 5.020 或更新版本，用于编译 RTL |
| bison、flex、gperf | 编译依赖工具 |
| zlib、lz4 开发包 | 压缩库依赖 |

在 **Ubuntu 24.04 或 26.04** 上跑 Python 加法器，可以直接安装开发包和编译好的仿真器：

```sh
sudo apt update
sudo apt install ca-certificates build-essential cmake git ninja-build pkgconf python3-dev python3-venv \
    swig verilator bison flex gperf zlib1g-dev liblz4-dev
```

在其他发行版上，请核对下面的版本。如果系统软件源提供的版本太旧，见 [Verilator 安装指南](https://verilator.org/guide/latest/install.html)和 [SWIG 下载页](https://www.swig.org/download.html)。

```sh
c++ --version
cmake --version
ninja --version
python3 --version
swig -version
verilator --version
```

macOS 可以用 Homebrew 安装工具：

```sh
brew install cmake ninja pkgconf python3 swig verilator zlib lz4
```

## 编译并安装

如果已经有要测试的源码，请进入它的根目录，跳过克隆。否则先执行：

```sh
git clone https://github.com/XS-MLVP/picker.git
cd picker
```

在仓库根目录执行：

```sh
python3 -m venv .venv
. .venv/bin/activate
make init
make install NPROC=2 BUILD_XSPCOMM_SWIG=python \
    ARGS="-DCMAKE_INSTALL_PREFIX=$HOME/.local/picker"
export PATH="$HOME/.local/picker/bin:$PATH"
```

`make init` 下载源码依赖。`make install` 编译 Picker 和 Python 运行库，然后把它们安装到 `$HOME/.local/picker`，不需要 `sudo`。`NPROC=2` 表示同时编译两个任务；如果内存不足导致编译器被终止，可改为 `1`。运行教程时请保留这个终端的 `PATH` 设置。

只在源码目录使用时，可以将 `make install` 换成 `make build`，随后通过 `./build/bin/picker` 执行命令。

## 检查安装

```sh
command -v picker
picker --version
picker --check
```

按上述命令安装后，`command -v picker` 应指向 `$HOME/.local/picker/bin/picker`。查看 `Template path` 和 `Support Python` 前面是否有 `[OK ]`。缺少 Java 等没用到的绑定不影响本教程。`--check` 检查 Picker 自带的文件；外部工具用 `verilator --version` 和 `ninja --version` 检查。

接下来按[加法器教程](../tutorials/first-dut.md)导出并运行一个模型，检查整个编译和仿真过程。

## 使用 pip 安装

在 Python 3.11+ 虚拟环境中安装已发布版本：

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install uc-picker
python -m pip check
picker --version
```

pip 会按该发行版的声明安装 `uc-xcomm`、SWIG 等依赖。构建 Ninja 工程前运行 `ninja --version`；若找不到命令，在当前虚拟环境执行 `python -m pip install 'ninja>=1.10'`。发行 wheel 覆盖 CPython 3.11–3.14。Linux x86-64
要求 GLIBC 2.17 或更新，ARM64（`aarch64`）要求 GLIBC 2.28 或更新。
GNU Make、C++ 编译器和仿真器由系统提供。
其他环境可使用匹配的原生压缩包或从源码构建。

Ubuntu 26.04 LTS 默认使用 Python 3.14。迁移时安装 `python3-venv` 和 `python3-dev`，
用目标解释器新建虚拟环境并重新安装依赖，然后重新导出和编译已有的 Python DUT。
使用单独安装的 Python 3.13 时，虚拟环境与开发头文件也要对应 3.13。

## 使用发行包

[GitHub Releases](https://github.com/XS-MLVP/picker/releases) 提供 Linux AppImage、安装目录压缩包和 Python wheel。按操作系统和主机架构选择文件；Picker wheel 使用 `py3-none`，配套的 `uc-xcomm` wheel 还需匹配 Python 小版本。

使用 AppImage 时，赋予下载文件执行权限后运行。使用安装目录压缩包时，完整解压并将其中的 `bin` 加入 `PATH`。模板和运行资源通过安装目录定位，分发时一起保留。

安装 wheel 时，将 Picker 和发行说明中列出的配套依赖 wheel 放入 `wheels/`，再执行：

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install --no-index --find-links=wheels uc-picker
python -m pip check
picker --check
```

离线安装时，把 `uc-xcomm>=2.0,<3`、`swig>=4.2.1,<5` 和 `ninja>=1.10` 的 wheel 一起放入 `wheels/`。构建新模型还需要系统提供 GNU Make、仿真器和 C++ 编译器。

## 自行构建 wheel

在已执行 `make init` 的源码目录中运行：

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install build
make wheel PYTHON="$VIRTUAL_ENV/bin/python"
python -m pip install --find-links=dist uc-picker
python -m pip check
```

生成的 wheel 位于 `dist/`，其中 Picker wheel 可用于相同平台的受支持 Python 小版本，配套的 `uc-xcomm` wheel 仍须匹配目标解释器。使用 `dist/` 安装时，pip 会另行下载 SWIG 和 Ninja。
