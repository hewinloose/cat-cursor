<div align="center">

# Cat Cursor

**跟随鼠标的桌面猫咪伴侣，提供独立的 macOS（Swift）和 Windows（C++20、Win32、Direct2D）实现。**

<p>
  <a href="README.md">English</a>
  &nbsp;&middot;&nbsp;
  <a href="README_CN.md"><strong>简体中文</strong></a>
  &nbsp;&middot;&nbsp;
  <a href="macOS/">macOS 源码</a>
  &nbsp;&middot;&nbsp;
  <a href="Windows/README.md">Windows 使用与构建</a>
  &nbsp;&middot;&nbsp;
  <a href="https://github.com/hewinloose/cat-cursor/releases">版本发布</a>
</p>

<img src="docs/media/windows-motion.gif" alt="Windows 版动作演示：布偶猫走路、三花猫呼噜转身、金渐层猫翻滚、黑色虎斑猫睡觉" width="960" />

</div>

---

## 按平台构建

以下命令均在仓库根目录执行。两端共用 `Shared/Sounds/` 的 14 个音效，无需安装另一平台的工具链。

| 平台 | 构建命令 | 启动文件 |
| --- | --- | --- |
| [Windows 10/11 x64](Windows/README.md) | `powershell -NoProfile -ExecutionPolicy Bypass -File .\Windows\build.ps1` | `build\windows\CatCursor.exe` |
| [macOS 14+](macOS/) | `./macOS/scripts/build-app.sh` | `build/CatCursor.app` |

## 🧶 桌面毛线球（Windows 专属）

想让猫咪陪着你，又不想它一直追着鼠标？按 **`Alt+M`**，或右键点击托盘图标，选择 **「玩毛线球」**。第一次开启时，猫咪会跑到鼠标所在屏幕的右下角，坐下来自己玩。

![三花猫换爪拨动毛线球，球被拖走后追过去，坐下继续玩](docs/media/windows-yarn.gif)

- **换爪拨球**：猫咪用同一只前爪轻拨两下，收爪看着球慢慢滚动，约两秒后换另一只爪。
- **拖球逗猫**：按住鼠标左键把球拖到别处，猫咪会追过去。松手后它会记住新位置，重启后再开启也会回到那里。
- **互不打扰**：只要不拖动毛线球，日常移动、点击和滚动鼠标都不会打断猫咪。`Ctrl+Alt+P` 仍可暂停或恢复。

再按一次 `Alt+M`，或在托盘菜单中选择 **「回到鼠标」**，即可恢复跟随。

## ⚙️ Windows 偏好设置与更新

点击 Windows 主界面左下角的齿轮，打开 **「偏好设置」** 弹窗。要更改默认快捷键 `Alt+M`，请在 **「玩毛线球快捷键」** 中选择组合键，再点击 **「应用」**。

- **开机自动启动** — 默认关闭。开启后会在当前用户的 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 下写入名为 `CatCursor` 的启动项，不需要管理员权限。
- **自动更新** — 默认关闭。开启后，程序会在每次启动时于后台检查 GitHub 仓库 `hewinloose/cat-cursor` 的最新发布，用该发布附件中的 `SHA256SUMS.txt` 校验 `CatCursor-vX.Y.Z-windows-x64.exe`，校验通过后仍需你确认才会重启安装。`CatCursor.exe` 所在目录必须可写，以便新版本替换当前文件；目录不可写时当前版本保持不变。
- **卸载** — 请先在弹窗中关闭 **开机自动启动**，再从托盘菜单退出程序，然后删除 `CatCursor.exe` 和 `%LOCALAPPDATA%\CatCursor`。

## 毛色与动作预览

本页图片均由本仓库的 Windows 版渲染器生成。两端都有黑猫、橘猫、礼服猫、雪白猫和虎斑猫。Windows 版还提供布偶猫、三花猫、金渐层猫、银渐层猫、暹罗猫、阿比猫和黑色虎斑猫，共 12 款。

