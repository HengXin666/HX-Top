<p align="center">
  <img src="docs/images/banner.svg" alt="HX-Top: Linux 任务管理器, 一眼看出哪些进程要处理" width="100%">
</p>

<p align="center">
  <a href="https://github.com/HengXin666/HX-Top/actions/workflows/cpp.yml"><img alt="build" src="https://img.shields.io/github/actions/workflow/status/HengXin666/HX-Top/cpp.yml?branch=main&style=flat-square&label=build"></a>
  <a href="./LICENSE"><img alt="license" src="https://img.shields.io/badge/license-GPL--3.0--or--later-bc8cff?style=flat-square"></a>
  <img alt="Linux" src="https://img.shields.io/badge/Linux-%2Fproc%20%2B%20sysfs-ff88ff?style=flat-square&logo=linux&logoColor=white">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-58c4ff?style=flat-square">
  <img alt="Qt 6 / QML" src="https://img.shields.io/badge/Qt%206-QML-bc8cff?style=flat-square">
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

HX-Top 是一个独立的 Linux 任务管理器 (C++20 + Qt 6 / QML), 除了处理器, 内存, 显卡, 磁盘, 网络这些常规页面, 还多做三件事:

- **问题清单**: 直接列出值得处理的进程: 闲置却占着大量内存, 同一仓库里重复启动的, 一直在吃 CPU 的, 反复崩溃的
- **来源**: 顺着父进程链找到源头 (终端, IDE, Agent CLI, 容器, systemd unit), 再按工作目录归到 git 仓库或 Agent 工作树, 整组看, 整组结束
- **白话说明**: 常见进程 (vite, docusaurus, gradle, kotlin daemon, playwright, mihomo, qemu ...) 写明是什么, 能不能关, 关了会怎样

同样的数据也有 JSON 命令行, Agent 不用开界面就能查 "这个端口是谁占的", "我起的东西还剩哪些没关"

<p align="center"><img src="docs/screenshots/v0.3/overview-dark.jpg" alt="总览: 看板娘说现在怎么样, 处理器和显卡曲线, 内存交换显卡磁盘温度网络, 需要处理, 占用最多" width="88%"></p>
<p align="center"><sub>总览 (默认首页): 看板娘的表情跟着最糟的状态走, 下面是实时曲线, 需要处理的问题和占用最多的来源</sub></p>

## 截图

界面是 HX-Top 自己的 v7 "HXLoLi sheet" 设计: 点阵底, 左边资料卡式侧栏, 内容在一张圆角纸面上, 粉色 #ff88ff 是唯一的强调色, 看板娘是 HXLoLi 博客的那位. 窗口无边框, 标题栏和缩放都是自己画的

