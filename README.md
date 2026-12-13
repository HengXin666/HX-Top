<p align="center">
  <img src="docs/images/banner.svg" alt="HX-Top: Linux 任务管理器, 一眼看出哪些进程要处理" width="100%">
</p>

<p align="center">
  <a href="https://github.com/HengXin666/HX-Top/actions/workflows/flatpak.yml"><img alt="flatpak" src="https://img.shields.io/github/actions/workflow/status/HengXin666/HX-Top/flatpak.yml?branch=main&style=flat-square&label=flatpak"></a>
  <a href="./LICENSE"><img alt="license" src="https://img.shields.io/badge/license-GPL--3.0--or--later-bc8cff?style=flat-square"></a>
  <img alt="Linux" src="https://img.shields.io/badge/Linux-%2Fproc%20%2B%20sysfs-ff88ff?style=flat-square&logo=linux&logoColor=white">
  <img alt="Rust 1.85+" src="https://img.shields.io/badge/Rust-1.85%2B-dea584?style=flat-square&logo=rust&logoColor=white">
  <img alt="GTK 4 / libadwaita" src="https://img.shields.io/badge/GTK%204-libadwaita%201.8-4a86cf?style=flat-square&logo=gtk&logoColor=white">
  <a href="https://github.com/nokyan/resources"><img alt="fork of Resources" src="https://img.shields.io/badge/fork%20of-nokyan%2Fresources-58c4ff?style=flat-square"></a>
</p>

<p align="center">
  <b>Linux 任务管理器, 回答三个问题: 哪些进程需要处理, 它是干什么的, 是谁启动的</b><br>
  问题清单 · 按来源归组 · 存储清理建议 · 给 Agent 的 JSON 命令行 · 没有常驻守护进程<br>
  <sub>A Linux task manager that shows which processes need handling, what each one is and who started it</sub>
</p>

<p align="center">
  <a href="#这是什么">这是什么</a> ·
  <a href="#截图">截图</a> ·
  <a href="#功能">功能</a> ·
  <a href="#给-agent-的命令行">命令行</a> ·
  <a href="#安装">安装</a> ·
  <a href="#性能">性能</a> ·
  <a href="#路线图">路线图</a> ·
  <a href="https://github.com/HengXin666/HX-Top/issues">反馈</a>
</p>

---

## 这是什么

本地同时跑着几个项目, 几个 Agent, 一堆 IDE 和终端时, 内存和交换常常被吃满; 普通的任务管理器只列出几百个 `node`, `java`, `python3`, 看不出哪个是 vite 开发服务器, 哪个是一个小时前就没人用的 Gradle 守护进程, 也看不出它们属于哪个仓库