![Windows 版 12 款毛色的正面与侧面花纹对照](docs/media/windows-coats.png)

打开 Windows 托盘设置，可以逐帧查看下图中的 17 个动作。右下角是开启骨架显示后的效果。详见 [Windows 操作指南](Windows/README.md)。

![17 个猫咪动作及骨架视图，从待机、走跑到拍爪、翻滚和睡觉](docs/media/windows-clips.png)

---

以下功能、快捷键和开发说明针对 macOS 版。

## macOS 核心特性

- **实时 3D 解析 IK 骨架与 SDF 贴纸渲染**：并非静态贴图帧，而是每帧由 3D 关节骨架、四肢 2-Bone IK、12 节柔性尾巴与 9 部件有向距离场（SDF）融球实时求值，经 Marching Squares 提取矢量轮廓，呈现 Retina 级高清白色贴纸描边。
- **17 段程序化猫咪动画**：完整涵盖 `Idle`、`Walk`、`Run`、`Sit`、`Loading`、`Lie down`、`Sleep`、`Wake up`、`Left paw`、`Right paw`、`Both paws`、`Drag`、`Spin and fall`、`Purr and turn`、`Stretch`、`Meow` 与 `Roll`。
- **细腻的桌面物理交互引擎**：跨多屏 / Spaces / 全屏应用流畅追逐（含 Walk/Run 滞回切换与转弯侧倾）、远距离点击疾跑扑拍、逗猫棒式定身转头追踪 + 突袭猛扑、三段式滚轮 3D 翻滚惯性、系统音量联动 `MEOW!`、静止自动绕行回归经典 `-45°` 栖息位，以及带防误触死区的闲置入睡循环。
- **5 套毛色与分毛色变调原声**：内置 `Black`、`Orange`、`Tuxedo`、`Snow`、`Tabby` 五款毛色，搭配 `AVAudioEngine` 播放 14 个原生猫声 MP3 资源并按毛色自动调节音高。
- **原生菜单栏控制 & 机制检视器**：常驻 macOS 菜单栏（全局快捷键 `⌘⌥P` 随时暂停/恢复），并内置三标签 **Mechanism & Sprites** 窗口，集成了物理毛线球沙盒、17 段精灵表浏览器与 360° 骨骼可视化转盘。

---

## 实时桌面互动反馈

| 输入 / 系统事件 | 猫咪实时行为 | 视觉特效与音效 |
| :--- | :--- | :--- |
| **移动指针** | 弹性速度跟随，在 `Walk` 与 `Run` 间平滑切换并带转弯侧倾；停下后自动绕行至右上经典 `-45°` 视角坐定 | 动态地面投影 · 360° 最短路径顺滑转向 |
| **左键 / 右键 / 中键点击** | 触发 `Left paw`、`Right paw` 或 `Both paws` 拍爪动作（若距离较远则先高速冲刺到位再出爪） | 放射状爪击冲击线 · `pat` / `pats` |
| **按住左键拖拽** | 抓住指针进入随拖拽速度变化的连续 `Drag` 动作 | 状态边沿触发 `rub` / `drop` 音效 |
| **滚轮 / 触控板滚动** | 蜷缩成 3D 毛球进入三段式物理翻滚（滚动 -> 惯性回正 -> 舒展弹跳） | 无缝循环 `roll` 音效 |
| **轻揉 / 左右逗猫 / 剧烈晃动** | 小幅轻揉触发 `Purr and turn`；宽幅左右摆动触发原地转头追踪并在停下时爆发猛扑；高速剧烈晃动触发 `Spin and fall` | 上升金色爱心 + 呼噜波纹 / 3D 环绕晕眩星星 · `purr` / `fall` |
| **调节 macOS 系统音量** | 通过 `CoreAudio` 实时监听键盘音量键、控制中心或静音切换，立即转向并张嘴 `Meow` | 手绘颤动线 `MEOW!` 气泡 · 防重复轮播 `meow1–4` / `mew1–2` |
| **指针静置闲置** | 自然过渡 `Sit` -> 半眯眼打瞌睡 -> `Lie down` -> `Sleep`；入睡后自动忽略 `< 8.5 pt` 桌面微震，轻动指针则触发伸懒腰 `Wake up` | 漂浮 `Zzz` · 渐入渐出 `sleep` 循环呼噜与醒来轻叫 |