<table>
  <tr>
    <td width="50%"><img src="docs/screenshots/v0.3/processes-dark.jpg" alt="进程: 按来源分组的树"></td>
    <td width="50%"><img src="docs/screenshots/v0.3/problems-dark.jpg" alt="问题清单: 闲置占内存, 重复运行, 一直很忙, 反复崩溃"></td>
  </tr>
  <tr>
    <td align="center"><sub>进程: 按来源, 按应用或平铺, 搜索也认端口, 点一行看详情</sub></td>
    <td align="center"><sub>问题清单: 每条写明来源, 工作区, 占用和建议</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/v0.3/storage-health-dark.jpg" alt="存储 → 健康: SMART 读数和判定"></td>
    <td width="50%"><img src="docs/screenshots/v0.3/storage-map-dark.jpg" alt="存储 → 空间地图: 旭日图和排行"></td>
  </tr>
  <tr>
    <td align="center"><sub>存储 → 健康: UDisks2 读 SMART, 不要 root, 白话写明有没有问题</sub></td>
    <td align="center"><sub>存储 → 空间地图: 旭日图, 点目录进入, 右边按大小排行</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/v0.3/network-chains-dark.jpg" alt="网络 → 链路: 每个程序经过哪些代理到哪"></td>
    <td width="50%"><img src="docs/screenshots/v0.3/overview-light.jpg" alt="总览, 浅色"></td>
  </tr>
  <tr>
    <td align="center"><sub>网络 → 链路: 程序 → 代理 → TUN → 节点, 代理套代理和重传直接点名</sub></td>
    <td align="center"><sub>总览, 浅色</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/v0.3/kill-dark.jpg" alt="结束确认: 列出名字, pid 和大小"></td>
    <td width="50%"><img src="docs/screenshots/v0.3/update-available-dark.jpg" alt="有新版本: AppImage 自己更新"></td>
  </tr>
  <tr>
    <td align="center"><sub>结束前确认: 名字, pid, 大小; 受保护的进程写明不会结束</sub></td>
    <td align="center"><sub>AppImage 自己更新: 下载, 校验, 替换, 重启</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/screenshots/v0.3/cpu-dark.jpg" alt="处理器: 在忙的核, 频率, 温度, 最忙的进程"></td>
    <td width="50%"><img src="docs/screenshots/v0.3/origins-dark.jpg" alt="来源: 按 Agent, 编辑器, 终端, 应用, 容器归组"></td>
  </tr>
  <tr>
    <td align="center"><sub>设备页: 处理器, 内存, 显卡, 磁盘, 网卡, 电池</sub></td>
    <td align="center"><sub>来源: 按 Agent, 编辑器, 终端, 应用, 容器, 系统服务归组</sub></td>
  </tr>
</table>

截图在私有的无头 KWin 里拍, 2560×1600 的屏, 缩放 1.6; 全部截图 (含磁盘与清理, 显卡, 缩放 1.0) 见 [docs/screenshots/v0.3](docs/screenshots/v0.3)

## 功能

**总览** (默认首页)

- 看板娘用一句话说现在怎么样, 能直接结束标着可以关的项
- 处理器和显卡曲线, 内存, 交换, 显卡, /home 剩余, 处理器温度, 网络
- 最该处理的几个问题和占用最多的来源, 点一下结束

**历史** (刚才是谁吃满了处理器)

- 处理器 (忙碌的核, 每格峰值和均值) 和内存的时间轴, 1 小时 / 6 小时 / 24 小时 / 7 天, 悬停看值和时间
- 每分钟一份 Top 快照, 处理器越过警戒线时立刻补一份; 每份是这段时间里最忙的 10 个进程加内存最大的 5 个, 带 pid, 命令行, 用户和父进程; 进程的占用按两次读数之间的 CPU 节拍算, 中间的短暂尖峰也算在内
- 点时间轴或左侧列表看那一刻的进程; 打开时默认选这段时间里最忙的一刻
- HX-Top 开着 (包括在后台和最小化) 时一直记录; 想在关掉时也记录, 点「关掉时也记录」或运行 `hx-top record --enable`, 它装一个 systemd 用户定时器, 每分钟跑一次 `hx-top record` 后退出, 不常驻
- 记录在 `~/.local/state/hx-top/`: 负载 48 小时内每分钟一格, 之后 10 分钟一格, 留 14 天; 快照 6 小时内全留, 之后每 10 分钟留最忙的一份, 留 7 天, 每个文件不超过 4 MiB

**所有图表** 带坐标轴 (处理器按核, 内存和速率按字节), 悬停给出那一刻的时间和每条线的值; 条形, 内存构成条, 热力格悬停也给具体值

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

**存储** (健康, 空间地图, 磁盘与清理)

