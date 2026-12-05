# 发行维护

Picker 的版本来自 `vX.Y.Z` 标签。PR 上的 `release:patch`、`release:minor` 或 `release:major` 标签决定合并后的版本增量。

## 自动发布流程

1. PR 通过版本检查和相关构建后，合并到 `master`。
2. Version policy 创建版本标签，并触发 Tagged CI。
3. Tagged CI 构建、安装并验证该标签对应的 wheel 和原生产物。
4. Release Picker 等待源构建完成，最长 60 分钟；随后检查提交 SHA 和产物哈希，将产物发布到 GitHub Release。

正式标签对应 `master` 第一父链上的合并结果。等待本次标签创建完成后，再合并下一个发行 PR。仓库分支保护应将版本检查和相关构建设为必需状态。

## 维护依赖配置

| 配置 | 作用 |
| --- | --- |
| `pyproject.toml` | Python 包依赖范围 |
| `.build-config.yml` | CI 构建依赖的源码提交和工具配置 |
| `.github/workflows/ci.yml` | 开发构建和预览 wheel 配置 |
| Tagged CI | 为正式构建选择满足约束的已发布依赖 |

更新依赖后，重新构建并验证 wheel 和生成的 DUT。需要新依赖版本时，先完成该依赖的发布，再发布 Picker。

## 失败恢复

| 失败位置 | 操作 |
| --- | --- |
| Tagged CI 构建失败 | 修复构建环境后，对已有标签重跑 Tagged CI |
| 发布任务失败 | 使用成功的源 run ID 重跑 Release Picker |
| 版本标签创建 | 检查 Version policy 日志，使用其 manual bump 恢复 |

恢复过程中沿用已创建的标签，保留提交和产物的对应关系。

## 本地检查

```sh
python3 -m unittest discover -s test/release -v
bash scripts/build/verify-wheel.sh
```

wheel 检查需要 `dist/` 中有构建产物，也可通过 `PICKER_WHEEL_DIR` 和 `XCOMM_WHEEL_DIR` 指定目录。脚本在独立环境安装并检查包和接口。

有 Verilator 和匹配的 Python 开发头文件时，可用 `VERIFY_PYTHON=python3.14 VERIFY_PICKER_DUT=1 bash scripts/build/verify-wheel.sh` 在同一个虚拟环境里编译并运行 wheel 生成的 DUT。

发行产物先发布到 GitHub Releases，已验证的 Python wheel 随后发布到 PyPI。文档 CI 的站点和 Wiki 预览可从构建 artifacts 下载，见[文档维护](documentation.md)。

## Python 分发包与 PyPI 配置

分发包名为 `uc-picker`，命令仍是 `picker`，依赖 `uc-xcomm>=2.0,<3` 和 `swig>=4.2.1,<5`。
先发布 `uc-xcomm`；Tagged CI 选择在 GitHub 已发行、且 PyPI 上有 CPython 3.11–3.14 双架构 wheel 的兼容稳定版本。
开发 CI 的原生构建使用固定的 xcomm 源码提交，wheel 安装检查使用 PyPI 已发布的依赖。

每种架构在固定的 manylinux 2.28 镜像中构建一份 wheel，采用通用 CPU 参数并**完全静态链接**，
包括 libc。x86-64 保留 `py3-none-manylinux_2_17_x86_64` 及等价的 `manylinux2014_x86_64`，
ARM64 使用 `py3-none-manylinux_2_28_aarch64`，与配套 xcomm 的最低基线一致。

PR CI（也可手动触发）复用同一份预览 wheel，在 Linux 双架构的 GLIBC 2.28 环境中，用
Python 3.12 和 3.14 安装、导入 xcomm 并检查 RTL 打包和 DUT 导出。两种架构还会在 Ubuntu 26.04
上使用预览 wheel 编译并运行 Verilator 加法器。原生构建用 Python 3.14 和指定的 Verilator 跑 CTest
和集成套件，x86-64 复用该次构建，对 Verilator 5.052 跑重点回归。

Tagged CI 继续在原有 GLIBC 基线上验证 Python 3.11–3.14 的 wheel 安装和导出，并在两种架构的
Ubuntu 26.04 上用正式 wheel 编译并运行 Verilator 加法器。原生发行构建通过 CTest 和集成套件后才打包。

`uc-xcomm` wheel 按 Python 小版本选择，原始 CMake 构建可编译 xcomm 绑定。
正式原生发行关闭所带 runtime 的 `XSPCOMM_NATIVE`。
AppImage 与原生压缩包保留现有架构和文件名。

在 [PyPI Publishing](https://pypi.org/manage/account/publishing/) 登记 pending GitHub publisher：

| 字段 | 值 |
| --- | --- |
| Project name | `uc-picker` |
| Owner | `XS-MLVP` |
| Repository | `picker` |
| Workflow filename | `release.yml` |
| Environment | `pypi` |

创建同名 GitHub 环境，允许从 `master` 发行。