---

## 五款毛色与个性化外观

- **五种毛色**：`Black`（琥珀圆环眼黑猫）、`Orange`（暖橘条纹猫）、`Tuxedo`（暗夜礼服猫）、`Snow`（冰蓝眼雪白猫）以及 `Tabby`（银灰虎斑猫）。
- **尺寸与追随模式**：支持 `60%–160%` 自由缩放、提供 `On cursor`（前爪精准对齐点击热点）与 `Companion`（偏置伴随）两种模式，以及独立零延迟目标点样式（`Off` / 经典黑白 `Dot` / 发光红点 `Laser`）。
- **分毛色音调引擎**：`AVAudioEngine` 根据不同毛色自动应用变速变调倍率（`Black 1.06x`、`Orange 0.88x`、`Tuxedo 1.04x`、`Snow 1.08x`、`Tabby 0.96x`），并配合自然音高抖动与指数平滑循环淡入淡出。

---

## 底层原理：3D 关节骨骼与 SDF 渲染管线

与传统桌面宠物直接播放位图序列不同，`CatCursorCore` 完全基于纯 Swift 与 `CoreGraphics` 实时计算每一帧：

1. **解析 3D 骨架与四肢 2-Bone IK（`CatSkeleton.swift`）**：实时解算骨盆、脊柱、胸腔、颈部、头部、双耳、四条二段式 IK 腿部与 12 节柔性尾巴，并经 22° 俯视正交 3/4 相机投影。
2. **9 部件 SDF 融球与 Marching Squares 轮廓提取（`CatRenderer.swift`）**：将身体各部位投射为定向 3D 椭球并在 9 部件 SDF 网格上平滑融合（保留锐利耳尖与蜷缩腹部填充），随后提取统一矢量轮廓绘制白色贴纸描边与边缘高光。
3. **分深度漫画级特效层**：支持前后深度分层的 3D 环绕星星、背部呼噜震动弧、手写抖动字体 `MEOW!` 气泡、漂浮 `Zzz`、上升爱心与爪击放射线。

---

## 原生菜单栏与机制检视器

- **菜单栏控制面板**：一键暂停/恢复（`⌘⌥P`）、切换毛色、调节大小（`60%–160%`）、选择 `On cursor` / `Companion` 与目标点样式（`Off` / `Dot` / `Laser`）、调节音量与单项反应开关，并可直接点击触发 `Meow`、`Purr`、`Spin`、`Stretch`、`Roll`、`Sleep` 演示动作。
- **Mechanism & Sprites 检视器**（原生三标签窗口）：
  - **Mechanism**：支持鼠标拖拽 360° 自由旋转的观察转盘、8 方向罗盘、17 段动画切换、逐帧时间轴拖拽、`0.25x` / `0.5x` / `1x` 变速播放，以及五色 `Show bones` 3D 骨骼叠加层。
  - **Sprite sheet**：17 段动画总览网格与逐帧展开视图，点击任意帧可直接跳转至 Mechanism 精调查看。
  - **Playground**：自动隐藏系统箭头的内置互动沙盒，配备可拨动的物理毛线球与左侧垂直音量条，方便随时测试各类反应。

---

## 下载安装与源码构建

### 安装 macOS 版