- 健康: 打开页面或点按钮时经 UDisks2 读 SMART (不要 root), 写明温度, 寿命, 备用块, 累计读写, 异常断电和介质错误, 白话判定; 需要更全的读数时才用 `pkexec smartctl`
- 空间地图: 不跨文件系统的并行扫描, 旭日图或方块图, 点目录进入, 右侧按大小排行
- 每个真实文件系统一条用量条, 超过 90% 标红
- 点「扫描」才统计: 并行遍历, 不跨文件系统, 按实际占用块计, 硬链接只算一次, 离开页面就停并释放结果
- 按大小下钻, 在文件管理器打开, 复制路径
- 「可清理」按规则表列出包缓存 (uv, pnpm, npm, cargo ...), `node_modules`, 旧构建产物, 已合并的 Agent 工作树, 回收站等, 每项写明风险和会不会自动重新生成
- 清理前列出每个路径, 默认移到回收站; 每次删除记在 `~/.local/state/hx-top/clean.log`

**网络**

- 链路: 从每个进程的连接逐跳追到互联网 (本机对端 socket 属于谁, 源地址或路由进了哪个 TUN, TUN 被谁持有, 从哪块网卡出去), 不靠进程名或端口名单; 断开时写明走到哪一跳, 为什么断, 回环时写明回到了谁和整个环路; 推断出来的一跳会标出来
- 数据来自 `sock_diag`, rtnetlink (策略路由, 路由表, 网卡地址) 和 /proc; 代理的控制接口 (只读) 只做补充, 从进程自己的命令行和配置里找; 只在页面显示时每 2 秒刷新
- 网卡: 每块网卡的上下行曲线和累计流量

**侧边栏与设备页**

- 每个设备卡片显示实时数值: 处理器型号, 占用, 频率, 温度; 内存和交换; 显卡占用, 显存, 温度; 磁盘已用和读写; 网卡上下行
- 处理器, 内存, 显卡, 磁盘, 网络, 电池各有一页: 曲线, 数值和驱动给出的信息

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
hx-top --json storage health [--no-refresh]  # 每块硬盘的 SMART 读数和判定
hx-top --json storage map [PATH] [--top N]   # PATH 下最大的目录 (默认 /home)
hx-top --json net chains [--pid N]           # 每条链路 头 → 尾, status ok / broken / loop, 代理套代理, 风暴, 重传
hx-top --json history [--since 24h]           # 每分钟的处理器 (忙碌的核) 和内存, 均值和峰值
hx-top --json snapshots --at 14:05            # 那一刻最忙的进程; 也可 --since 1h --spikes --pid N
hx-top record [--enable | --disable | --status]   # 记一次, 或开关关掉时的后台记录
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

依赖: CMake ≥ 3.25, C++20 编译器, Qt ≥ 6.5 (Base, Declarative, Wayland 平台插件)

**从源码编译** (装到自己的目录, 不需要 root)

```bash
git clone https://github.com/HengXin666/HX-Top && cd HX-Top
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build && cmake --install build
```

**AppImage** (推荐)

