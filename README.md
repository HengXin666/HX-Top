# HX-Top

Linux 任务管理器, 回答三个问题: 哪些进程需要处理, 它是干什么的, 是谁启动的。

- **总览** (默认首页): CPU 曲线和每个逻辑核心的热度条, 内存加交换按来源分组堆叠, 显卡, 每块磁盘的读写, 有流量的网卡, 最该处理的几个问题
- **问题清单**: 闲置但占着大量内存或交换, 同一仓库里命令行完全相同的重复进程, 持续吃 CPU, 反复崩溃 (coredumpctl)
- **来源**: 顺着父进程链找到源头 (终端, IDE, Agent CLI, systemd unit), 把工作目录归到 git 仓库或 Agent 工作树, 列出监听端口, 按来源合计内存加交换, 整组结束
- 常见进程 (vite, docusaurus, gradle, kotlin daemon, playwright, mihomo, qemu ...) 用白话说明是什么, 能不能关
- 上游 Resources 原有的应用, 进程, 处理器, 内存, 显卡, 磁盘, 网络, 电池页面都保留

## 给 Agent 的命令行

不启动界面, 直接输出 JSON:

```sh
hx-top --json snapshot [--sample-ms N]   # 每个进程的来源, 工作区, 端口, 命中的规则
hx-top --json problems [--sample-ms N]   # 问题清单
hx-top --json explain <pid>              # 这是什么, 谁启动的, 能不能关
hx-top --json kill-group <id> [--grace-secs N] [--dry-run]
```

`kill-group` 先发 SIGTERM, 宽限期后仍在的再发 SIGKILL; 来源本身, 桌面组件和其他用户的进程不会动。

## 构建

依赖: GTK ≥ 4.12, libadwaita ≥ 1.8, glib ≥ 2.66, Rust ≥ 1.85, meson, ninja。

```sh
meson setup build-rel --prefix=$HOME/.local/opt/hx-top
ninja -C build-rel install
$HOME/.local/opt/hx-top/bin/hx-top
```

装到非系统前缀时, 启动前要让 GTK 找到 GSettings schema:

```sh
P=$HOME/.local/opt/hx-top
GSETTINGS_SCHEMA_DIR=$P/share/glib-2.0/schemas XDG_DATA_DIRS=$P/share:/usr/share $P/bin/hx-top
```

测试: `cargo test` (先跑过一次 `meson setup`, 它会生成 `src/config.rs`)。

## 性能约定

- 没有常驻守护进程, 关掉窗口就不再占用
- 采集读 /proc 和 sysfs, 不起子进程轮询
- 窗口失去焦点时刷新放慢 3 倍, 被遮住或最小化时放慢 10 倍; 进程数据只在应用, 进程, 问题清单, 来源或总览页显示时采集
- `HX_TOP_FRAME_STATS=1` 每 5 秒打印帧率, 最长帧间隔, 布局和绘制耗时, 以及主循环卡顿

## 来源与许可

HX-Top 是 [nokyan/resources](https://github.com/nokyan/resources) (现为 [GNOME Incubator 的 Resources](https://gitlab.gnome.org/GNOME/Incubator/resources)) 的分支, 上游的界面, 硬件采集和进程管理代码都来自那里, 感谢 nokyan 和所有贡献者。

本项目沿用上游许可: GNU General Public License v3.0 或更新版本 (GPL-3.0-or-later), 全文见 [LICENSE](LICENSE)。你可以按 GPL 的条款自由使用, 修改和再发布; 本程序不附带任何担保。

行为准则沿用 [GNOME Code of Conduct](CODE_OF_CONDUCT.md)。
