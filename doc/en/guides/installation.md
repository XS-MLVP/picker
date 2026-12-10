# Install Picker

To try the code in a checkout or pull request, build Picker **from that checkout**. `pip install uc-picker` installs the published release, which can have a different build system. If you want the released version instead, see [Install with pip](#install-with-pip).

## Prepare the tools

| Tool | Requirement or purpose |
| --- | --- |
| C++ compiler | C++20 support, such as GCC 11 or newer |
| CMake 3.20+, GNU Make, Git | Build Picker itself and fetch its dependencies |
| Ninja 1.10+ | Build exported projects |
| Python and development headers | Build Python extensions; use the same Python environment for compilation and execution |
| SWIG | 4.2 or newer, for language bindings |
| Verilator | 5.020 or newer, to compile RTL |
| bison, flex, gperf | Build supporting tools |
| zlib and lz4 development packages | Compression dependencies |

For the Python adder on **Ubuntu 24.04 or 26.04**, install the development packages and the prebuilt simulator:

```sh
sudo apt update
sudo apt install ca-certificates build-essential cmake git ninja-build pkgconf python3-dev python3-venv \
    swig verilator bison flex gperf zlib1g-dev liblz4-dev
```

On other distributions, check the versions below. If your package manager provides an older version, use the [Verilator installation guide](https://verilator.org/guide/latest/install.html) or the [SWIG download page](https://www.swig.org/download.html).

```sh
c++ --version
cmake --version
ninja --version
python3 --version
swig -version
verilator --version
```

On macOS, install the tools with Homebrew:

```sh
brew install cmake ninja pkgconf python3 swig verilator zlib lz4
```

## Build and install

If you already have the checkout you want to test, start in its root directory and skip the clone. Otherwise:

```sh
git clone https://github.com/XS-MLVP/picker.git
cd picker
```

From the repository root:

```sh
python3 -m venv .venv
. .venv/bin/activate
make init
make install NPROC=2 BUILD_XSPCOMM_SWIG=python \
    ARGS="-DCMAKE_INSTALL_PREFIX=$HOME/.local/picker"
export PATH="$HOME/.local/picker/bin:$PATH"
```

`make init` downloads the source dependencies. `make install` builds Picker and its Python runtime, then installs both under `$HOME/.local/picker` without `sudo`. `NPROC=2` limits compilation to two jobs; use `1` if the compiler is killed for lack of memory. Keep the `PATH` setting in the terminal where you try the tutorial.

For use within the source directory, replace `make install` with `make build` and run commands through `./build/bin/picker`.

## Check the installation

```sh
command -v picker
picker --version
picker --check
```

For the install command above, `command -v picker` should point to `$HOME/.local/picker/bin/picker`. Look for `[OK ]` beside `Template path` and `Support Python`. Missing Java or other unused bindings are fine. `--check` checks Picker's files; `verilator --version` and `ninja --version` check the external tools.

Next, export and run the [adder tutorial](../tutorials/first-dut.md) to check the full compilation and simulation process.

## Install with pip

Install the published version in a Python 3.11+ virtual environment:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install uc-picker
python -m pip check
picker --version
```

Pip installs the tools declared by that release, including `uc-xcomm` and SWIG. For Ninja-based exports, check `ninja --version`; if it is missing, run `python -m pip install 'ninja>=1.10'` in the active environment. Release wheels cover CPython
3.11–3.14 on Linux x86-64 (GLIBC 2.17 or newer) and ARM64 (`aarch64`, GLIBC 2.28
or newer).
GNU Make, the C++ compiler and the simulator remain system dependencies.
For other environments, use a matching native archive or build from source.

Ubuntu 26.04 LTS defaults to Python 3.14. When migrating, install `python3-venv`
and `python3-dev`, create a fresh venv with the target interpreter, reinstall
dependencies, and regenerate and rebuild existing Python DUTs. A separate
Python 3.13 installation needs its own venv and matching development headers.

## Use a release package

[GitHub Releases](https://github.com/XS-MLVP/picker/releases) provides Linux AppImages, installation archives, and Python wheels. Choose a file for the operating system and machine architecture. Picker wheels use `py3-none`; the accompanying `uc-xcomm` wheel also matches the Python minor version.

For an AppImage, make the downloaded file executable and run it. For an installation archive, extract the full directory and add its `bin` directory to `PATH`. Templates and runtime resources are located through the installation tree, so keep them together when distributing it.

To install wheels, put Picker and the dependency wheels listed in the release notes into `wheels/`, then run:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install --no-index --find-links=wheels uc-picker
python -m pip check
picker --check
```

For offline installation, include wheels for `uc-xcomm>=2.0,<3`, `swig>=4.2.1,<5` and `ninja>=1.10` in `wheels/`. Building a new model also requires GNU Make, a simulator and a C++ compiler.

## Build wheels locally

From a source directory where you have run `make init`:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install build
make wheel PYTHON="$VIRTUAL_ENV/bin/python"
python -m pip install --find-links=dist uc-picker
python -m pip check
```

The wheels are written to `dist/`. Picker wheels can be reused across supported Python minor versions on the same platform. The accompanying `uc-xcomm` wheel must match the target interpreter. Pip obtains SWIG and Ninja separately when installing from `dist/`.
