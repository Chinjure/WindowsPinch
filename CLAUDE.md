---
name: system-gesture-suppression
description: Windows touchpad system gestures: keyboard injection vs direct API
metadata:
  type: project
---

## System Gesture Suppression Strategy

Windows Precision Touchpad 系统手势的实现方式分两种：

| 手势 | 系统触发方式 | 能被键盘 hook 拦截？ |
|------|-------------|-------------------|
| 四指下滑（Alt+F4） | 键盘注入 | ✅ 可以 |
| 四指上滑（任务视图） | 直接 API 调用 | ❌ 不能 |
| 三指上滑（最大化） | 键盘注入 Win+Up | ✅ 可以 |

**应对方案**：在 Windows 触控板设置中，把四指上滑重映射为 `Win+Tab` 快捷键。这样驱动就会改用键盘注入方式触发，`LLKHF_INJECTED` 标志被设置，`LowLevelKeyboardProc` 就能拦截。

**How to apply**：`five_suppress_until` 需要在两个层面刷新：
1. `WM_INPUT` 层：每帧 `five_count >= 5` 时延长 1 秒
2. `ProcessFiveFingerFrame` 层：baseline 捕获和 zoom action 时都刷新

只靠键盘 hook 无法拦截所有系统手势——对于直接 API 调用的手势，必须通过 Windows 触控板设置改为快捷键映射。
