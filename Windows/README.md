# Cat Cursor for Windows

Windows 10 / 11 x64，需 .NET Framework 4.8（常规新版系统已内置）。这是一款鼠标旁的桌面伴侣，不会替换系统指针、修改鼠标方案或设置开机启动。不需要管理员权限。

## 使用

双击 `CatCursor.exe`。左键单击任务栏通知区的猫咪图标打开设置，右键可暂停、演示动作或退出。如果看不到图标，展开任务栏的隐藏图标。关闭设置窗口后，桌面猫咪继续运行。`Ctrl+Alt+P` 可全局暂停或恢复；快捷键被占用时请使用托盘菜单。

- 移动鼠标让猫咪追赶；左、右、中键分别拍左爪、右爪、双爪。按住左键移动会抓住光标，动作随拖拽速度变化，滚轮触发翻滚。
- 小幅左右揉动触发呼噜，较大幅度摆动后停下触发扑击，快速大幅摇晃会转晕。静止后坐下、趴下、睡觉，睡着后忽略小于 8.5 个逻辑像素的轻微抖动。调整默认输出设备的音量或静音会触发喵叫，静音时仍显示动作。
- 设置中可选 5 种毛色、60%–160% 大小、对准光标或偏置陪伴、圆点或激光，以及音量和互动开关。右侧可预览 17 个动作，左右拖动旋转视角，拖进度条定格，支持慢放、骨架叠加和在桌面播放。
- 设置和内嵌音效缓存位于 `%LOCALAPPDATA%\CatCursor`。退出后可删除 EXE 及该目录以卸载。系统 N 版等缺少媒体组件时，MP3 播放可能不可用。独占全屏应用和系统安全桌面不保证显示浮层。

## 构建

`Windows/Sources/` 存放 C# 源码，`Windows/Tests/` 存放渲染检查。构建只需要 `Windows/`、`Shared/Sounds/` 和根目录的 `LICENSE`，不依赖 macOS 工程或 Swift。请在仓库根目录运行 Windows PowerShell：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Windows\build.ps1
.\build\windows\CatCursor.exe --settings
```

脚本调用系统的 `csc.exe`，从绘制代码生成图标和 `build\windows\preview.png`，将 14 个原版 MP3 和 MIT 许可证嵌入 `build\windows\CatCursor.exe`。只需分发该 EXE；重新编译前请先通过托盘退出旧版本。可用 `CatCursor.exe --render-qa-sheet preview.png` 离线导出动作总览。

构建时会检查待机猫咪的 8 个可见耳尖位置，以及从左转 24° 到右转 24° 的 9 个角度下两耳之间的轮廓。`build\windows\ear-views.png` 展示正面、左右 45° 和左右侧面放大图。斜视时两耳受俯视角度影响有自然的高低差，正侧面时两耳重合。

Windows 版采用 WinForms、Win32 分层窗口、Raw Input、Core Audio 与 GDI+，按原版动作时长、毛色和 22° 投影重新实现。使用投影关节和矢量轮廓，不是 Swift 解析 IK / SDF 渲染器的逐行移植。动作检视整合进设置窗口，不含 macOS 版的毛线球沙盒和交互式精灵表。