从 [Releases](https://github.com/HengXin666/HX-Top/releases/latest) 下载 `HX-Top-<版本>-x86_64.AppImage`, 放进 `~/Apps`:

```bash
mkdir -p ~/Apps && mv ~/Downloads/HX-Top-*-x86_64.AppImage ~/Apps/
chmod +x ~/Apps/HX-Top-*-x86_64.AppImage
~/Apps/HX-Top-*-x86_64.AppImage
```

之后它自己更新: 每天第一次启动时查一次 GitHub 上的最新 Release (菜单里的 "启动时检查更新" 可以关), 有新版本会问; 确认后下载, 核对大小, sha256 和文件格式, 原地替换这个文件 (路径和执行权限不变), 再问要不要重启. 菜单里的 "检查更新" 随时手动查; 命令行 `hx-top update --check` 只查, `hx-top update` 直接更新, 加 `--json` 输出 JSON. 文件里也嵌了 zsync 更新信息, AppImageUpdate 一类工具同样能更新它. 源码编译的版本不自己更新

发布构建在 Ubuntu 26.04 容器里做, 需要 glibc 2.43 或更新

自己打包:

```bash
build-aux/appimage/build-appimage.sh [输出目录]
```

CMake 以 `/usr` 为前缀装进 AppDir, linuxdeploy 和 linuxdeploy-plugin-qt 收 Qt, QML 模块和依赖, appimagetool 打包; 工具缓存在 `/tmp/hx-appimage-tools`, 构建目录默认 `/tmp/hx-top-appimage/<源码路径的哈希>`, 用 `HX_APPIMAGE_WORK` 指定; `HX_APPIMAGE_UPDATE_INFO` 嵌入更新信息并在旁边生成 `.zsync`. 推送 `v*` tag 时 [release.yml](.github/workflows/release.yml) 构建并上传 AppImage 和 `.zsync` 到 Release, tag 要和 CMakeLists.txt 里的版本一致

**测试**: `ctest --test-dir build --output-on-failure`

## 性能

约定:

- 没有常驻守护进程, 关掉窗口就不再占用; 历史的后台记录是可选的 systemd 用户定时器, 每分钟跑一次 `hx-top record` 后退出 (直接跑二进制约 17 ms CPU, 经 AppImage 约 35 ms)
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
- **核心与界面分开**: `src/core/` 只依赖 QtCore, 不需要显示器, 界面和命令行用同一份数据, 所以界面上看到的就是 `--json` 给 Agent 的
- **按需采集**: 页面不显示就不采, 存储不点扫描就不扫, 离开页面就释放
- **删除宁可保守**: 清理默认进回收站, 规则表外的路径不碰, 删前逐项复查
- **界面**: Qt 6 / QML, 没有 webview, 无边框窗口; 配色, 圆角, 字号沿用 HX 设计语言 (HXLoLi 博客, HX-UI, HXLoLi-DeskLyrics), 见 [docs/design.md](docs/design.md)

## 路线图

**第一期** (已完成): 问题清单, 来源归属, 白话规则, JSON 命令行, 界面改版, 存储页与清理建议, 侧边栏实时数值, AppImage 脚本

**v0.3** (已完成): C++20 + Qt 6 / QML 重写, 硬盘健康, 空间地图, 网络链路

**第二期**:

- 每个进程的网络字节数: 链路页已用 `sock_diag` 关联套接字, 需要精确字节数时再考虑 eBPF
- 线程视图
- 每块磁盘按进程的读写
- NVIDIA 每个进程的显存占用

## 常见问题

<details>
<summary><b>AppImage 打不开, 提示 GLIBC 版本不够</b></summary>

AppImage 自带 Qt, 用宿主的 glibc 和显卡驱动 (GL, EGL, Vulkan, libdrm, gbm, NVIDIA 与 CUDA), 只能在 glibc 不旧于打包机的系统上运行; 不够新时请从源码编译
</details>

## 目录

```
src/core/          只依赖 QtCore 的核心: 进程采样, 来源归属, 规则, 问题清单, 结束进程, 设备采样, 存储, 更新, JSON 命令行
src/app/           给 QML 用的 C++ 服务 (PollingService 子类, 行模型, 更新器)
qml/               界面: Main.qml, 侧栏, 标题栏, Theme, PageRegistry, components/, pages/, dialogs/
data/              桌面文件, metainfo, 图标, 看板娘头像
build-aux/         AppImage 脚本
tests/             Qt Test 单元测试 (ctest)
tools/             看板娘与图标生成, README 横幅生成
docs/              设计文档, 截图
```

## 致谢与许可

- [Qt](https://www.qt.io/) 6 / QML
- AppImage 打包用 [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy), [linuxdeploy-plugin-qt](https://github.com/linuxdeploy/linuxdeploy-plugin-qt), [appimagetool](https://github.com/AppImage/appimagetool)

许可: GNU General Public License v3.0 或更新版本 (GPL-3.0-or-later), 全文见 [LICENSE](LICENSE); 你可以按 GPL 的条款自由使用, 修改和再发布, 本程序不附带任何担保

行为准则沿用 [GNOME Code of Conduct](CODE_OF_CONDUCT.md)
