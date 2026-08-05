# WindowPinch

Standalone 5-finger pinch-to-zoom utility for Windows precision touchpads.  
独立的 Windows 五指捏合缩放工具，适用于精密触摸板。

[English](#english) | [中文](#chinese)

---

## English

### What is this?

WindowPinch enables 5-finger pinch-to-zoom on any Windows window — browsers, file explorers, IDEs, image viewers. It runs silently in the system tray and listens for precision touchpad gestures via the Windows Raw Input API.



### Features

- **5-finger pinch** to zoom in / zoom out on the window under cursor
- **5-finger swipe** up/down as alternative zoom trigger
- **System tray icon** — left-click to toggle on/off, right-click for menu
- **Configurable** via `WindowPinch.ini`
- **Tiny footprint** — ~107 KB, no runtime dependencies beyond Windows itself

### Requirements

- Windows 8.1 or later
- A precision touchpad (HID digitizer)

### Installation

1. Download the latest `WindowPinch.exe` from [Releases](https://github.com/Chinjure/WindowPinch/releases)
2. Place it anywhere (e.g. `C:\Tools\WindowPinch\`)
3. Run `WindowPinch.exe` — a tray icon appears
4. (Optional) Add a shortcut to `shell:startup` for auto-start

### Configuration

Edit `WindowPinch.ini` in the same folder as the exe:

| Key | Default | Description |
|-----|---------|-------------|
| `FivePinchEnable` | `1` | Enable pinch-to-zoom (0=off, 1=on) |
| `FivePinchSpeed` | `240` | Zoom speed (60–1200) |
| `ZoomFrac` | `16` | Zoom step divisor |
| `ZoomFracShift` | `64` | Zoom step divisor with Shift held |
| `CenterFraction` | `24` | % of window treated as center zone |
| `SidesFraction` | `255` | % override for edge-triggered resize |
| `SnapThreshold` | `20` | Snap distance to monitor edges (px) |
| `AutoSnap` | `0` | Auto-snap to monitor edges |
| `ResizeAll` | `1` | Allow resizing non-resizable windows |
| `IgnoreMinMaxInfo` | `0` | Ignore min/max size constraints |
| `SnapGap` | `0` | Gap from monitor edge when snapping (px) |
| `DragLeftCorner` | `1` | Press the touchpad button once, keep the finger in contact, then move to drag the window (0=off, 1=on) |
| `DragThreshold` | `10` | Movement (px) before a press turns into a window drag |
| `DragReleaseDelay` | `800` | How long after the finger lifts before the window drag is released (ms, 200–5000) |

### Build from source

Requires `x86_64-w64-mingw32-gcc` and `windres`:

```
make
```

Debug build (writes gesture logs to `tplog.txt`):

```
make CFLAGS="-DDEBUG ..."
```

### License

Apache License 2.0 — see [LICENSE](LICENSE).

Based on code from AltSnap (Copyright 2024 Raymond Gillibert).

---

## 中文

### 这是什么？

WindowPinch 让您在 Windows 上对任意窗口使用五指捏合手势进行缩放——浏览器、文件管理器、IDE、图片查看器。它安静地驻留在系统托盘中，通过 Windows Raw Input API 监听精密触摸板手势。

提取自 [AltSnap](https://github.com/RamonUnch/AltSnap)。

### 功能

- **五指捏合** 对光标下的窗口进行放大/缩小
- **五指滑动** 上/下滑动同样可触发缩放
- **按击拖动** 按击触摸板左键一次，手指保持接触并移动即可任意拖动窗口（无需按住标题栏）
- **系统托盘图标** — 左键切换开关，右键弹出菜单
- **可配置** 通过 `WindowPinch.ini`
- **体积小巧** — 约 107 KB，除 Windows 本身外无运行时依赖

### 系统要求

- Windows 8.1 或更高版本
- 精密触摸板（HID 数字化仪）

### 安装

1. 从 [Releases](https://github.com/Chinjure/WindowPinch/releases) 下载最新的 `WindowPinch.exe`
2. 放到任意位置（如 `C:\Tools\WindowPinch\`）
3. 运行 `WindowPinch.exe` — 托盘图标出现即表示运行中
4. （可选）在 `shell:startup` 中添加快捷方式实现开机自启

### 配置

编辑 exe 同目录下的 `WindowPinch.ini`：

| 键 | 默认值 | 说明 |
|-----|---------|------|
| `FivePinchEnable` | `1` | 启用手势缩放（0=关, 1=开） |
| `FivePinchSpeed` | `240` | 缩放速度（60–1200） |
| `ZoomFrac` | `16` | 缩放步长除数 |
| `ZoomFracShift` | `64` | 按住 Shift 时的缩放步长除数 |
| `CenterFraction` | `24` | 窗口中心触发的区域占比(%) |
| `SidesFraction` | `255` | 边缘触发缩放时的区域占比覆盖 |
| `SnapThreshold` | `20` | 吸附到屏幕边缘的距离（像素） |
| `AutoSnap` | `0` | 自动吸附到屏幕边缘 |
| `ResizeAll` | `1` | 允许缩放不可调整大小的窗口 |
| `IgnoreMinMaxInfo` | `0` | 忽略窗口最小/最大尺寸限制 |
| `SnapGap` | `0` | 吸附时与屏幕边缘的间隙（像素） |
| `DragLeftCorner` | `1` | 按击触摸板左键一次（手指不离开），移动手指拖动窗口（0=关, 1=开） |
| `DragThreshold` | `10` | 按击后移动多少像素（px）开始拖动窗口 |
| `DragReleaseDelay` | `800` | 手指离开触摸板后多少毫秒解除窗口拖动（ms，200–5000） |

### 从源码构建

需要 `x86_64-w64-mingw32-gcc` 和 `windres`：

```
make
```

调试版本（手势日志写入 `tplog.txt`）：

```
make CFLAGS="-DDEBUG ..."
```

### 许可证

Apache License 2.0 — 详见 [LICENSE](LICENSE)。


