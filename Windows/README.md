# Cat Cursor for Windows

Windows 10 / 11 x64 原生桌面伴侣。双击 `CatCursor.exe` 即可使用，不需要管理员权限、.NET、Swift 或另装 C++ 运行库。程序不会替换系统指针，也不会自动设置开机启动。若旧版仍在运行，请先右键托盘图标退出旧版。

## 操作

- 左键单击任务栏通知区的猫咪图标打开设置，右键可暂停、演示动作或退出。找不到图标时请展开隐藏图标。关闭设置不退出应用。`Ctrl+Alt+P` 暂停或恢复，快捷键被占用时请使用托盘菜单。
- 移动鼠标让猫咪追赶。左、右、中键分别拍左爪、右爪、双爪。按住左键移动触发拖拽，滚轮触发翻滚。左右揉动、逗引后停下、快速大幅摇晃分别可触发呼噜、扑击或转晕。静止后会坐下、趴下、睡觉。
- 猛摇转晕后会原地倒下，起身再追鼠标。轻摇呼噜时可继续小幅揉动，移远会中断呼噜；趴下或伸懒腰时移远也会起身追赶。毛线球页只有抓住球才会拖行，空白处和音量条不触发拖行，普通桌面拖拽保持原样。
- 在设置的“毛色”下拉框选择黑猫、橘猫、礼服、雪白、虎斑、布偶猫、三花猫、金渐层猫、银渐层猫、暹罗猫、阿比猫或黑色虎斑猫。预览右上角显示当前毛色的名称和色点，点击可切换到下一款，桌面和精灵表也会同步更新。原九款毛色的配置编号不变。
- 可调整 60%–160% 大小、对准光标或偏置陪伴、经典圆点或激光，以及音量与互动开关。
- 托盘的“逗猫”菜单提供原版的 6 个快捷动作。设置页可检视全部 17 个动作，支持旋转、时间轴、慢放、骨架、在桌面播放和精灵表。毛线球页的音量条只模拟音量变化，不改应用音量或系统音量。
- 设置保存在 `%LOCALAPPDATA%\CatCursor\settings.ini`。第一次运行时会尝试导入同目录下旧版 `settings.xml`，不删除原文件。退出后删除 EXE 和该目录即可卸载。
- 系统 N 版等缺少媒体组件时可能无法播放 MP3。独占全屏应用和系统安全桌面不保证显示浮层。

## 交互问题记录：猛摇后倒地滑动

- 复现：快速左右猛摇，出现转晕动作后将指针移到远处。旧版仍执行普通追赶和转向，导致猫咪躺着滑向鼠标；从托盘直接演示转晕也能复现。
- 验收：从触发到起身，猫咪的桌面位置和基础朝向不随指针变化，动画本身的旋转、摔倒和星星照常播放。结束后追向最新指针位置，不瞬移、不重放期间的摇晃。

## 构建

安装 x64 MinGW-w64（已测试 MSYS2 GCC 12.2），将含 `g++.exe` 和 `windres.exe` 的工具链 `bin` 目录加入 PATH。只需本目录、`Shared/Sounds/` 和根目录 `LICENSE`，不依赖 macOS 工程。请在仓库根目录运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Windows\build.ps1
.\build\windows\CatCursor.exe --settings
```

构建时会运行核心测试，导出 `preview.png`、`ear-views.png` 和 `coats.png`（12 列毛色，六种动作或视角），检查 14 处耳根、三款新增花纹以及 14 个内嵌 MP3 的解码。只需分发 `build\windows\CatCursor.exe`，其中包含图标、音效和 MIT 许可证。可传入 `-OutputDirectory` 选择另一输出目录。

```powershell
.\build\windows\CatCursor.exe --render-qa-sheet preview.png
.\build\windows\CatCursor.exe --render-ear-sheet ears.png
.\build\windows\CatCursor.exe --render-coat-sheet coats.png
.\build\windows\CatCursor.exe --verify-audio
```

## 新增猫咪花纹

开发前先读 [花纹开发指南](COAT_GUIDE.md)：包含设计卡、逐文件接入顺序、新毛色示例、耳根缺口前后对比和提交前验收清单。仅新增毛色时复用现有骨架与轮廓。

## 代码结构与还原范围

- `Core/`：按 Swift 原版移植的 C++20 姿态、两段式 IK、12 节尾巴、耳朵截面、17 个动作和鼠标交互状态机。逻辑坐标 Y 向上，俯角 22°，每单位默认 46 个逻辑像素。
- `Graphics/`：九部件椭球 SDF、Marching Squares、轮廓平滑、阴影、遮挡、毛色和面部贴花、漫画特效、骨架。桌面、设置预览和 PNG 导出共用 Direct2D 渲染器。正面视角下，竖起的尾巴有时会投影到两耳之间，可打开骨架查看。
- `App/`：Win32 分层穿透窗口、Raw Input、托盘、设置与动作检视、Media Foundation 解码、XAudio2 播放和系统音量检测。
- `Tests/`：动作采样、SDF、耳尖坐标、拍爪锚点和状态转换回归。

Windows 使用原生窗口和输入系统，Direct2D 与 CoreGraphics 的抗锯齿、颜色合成和文字绘制可能不同。以上测试不是跨平台逐像素一致性的证明。