HX-Top 从 [Resources](https://github.com/nokyan/resources) 分出来, 只沿用它读硬件数据的代码, 界面全部重写, 并多做三件事:

- **问题清单**: 直接列出值得处理的进程: 闲置却占着大量内存, 同一仓库里重复启动的, 一直在吃 CPU 的, 反复崩溃的
- **来源**: 顺着父进程链找到源头 (终端, IDE, Agent CLI, 容器, systemd unit), 再按工作目录归到 git 仓库或 Agent 工作树, 整组看, 整组结束
- **白话说明**: 常见进程 (vite, docusaurus, gradle, kotlin daemon, playwright, mihomo, qemu ...) 写明是什么, 能不能关, 关了会怎样

同样的数据也有 JSON 命令行, Agent 不用开界面就能查 "这个端口是谁占的", "我起的东西还剩哪些没关"

<p align="center"><img src="docs/screenshots/ui-v7/overview-dark.jpg" alt="总览: 看板娘 Topi 说现在怎么样, 处理器和显卡曲线, 内存交换显卡磁盘温度网络, 需要处理, 占用最多" width="88%"></p>
<p align="center"><sub>总览 (默认首页): 看板娘 Topi 的表情跟着最糟的状态走, 下面是实时曲线, 需要处理的问题和占用最多的来源</sub></p>

## 截图

界面是 HX-Top 自己的 v7 "HXLoLi sheet" 设计: 点阵底, 左边资料卡式侧栏, 内容在一张圆角纸面上, 粉色 #ff88ff 是唯一的强调色, 看板娘叫 Topi (トピ). 上游 Resources 的界面一个都没留

<table>
  <tr>
    <td width="50%"><img src="docs/screenshots/ui-v7/processes-dark.jpg" alt="进程: 按来源分组的树和详情"></td>
    <td width="50%"><img src="docs/screenshots/ui-v7/problems-dark.jpg" alt="问题清单: 闲置占内存, 重复运行, 一直很忙, 反复崩溃"></td>
  </tr>
  <tr>
    <td align="center"><sub>进程: 按来源, 按应用或平铺, 搜索也认端口, 右侧详情</sub></td>
    <td align="center"><sub>问题清单: 每条写明来源, 工作区, 占用和建议</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/ui-v7/storage-dark.jpg" alt="存储: 文件系统用量, 扫描, 可清理项"></td>
    <td width="50%"><img src="docs/screenshots/ui-v7/overview-light.jpg" alt="总览, 浅色"></td>
  </tr>
  <tr>
    <td align="center"><sub>存储: 每个文件系统的用量, 扫描后按规则列出可清理项</sub></td>
    <td align="center"><sub>总览, 浅色</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/ui-v7/kill-dark.jpg" alt="结束确认: 列出名字, pid 和大小"></td>
    <td width="50%"><img src="docs/screenshots/ui-v7/update-available-dark.jpg" alt="有新版本: AppImage 自己更新"></td>
  </tr>
  <tr>
    <td align="center"><sub>结束前确认: 名字, pid, 大小; 受保护的进程写明不会结束</sub></td>
    <td align="center"><sub>AppImage 自己更新: 下载, 校验, 替换, 重启</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/ui-v7/gpu-dark.jpg" alt="显卡: 使用率曲线, 显存, 温度, 功耗"></td>
    <td width="50%"><img src="docs/screenshots/ui-v7/origins-dark.jpg" alt="来源: 按 Agent, 编辑器, 终端, 应用, 容器归组"></td>
  </tr>
  <tr>
    <td align="center"><sub>设备页: 多块设备在页头切换</sub></td>
    <td align="center"><sub>来源: 按 Agent, 编辑器, 终端, 应用, 容器, 系统服务归组</sub></td>
  </tr>
</table>

截图在私有的无头 KWin 里拍, 1440×900, DPI 96; 每一页和每个对话框见 [docs/screenshots/ui-v7](docs/screenshots/ui-v7)

## 功能

**总览** (默认首页)

- Topi 用一句话说现在怎么样, 能直接结束标着可以关的项
- 处理器和显卡曲线, 内存, 交换, 显卡, /home 剩余, 处理器温度, 网络
- 最该处理的几个问题和占用最多的来源, 点一下结束

**问题清单**

| 类型 | 判定 |
| --- | --- |
| 闲置占内存 | CPU 低于 1%, 内存加交换超过 256 MB, 且已运行 10 分钟以上; 桌面组件和自己的进程除外 |
| 重复运行 | 同一个工作区或目录里命令行完全相同的几个进程, 合计超过 64 MB |
| 一直在吃 CPU | 最近 2 分钟平均占用超过 0.8 个核心, 或运行 3 分钟以上且平均超过半个核心 |
| 反复崩溃 | `coredumpctl` 里同一程序 24 小时内崩溃 2 次以上 |

每条写明来源, 工作区, 占用, 运行时长和建议, 能结束的给出按钮

**来源**

- 顺着父进程链找到源头: 终端, IDE, Agent CLI, 容器, 应用, systemd unit, 孤儿进程
- 工作目录归到 git 仓库或 Agent 工作树; 列出监听端口; 按来源合计内存加交换
- 整组结束: 先 SIGTERM, 宽限期后仍在的再 SIGKILL; 来源本身, 桌面组件和其他用户的进程不动

**存储**

- 每个真实文件系统一条用量条, 超过 90% 标红
- 点「扫描」才统计: 并行遍历, 不跨文件系统, 按实际占用块计, 硬链接只算一次, 离开页面就停并释放结果
- 按大小下钻, 在文件管理器打开, 复制路径
- 「可清理」按规则表列出包缓存 (uv, pnpm, npm, cargo ...), `node_modules`, 旧构建产物, 已合并的 Agent 工作树, 回收站等, 每项写明风险和会不会自动重新生成
- 清理前列出每个路径, 默认移到回收站; 每次删除记在 `~/.local/state/hx-top/clean.log`

**侧边栏与上游页面**

- 每个设备卡片显示实时数值: 处理器型号, 占用, 频率, 温度; 内存和交换; 显卡占用, 显存, 温度; 磁盘已用和读写; 网卡上下行
- Resources 原有的应用, 进程, 处理器, 内存, 显卡, NPU, 磁盘, 网络, 电池页面都保留

## 给 Agent 的命令行

`--json` 开头的命令不启动界面, 直接把 JSON 写到标准输出 (`"schema": "hx-top/1"`):

```bash
hx-top --json snapshot [--sample-ms N]       # 每个进程的来源, 工作区, 端口, 命中的规则, 以及按来源的分组
hx-top --json problems [--sample-ms N]       # 问题清单
hx-top --json explain <pid>                  # 这是什么, 谁启动的, 能不能关
hx-top --json kill-group <id> [--grace-secs N] [--dry-run]
hx-top --json storage df                     # 真实文件系统的总量, 已用, 剩余
hx-top --json storage scan <path> [--depth N] [--top N]   # 目录占用, 最大的文件
hx-top --json storage suggest [<path>]       # 可清理的项, 风险, 会不会自动重新生成
hx-top storage clean <id...> [--yes] [--permanent]
```

一个典型的流程: 先看问题, 再按分组结束

```bash
hx-top --json problems | jq '.problems[] | {kind, summary, source, workspace}'
hx-top --json snapshot | jq '.groups[] | {id, label, pids: (.pids | length)}'
hx-top --json kill-group <id> --dry-run      # 只列出 targets 和 skipped, 不发信号
hx-top --json kill-group <id>
```

- `kill-group` 的 `<id>` 来自 `snapshot` 的 `groups[].id`; 先发 SIGTERM, 宽限期 (`--grace-secs`) 后仍在的再发 SIGKILL; 来源本身, 桌面组件和其他用户的进程会出现在 `skipped` 里
- `storage clean` 只接受 `suggest` 给出的 id; 不带 `--yes` 只列出要动的路径; 默认移到回收站 (XDG trash, 同一文件系统内 rename), `--permanent` 只对标为安全的缓存生效
- 主目录外 (自己的 `/tmp` 文件除外), `.git` 里, 符号链接和经过符号链接的路径一律拒绝, 每一项在删除前重新检查一遍

## 安装

依赖: GTK ≥ 4.12, libadwaita ≥ 1.8, glib ≥ 2.66, Rust ≥ 1.85, meson, ninja

**从源码编译** (装到自己的目录, 不需要 root)

```bash
git clone https://github.com/HengXin666/HX-Top && cd HX-Top
meson setup build --prefix=$HOME/.local/opt/hx-top
ninja -C build install
```

装到非系统前缀时, 启动前要让 GTK 找到 GSettings schema:

```bash
P=$HOME/.local/opt/hx-top
GSETTINGS_SCHEMA_DIR=$P/share/glib-2.0/schemas XDG_DATA_DIRS=$P/share:/usr/share $P/bin/hx-top
```

**AppImage** (推荐)

从 [Releases](https://github.com/HengXin666/HX-Top/releases/latest) 下载 `HX-Top-<版本>-x86_64.AppImage`, 放进 `~/Apps`:

```bash
mkdir -p ~/Apps && mv ~/Downloads/HX-Top-*-x86_64.AppImage ~/Apps/
chmod +x ~/Apps/HX-Top-*-x86_64.AppImage
~/Apps/HX-Top-*-x86_64.AppImage
```

之后它自己更新: 每天第一次启动时查一次 GitHub 上的最新 Release (菜单里的 "启动时检查更新" 可以关), 有新版本会问; 确认后下载, 核对大小, sha256 和文件格式, 原地替换这个文件 (路径和执行权限不变), 再问要不要重启. 菜单里的 "检查更新" 随时手动查; 命令行 `hx-top update --check` 只查, `hx-top update` 直接更新, 加 `--json` 输出 JSON. 文件里也嵌了 zsync 更新信息, AppImageUpdate 一类工具同样能更新它. Flatpak 和源码编译的版本不自己更新, 交给各自的包管理器

发布构建在 Ubuntu 26.04 容器里做, 需要 glibc 2.43 或更新

自己打包:

```bash
build-aux/appimage/build-appimage.sh [输出目录]
```

meson 以 `/usr` 为前缀装进 AppDir, linuxdeploy 和它的 GTK 插件收依赖, appimagetool 打包; 工具缓存在 `/tmp/hx-appimage-tools`, 构建目录默认 `/tmp/hx-top-appimage/<源码路径的哈希>` (每个工作树一份, 不会打进别的工作树的代码), 用 `HX_APPIMAGE_WORK` 指定; `HX_APPIMAGE_UPDATE_INFO` 嵌入更新信息并在旁边生成 `.zsync`. 推送 `v*` tag 时 [release.yml](.github/workflows/release.yml) 构建并上传 AppImage 和 `.zsync` 到 Release, tag 要和 meson.build 里的版本一致

**Flatpak** (开发版)

```bash
flatpak-builder --user --install --force-clean /tmp/hx-top-flatpak build-aux/com.hengxin666.HXTop.Devel.json
flatpak run com.hengxin666.HXTop.Devel
```

CI 每次提交都用这份清单构建并跑测试 ([flatpak.yml](.github/workflows/flatpak.yml)); Flatpak 沙盒里看到的进程和路径受限, 日常用推荐源码编译或 AppImage

**测试**: `cargo test` (先跑过一次 `meson setup`, 它会生成 `src/config.rs`)

## 性能

约定:

- 没有常驻守护进程, 关掉窗口就不再占用
- 采集读 `/proc` 和 sysfs, 不起子进程轮询; 崩溃记录只在问题清单需要时调一次 `coredumpctl`
- 窗口失去焦点时刷新放慢 3 倍, 被遮住或最小化时放慢 10 倍; 进程数据只在应用, 进程, 问题清单, 来源或总览页显示时采集
- 主线程每次刷新的目标是 4 ms 以内; 进程列表最多每 4 秒按新数值重排一次, 来源和问题清单最多每 15 秒重建行, 其余时间原地改文字
- `HX_TOP_FRAME_STATS=1` 每 5 秒打印帧率, 最长帧间隔, 布局和绘制耗时, 以及主循环卡顿

实测 (作者的笔记本, 2026-12, 私有无头 KWin 1920×1080):

| 指标 | 数值 | 怎么量的 |
| --- | --- | --- |
| 总览页主线程刷新 | 中位数约 1.5 到 2 ms | 每次刷新的 `refresh_ui` 耗时, 两轮交替测 |
| 总览页 CPU | 约 1.4% 单核 | 窗口打开, 空闲时的平均占用 |
| 进程页主线程刷新 | 中位数 5.1 ms, p90 8.1 ms | 同上, 窗口持续缩放 11 秒 |
| 扫描 `/home` | 739 万文件, 72 万目录, 1.4 s, 峰值 RSS 110 MB | 热缓存, 只读 |

## 设计原则

- **不常驻**: 不装守护进程, 不要 root; 需要提权结束别人的进程时才经 pkexec 调用一次 `hx-top-kill`
- **只读内核接口**: 进程, 父子关系, 工作目录来自 `/proc/<pid>`, 监听端口来自 `/proc/net/tcp{,6}` 对上 `/proc/<pid>/fd`, 硬件来自 sysfs; 不调 `ps`, `ss`, `lsof`
- **核心与界面分开**: `src/hx/` 不依赖 GTK, 界面和命令行用同一份数据, 所以界面上看到的就是 `--json` 给 Agent 的
- **按需采集**: 页面不显示就不采, 存储不点扫描就不扫, 离开页面就释放
- **删除宁可保守**: 清理默认进回收站, 规则表外的路径不碰, 删前逐项复查
- **界面**: 原生 GTK 4 / libadwaita, 没有 webview; 配色, 圆角, 字号沿用 HX 设计语言 (HXLoLi 博客, HX-UI, HXLoLi-DeskLyrics), 见 [docs/design.md](docs/design.md)

## 路线图

**第一期** (已完成): 问题清单, 来源归属, 白话规则, JSON 命令行, 界面改版, 存储页与清理建议, 侧边栏实时数值, AppImage 脚本

**第二期**:

- 每个进程的网络流量: 先用 `sock_diag` 关联套接字, 需要精确字节数时再考虑 eBPF
- 线程视图
- 每块磁盘按进程的读写
- NVIDIA 每个进程的显存占用

## 常见问题

<details>
<summary><b>和 Resources 是什么关系?</b></summary>

HX-Top 是 [nokyan/resources](https://github.com/nokyan/resources) (现为 [GNOME Incubator 的 Resources](https://gitlab.gnome.org/GNOME/Incubator/resources)) 的分支; 上游的界面框架, 硬件采集和进程管理都来自那里, HX-Top 在上面加了问题清单, 来源, 存储页和命令行, 并改了界面风格; 应用 ID 是 `com.hengxin666.HXTop`, 可以和 Resources 同时装
</details>

<details>
<summary><b>AppImage 打不开, 提示 GLIBC 版本不够</b></summary>

AppImage 用宿主的 glibc 和显卡驱动 (GL, EGL, Vulkan, libdrm, gbm, NVIDIA 与 CUDA), 只能在 glibc 不旧于打包机的系统上运行; 不够新时请从源码编译
</details>

<details>
<summary><b>AppImage 里结束不了别的用户的进程</b></summary>

提权结束要经 pkexec 以 root 运行 `hx-top-kill`, 而 root 读不到当前用户挂载的 AppImage; 需要这个功能时用源码编译的版本
</details>

<details>
<summary><b>启动报找不到 GSettings schema</b></summary>

装到了非系统前缀, GTK 找不到 schema; 按 [安装](#安装) 里的方式带上 `GSETTINGS_SCHEMA_DIR` 和 `XDG_DATA_DIRS` 启动
</details>

## 目录

```
src/hx/            不依赖 GTK 的核心: 进程采样, 来源归属, 规则, 问题清单, 结束进程, JSON 视图
src/hx/storage/    扫描, 目录树查询, 清理规则表, 清理 (安全检查, 回收站, 日志)
src/ui/            界面; hx_driver.rs 驱动总览, 问题清单, 来源页
src/bin/           hx-top 主程序与 hx-top-kill, hx-top-processes, hx-top-adjust 辅助程序
lib/process_data/  上游的进程数据采集
data/              桌面文件, metainfo, 图标, 样式 (hx-tokens.css 由 tools/hx-tokens.py 生成)
build-aux/         Flatpak 清单, AppImage 脚本
tools/             配色生成, README 横幅生成 (readme-banner.py)
docs/              设计文档, 截图
```

## 致谢与许可

- [Resources](https://github.com/nokyan/resources), 作者 nokyan 和所有贡献者: HX-Top 的界面框架, 硬件采集和进程管理代码都来自这里
- [GTK](https://gtk.org/), [libadwaita](https://gitlab.gnome.org/GNOME/libadwaita), [gtk-rs](https://gtk-rs.org/)
- AppImage 打包用 [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy), [linuxdeploy-plugin-gtk](https://github.com/linuxdeploy/linuxdeploy-plugin-gtk), [appimagetool](https://github.com/AppImage/appimagetool)

本项目沿用上游许可: GNU General Public License v3.0 或更新版本 (GPL-3.0-or-later), 全文见 [LICENSE](LICENSE); 你可以按 GPL 的条款自由使用, 修改和再发布, 本程序不附带任何担保

行为准则沿用 [GNOME Code of Conduct](CODE_OF_CONDUCT.md)