在[本仓库的发布页](https://github.com/hewinloose/cat-cursor/releases)查看可用安装包。如果当前版本没有提供 macOS 安装包，请按下方步骤从源码构建。

1. 下载对应的 `.dmg` 或 `.zip` 文件。
2. 打开磁盘映像或解压后，将 **`CatCursor.app`** 拖入 **`Applications`** 应用程序目录。
3. 由于安装包采用本地自签名（未使用付费 Apple Developer 证书公证），如首次打开遇到系统“已损坏 / 无法验证开发者”提示，在终端执行一次以下命令解除隔离标记即可：

```bash
xattr -dr com.apple.quarantine /Applications/CatCursor.app
open /Applications/CatCursor.app
```

### 从源码构建

环境要求：**macOS 14.0 (Sonoma)** 及以上、**Swift 6.0+** / Xcode Command Line Tools。

```bash
# 克隆仓库
git clone https://github.com/hewinloose/cat-cursor.git
cd cat-cursor

# 运行单元测试（16 项测试，覆盖全部 17 段动画、状态机、IK 与离屏渲染）
swift test --package-path macOS

# 编译 Release 版本、生成矢量 AppIcon.icns、打包音频资源并自签名输出 build/CatCursor.app
./macOS/scripts/build-app.sh

# 或编译 Apple Silicon + Intel 通用二进制版本
./macOS/scripts/build-app.sh --universal

# 启动菜单栏应用
open build/CatCursor.app
```

### 命令行校验与导出工具

```bash
# 校验 14 个内置猫声 MP3 资源是否全部正常加载解码
build/CatCursor.app/Contents/MacOS/CatCursor --verify-audio

# 导出 1024x1024 矢量贴纸应用图标 PNG
build/CatCursor.app/Contents/MacOS/CatCursor --export-icon icon.png 1024

# 生成 4x5 视觉 QA 检视图（覆盖多毛色、FX 特效与骨骼模式）
build/CatCursor.app/Contents/MacOS/CatCursor --render-qa-sheet qa-sheet.png
```

---

## 权限与快捷键说明

- **全局暂停 / 恢复快捷键**：`⌘⌥P`（支持在任意应用窗口中随时切换）。
- **开箱即用能力**：光标跟随、晃动/逗猫动作、闲置入睡与系统音量喵叫无需任何额外权限即可运行。
- **全局点击与滚轮响应**：如需在所有第三方应用内实时监听鼠标点击、拖拽与滚动，macOS 需要授予 **辅助功能（Accessibility）** 权限（`系统设置 -> 隐私与安全性 -> 辅助功能`）。未授权时，菜单栏面板底部会提供一键跳转入口。

---

## 项目结构

```text
cat-cursor/
├── macOS/
│   ├── Package.swift             # Swift 包入口
│   ├── Sources/
│   │   ├── CatCursor/            # 菜单栏、输入、音效与窗口
│   │   └── CatCursorCore/        # 骨架、动画、状态机与渲染
│   ├── Tests/                    # Swift 单元测试
│   └── scripts/build-app.sh      # 构建、打包与签名
├── Windows/
│   ├── Core/                     # 骨架、程序化动画与行为状态机
│   ├── Graphics/                 # SDF、轮廓、贴花与 Direct2D 绘制
│   ├── App/                      # Win32 浮层、托盘、设置与音频
│   ├── Tests/                    # 几何和交互回归检查
│   ├── build.ps1                 # 编译并生成单文件 EXE
│   └── README.md                 # Windows 使用与构建说明
├── Shared/
│   ├── Sounds/                   # 两端共用的 MP3 音效
│   ├── Package.swift             # SwiftPM 本地资源包
│   └── CatSounds.swift           # SwiftPM 音效查找
└── docs/media/                   # 文档图片和演示动画
```

---

## 致谢与许可

感谢 [wxwxOk](https://github.com/wxwxOk/) 开源 [Cat Cursor](https://github.com/wxwxOk/cat-cursor)。本项目基于其 macOS 版本开发，并新增了独立的 Windows 实现。

- Cat Cursor 官网：[https://www.catcursor.space/](https://www.catcursor.space/)
- 灵感来源：网页作品 [Cat cursor](https://cat-cursor-xi.vercel.app/)

本项目采用 [MIT 许可证](LICENSE)。

## 友链

### 社区

本开源项目已链接并认可 [LINUX DO 社区](https://linux.do/)。
