# Windows 新增猫咪花纹指南

适用于**沿用现有体型和动作，只改变毛色、花纹和眼睛**的猫。若需求是折耳、短腿、长毛轮廓或不同尾长，先将体型变化单独设计和测试；本文的同轮廓验收不适用于改骨架。以下只涉及 Windows，不会自动扩展 macOS。

**推荐顺序：** 保存修改前基准图 → 填设计卡 → 追加编号和资源 → 实现所有部位 → 扩展测试 → 看实渲图和动作 → 验证保存。不要等画完正脸才决定背面、耳根和尾尖怎么处理。

## 1. 开工前：保存基准，填好设计卡

在仓库根目录打开 Windows PowerShell，准备好 [构建工具](README.md#构建)。先在**未改动的代码**上执行；后续命令沿用同一窗口。使用独立目录，避免覆盖运行中的 EXE。

```powershell
$run = Join-Path $PWD ('build\coat-check-' + [guid]::NewGuid().ToString('N'))
$before = Join-Path $run 'before'
$after = Join-Path $run 'after'
function Build-Coats([string]$dir) {
    powershell -NoProfile -ExecutionPolicy Bypass -File .\Windows\build.ps1 -OutputDirectory $dir
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $dir" }
}
Build-Coats $before
```

复制下面的卡片，每款猫填一份。**没有花纹的部位也写明“保持底色”**，不要把空白当默认行为。

```text
中文名 / CatCoat 枚举名 / 持久化编号：
桌面小尺寸下最容易认出的两个特征：
底色 / 耳尖 / 背部最深色 / 轮廓 / 眼睛 / 闭眼线 / 嘴色（RGB）：
头部：额头、眼周、口鼻、后脑；是否需要限制在正面？
耳朵：猫自身左、右耳的颜色；耳根分别接到哪一块头色？
躯干：背、腹、胸、左右侧斑块的位置与边缘软硬：
四肢：左前 / 右前 / 左后 / 右后，袜口高度和脚掌颜色：
尾巴：从根部 u=0 到尖端 u=1 的颜色、分界点：
预览色点 / 音高倍率 / 参考毛色 / 新增自动检查：
```

选最接近的实现作起点，不必复制整个渲染器：

| 想做的特征 | 现有参考 | 核心做法 |
| --- | --- | --- |
| 面罩、白色倒 V、重点色 | 布偶 `ragdoll` | 头部局部 `abs(x)` 控制对称，`y` 控制宽度，`z` 限定正面，避免后脑也出现白脸 |
| 不对称多色、左右耳异色 | 三花 `calico` | 头部用有符号的 `x`；躯干用三维斑块；明确重叠处谁覆盖谁。不要每帧随机撒斑 |
| 暖金或冷银渐层 | `goldenShaded` / `silverShaded` | 先从底色过渡到中间色，再压深毛尖。头顶、脊背和尾尖分别控制深度，腹部留浅 |
| 纯色、虎斑条纹 | 雪白 `white` / 橘猫 `orange` | 参考原版纯色填充或 [曲面条纹](Graphics/Surface.cpp)，不要同时再画一套重复条纹 |
| 面罩与深色四爪 | 暹罗 `siamese` | 按头部局部坐标渐变，四肢按到脚掌的距离变色，尾巴单独过渡到深色 |
| 红棕渐层、深背线 | 阿比 `abyssinian` | `ruddy()` 混合暖底色和深毛尖；用脊背高度和侧向距离限定背线 |
| 炭灰底和黑条纹 | 黑色虎斑 `blackTabby` | `Pattern` 提供底毛，`Palette::stripe` 交给 `drawMarkings()` 绘制额头、躯干、腿和尾纹 |

## 2. 按顺序接入：以第 13 款为例

当前配置编号：`0 black`、`1 orange`、`2 tuxedo`、`3 white`、`4 gray`、`5 ragdoll`、`6 calico`、`7 goldenShaded`、`8 silverShaded`、`9 siamese`、`10 abyssinian`、`11 blackTabby`。**只在末尾追加**，不要为了按品种排序而插入、重排或复用旧编号。下文的 `sealPoint`（编号 12）只是练习示例，与已发布的暹罗猫不同。

| 顺序 | 修改或核对的位置 | 完成标准 |
| --- | --- | --- |
| 1 | [Core/CatTypes.h](Core/CatTypes.h) · `CatCoat`、`coatCount` | 末尾追加 `sealPoint`，同时改为 `coatCount = int(CatCoat::sealPoint) + 1`。当前计数引用最后一个枚举，**不会自动追踪新末项** |
| 2 | [Graphics/CatRenderer.cpp](Graphics/CatRenderer.cpp) · `palette()`，对照 [Canvas.h](Graphics/Canvas.h) 的 `Palette` | 追加 `fur, rim, eye, lid, pupil, spinLight, spinDark, stripe, mouth, sticker`。`spinLight/Dark` 用 0–255 的 `Vec3`，常规颜色用 `rgb(0xRRGGBB)`；不叠加原版虎斑时 `stripe` 留空 |
| 3 | [Graphics/CoatPatterns.cpp](Graphics/CoatPatterns.cpp) · `Pattern` | 按下节处理头和耳、躯干、尾、腿。确认底色在图案创建失败时仍可辨识。仅纯色时显式选择纯色路径，不要靠换枚举顺序绕过花纹 |
| 4 | [App/Panel.h](App/Panel.h) · `kCoatItems`、[App/Panel.cpp](App/Panel.cpp) · `kCoatSwatches` | 两表按同一编号追加中文名与色点。托盘和设置页共用中文名。长度断言查不出顺序错误。右上角名称和色点取**当前款**，只有点击时才计算下一款 |
| 5 | [App/Audio.cpp](App/Audio.cpp) · `coatRate()` | 明确新增 `case`；无变调需求用 `1.0f`。倍率只影响播放，不需要复制音频资源 |
| 6 | [App/Settings.cpp](App/Settings.cpp) · `clampCoat()`，[App/Main.cpp](App/Main.cpp) · `showPanel()` 和桌面 `drawCat()` | 现有 INI 读写、XML 导入和切换都应沿用 `coatCount` 或同一个 `settings.coat`，通常不用改。不要写死新的最大编号 |
| 7 | [Graphics/Bitmap.cpp](Graphics/Bitmap.cpp) · `exportCoats()`，[耳根检查](Tests/EarRootCheck.ps1)，[构建脚本](build.ps1) | 毛色表按 `coatCount` 自动增加列，**测试不会自动增加覆盖**。按第 4 节扩展；保留 `exportSheet()` 里原五色的固定回归样本 |
| 8 | [Windows 说明](README.md)、[中文首页](../README_CN.md)、[英文首页](../README.md) | 更新 Windows 名称和数量、导出列数；不要把 macOS 的五款说明改成 Windows 的数量 |

### 最容易漏的一步：明确每个部位的返回值

当前 `drawCat()` 对 `tuxedo` 和 `ragdoll` 及之后的编号调用 `fillPattern()`。礼服猫的白胸和白袜只在对应的可见表面上着色，不能用整猫轮廓裁切平面色块，否则会穿过脸和前腿。`Pattern::shade()` 只判断“是否为金渐层”，否则按银渐层取色。**只追加调色板，或只写 `head()`，其他部位就可能变成银渐层。**

例如做一只浅底、深耳、正面面罩、深尾、浅腿的猫，可在 `Pattern::sample()` **现有部位分派之前**为新编号完整返回，或在已有分支逐一处理，二选一。以下是第一种写法的示意，需先注册枚举并设置 `base` 对应的底色：

```cpp
if (coat == CatCoat::sealPoint) {
    const auto dark = rgb(0x574038);
    if (part >= Rig::partSkull) {  // 头骨和两耳一起算，耳根连续
        const auto d = p - rig.head;
        const double x = hx.dot(d), y = hy.dot(d), z = hz.dot(d);
        const double face = ramp(.30, .80, z) * (1 - ramp(.38, .80, x*x + y*y));
        const double ears = ramp(.56, 1.20, y);
        return blend(base, dark, std::max(face, ears));
    }
    if (part == Rig::partBody) return base;
    if (part == Rig::partTail) {
        const double u = tailPosition(workspace.tailU[index], p);
        return blend(base, dark, ramp(.08, .75, u));
    }
    return base;  // 明确四肢保持底色
}
```

**复现实测示例：** 在 `palette()` 的 `colors[]` 末尾追加下列一项，记得给原末项补逗号。面板名称用 `L"海豹重点色"`，色点 `0x574038`，音高 `1.0f`。按第 4 节更新图宽和耳根测试。此示例曾在九款版 `5aba2a4` 的独立副本中验证构建和离线渲染；不要照搬当时的编号或图宽，也不要跳过桌面验收。

```cpp
{rgb(0xfff0dc), rgb(0xbb9988), rgb(0x89ddff), rgb(0x291e27), rgb(0x154377),
 {255,255,255}, {80,55,49}, {}, rgb(0x963748), rgb(0xe2d9d2)}
```

`ramp` 是平滑过渡，两个端点不能相等。示例中的数值是调色起点，不是所有品种通用的阈值。看实渲图调整；色块过硬先调过渡宽度，不要改耳朵尺寸。

## 3. 花纹如何贴住身体

- **位置来自真实表面。** `visibleSurface()` 为每个纹理采样点选深度最大的可见椭球。`fillPattern()` 已将它还原为三维点 `p`。在 `Pattern` 中使用这个点，不要按窗口坐标贴图，也不要再旋转一次 `yaw`。这样翻滚时背部不会变成腹部，前爪抬起时也能遮住胸纹。
- **头与身体不是同一个坐标系。** 头部沿用 `hx/hy/hz` 逆变换，已包含缩放和挤压；耳尖的局部 `y` 可能超过 1。躯干参考 `body()` 的 `rig.spine`、`side`、`rig.back`、`along`。耳朵左右用 `partEarL/R`，不要用屏幕左右。腿 1–4 对应 `FL/FR/BL/BR`，袜口可用到该腿 `foot` 的距离，注意这不是竖直高度。
- **取样不能依赖固定节数。** 高精度会增加耳朵截面和尾段中点。尾纹用 `workspace.tailU[index]` 得到初始 `u`，再用 `tailPosition(u, p)` 按邻近尾段测距修正，不要把椭球数组索引直接当作第几节。小尺寸和放大预览都要检查。
- **轮廓只画一次。** `drawCat()` 先得到原有 SDF（有符号距离场）轮廓，再用它裁切毛色，之后绘制脸、深度描边和特效。普通新品种只改取色规则，复用采样、裁切和遮挡，不复制骨架、改 IK 或把眼睛烘进纹理。

### 真实故障：为什么只看 Alpha 会漏掉耳根缺口？

![左耳根放大对比：上排修复前有浅色缺口，下排修复后连续](../docs/media/windows-ear-root-comparison.png)

从左到右：布偶、三花、金渐层、银渐层。上排的浅色点看起来像破洞，实际 **Alpha 都是 255**。之前仅对比轮廓能通过，颜色却错了。

1. [RigWorkspace.cpp](Graphics/RigWorkspace.cpp) 的 `buildEllipsoids()` 默认有 **9 个部件、11 个区段**。其中两段分别从最后一个耳截面连接到头骨，端点的部件编号不同。布偶猫、金渐层和银渐层沿用这 9 个部件，另有 5 段胸毛（中间下垂，两侧各两层外翘）、8 段脸颊和耳缘短绒、7 段尾缘毛尖。金渐层和银渐层的毛长约为布偶猫的一半，保留原尾姿；只有布偶猫使用额外的内弯尾姿。尾巴主体的渲染和贴地约束共用 `rig.tailRadius()`；毛尖不改变主体半径，按 `tailU` 继承所在尾段的渐变色。
2. 旧采样仅连接相邻且同编号的截面，跳过了这两段。轮廓仍在，未命中的纹理点却显示浅色 `base`。只采离散截面还会让耳尖出现横纹、蜷睡的尾巴出现锯齿。
3. 修复 `5aba2a4` 让 `visibleSurface()` 沿 `w.spans` 补采耳、尾和两条连接段；跨部件补采不覆盖已命中的头骨或耳朵，其他部件仍比较深度。**不要恢复同编号过滤、把相邻的任意部件连起来，或靠加粗描边遮洞。**

快速排查：固定同一姿态、角度、缩放和画布位置，分别看 RGB 与 Alpha。临时只把 `pixels.assign` 的未命中底色改为洋红；若缺口跟着变色，检查连接段。另一次只把尾巴标绿；正面两耳间的竖条若跟着变色，就是后方尾巴，先看骨架确认遮挡，别移动耳朵。逐次只改一个条件，提交前还原诊断颜色。不同列的抗锯齿可能有小差异，严格逐像素对照要在同一坐标重绘。

## 4. 验收：先证明测试能抓错，再看成品

**扩展耳根检查。** 当前 `EarRootCheck.ps1` 要求图宽为 `12 × 320`，检查 `5..11` 共 14 处耳根。使用第一行 `idle`、进度 `.08`、正面、每单位 127 像素、每格 320。左右各取局部 `x=117,204`，沿 `y=129..136` 确认不透明，并检查 RGB 均值峰值比两端较亮者高出是否超过 35。另有暹罗、阿比和黑色虎斑的特征色检查，不能代替其他视角的验收。

- 同步修改测试的预期图宽和提示文字。若新款应是连续深色耳根，将测试编号扩展到新款，例如 `5..12`，此时应有 13 列、16 处耳根。用同尺寸的临时故障样本确认测试能发现缺口，恢复后再验证通过；不要让图宽不匹配代替缺口检测。
- 浅色耳朵、正常白斑或双色边界恰好落在采样线上时，为新款选稳定区域和符合设计的颜色断言，保留旧款阈值。不要为让测试通过而整体放宽标准。若调整导出格宽、姿态或缩放，重新标定采样点。
- 每款至少另验一个**独有特征**，例如正面有面罩而背面没有、左右耳颜色不同、尾尖比尾根深。这样才能发现“有新名字，画出来却是银渐层”。

改完后在同一 PowerShell 窗口运行：

```powershell
Build-Coats $after
foreach ($name in 'preview.png','ear-views.png') {
    $old = (Get-FileHash (Join-Path $before $name)).Hash
    $new = (Get-FileHash (Join-Path $after $name)).Hash
    if ($old -ne $new) { throw "Review changed baseline: $name" }
}
# 只复查已导出的毛色图，调测试时不用重编译
powershell -NoProfile -ExecutionPolicy Bypass -File .\Windows\Tests\EarRootCheck.ps1 -Sheet (Join-Path $after 'coats.png')
if ($LASTEXITCODE -ne 0) { throw 'Ear root check failed' }
```

`preview.png` 仍是原五色动作基准，`ear-views.png` 是黑猫视角基准；哈希不同先对比解码后的像素，排除 PNG 元数据差异。**不要比较新旧整张 `coats.png` 的哈希**，因为新增列必然改变图片；应对比相同位置的旧列，并单独查看新增列。

### 提交前逐项打勾

- [ ] 构建无新增警告；核心测试、耳根检查通过。`--verify-audio` 只解码不播放；构建遇到返回码 3 只警告，不代表全部音效解码成功。
- [ ] `coats.png` 宽 `320 × coatCount`、高 `320 × 6`，各格非空且不触边。逐行看：正面待机 0°、行走 −53°、右爪 40°、背面待机 145°、蜷睡 −70°、翻滚 35°。新增列能辨认，旧列没有意外变化。
- [ ] 用动作检视连续转一圈，重点停在 −120°、−65°、−30°、0°、25°、65°、142°。放大看双耳根、耳尖、后脑、脖子、尾尖；小尺寸看脸和眼睛。检查闭眼、抬爪、睡眠、翻滚和快速转身时是否有穿色、漂移、闪烁或锯齿。
- [ ] 在精灵表中用下拉框逐款选择，再点击右上角按钮循环一轮（含末项回到黑猫）。每次核对实际画出的名称、色点和图片与下拉框一致，长名称不截断。只检查保存值会漏掉页头错位。
- [ ] 桌面按 60%、100%、160% 检查，设置预览、精灵表与桌面一致。重启仍是上次选项，旧编号不变。若已有实例，先用独立目录做离线导出；未经同意不结束用户进程，不用第二个实例冒充独立测试。
- [ ] 交付时附新款正面、侧面、背面和一个动作，记录测试结果及未测项。构建不会替你检查动态花纹、设置持久化或实际桌面效果。
