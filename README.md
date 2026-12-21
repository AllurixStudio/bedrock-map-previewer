<p align="center">
  <img src="resources/assets/map-previewer.svg" width="88" alt="Map Previewer">
</p>
<h1 align="center">Map Previewer</h1>
<p align="center"><strong>拖入基岩版存档看全图，或用一条命令拍下指定地点。</strong></p>
<p align="center">
  <a href="https://github.com/AllurixStudio/bedrock-map-previewer/releases/latest">下载最新版</a> ·
  <a href="#快速上手">快速上手</a> ·
  <a href="#窗口模式">窗口模式</a> ·
  <a href="#headless-模式">Headless 模式</a> ·
  <a href="#检查存档">检查存档</a> ·
  <a href="#从源码构建">从源码构建</a> ·
  <a href="#常见问题">常见问题</a>
</p>

Map Previewer 是一个只读的 Minecraft 基岩版地图预览器。它直接读取存档目录、`.mcworld` 和包含存档的 `.zip`，自动识别维度与区块范围。做地图时可以边改边按 **F5** 检查，也可以让脚本固定取景，批量生成修改前后的对照图。

| 我要做什么 | 使用入口 | 结果 |
| --- | --- | --- |
| 逛地图、绕着建筑看、量距离、看地下 | `map-previewer.exe` | 交互窗口 |
| 拍整图或复拍一个地点 | `map-previewer.exe --capture` | PNG 和渲染统计，完成后退出 |
| 查存档规模、维度、方块状态和材质 | `mp-inspect.exe` | JSON 或坐标查询文本，无需打开预览窗口 |

## 快速上手

1. **Windows x64**：运行 `-setup.exe` 安装到可写目录，或完整解压 `-portable.zip`。从源码构建时，两种发行件都在 `dist/packages/`。
2. 双击 `map-previewer.exe`，将地图拖到窗口。选择目录时，通常选同时包含 `level.dat` 和 `db/` 的那一层。包里有多个世界时，从列表选择。
3. 按 **F** 看全图。从 `v1.0.1` 起，预览器和检查器各自内嵌完整的基础材质，无需另装游戏或携带 `resource_pack/` 文件夹。需要换贴图时，在右上角「更多 → 选择游戏资源目录」指定自己的游戏数据。

以下示例使用 **PowerShell 7**。在两个 EXE 所在目录执行，先把 `$map` 换成你的存档路径。路径可以包含中文和空格。

```powershell
$map = 'D:\Maps\示例世界.mcworld'
$viewer = (Resolve-Path .\map-previewer.exe).Path
```

## 窗口模式

```powershell
& $viewer $map
```

首次打开主世界，镜头位于出生点的 X/Z、Y=128；没有有效出生点时取地图中心的 X/Z。正常退出或切换存档后，启动页会列出最近打开的地图，重新进入时恢复位置和朝向。想直接查看某个地点，可以在启动命令后加 `--at 120 72 60 --span 80 --yaw 30 --pitch 35`。

| 模式 | 左键拖动 | 滚轮 |
| --- | --- | --- |
| **立体** | 绕画面中心旋转；按住 `Alt` 拖动可绕鼠标按下的表面转 | 沿视线前进或后退 |
| **透视** | 保持相机位置，原地转头 | 沿视线前进或后退 |
| **俯视** | 平移地图 | 以鼠标所在位置为中心缩放 |

在立体模式按 `F` 后，镜头围绕整张地图的中心旋转。移近后，先把要看的建筑放在画面中央，再从任意位置拖动即可绕它查看。画面中央是天空时会沿用上一次的距离。想绕某个屋角旋转，按住 `Alt` 再从屋角起拖。立体和透视的滚轮都移动相机，视场角不变。

| 操作 | 按键 |
| --- | --- |
| 平移、靠近 | 按住鼠标中键（滚轮）拖动，或右键拖动、`Q` + 左键拖动；左键双击靠近 |
| 移动、升降、调速 | `WASD`、`空格` / `左 Shift`、主键盘 `=` / `-`（1–1024 格/秒） |
| 全图、俯视、切换立体与透视 | `F` / `Home`、`T`、`P` |
| 跳到坐标、选点、测距、返回移动工具 | `Ctrl+K`、`I`、`R`、`H` |
| 逐层剖切、图层、流体、网格 | `[` / `]`、`L`、`V`、`G` |
| 截图、隐藏界面、统计、帮助 | `F2`、`Tab`、`F3`、`F1` |
| 收藏视角、轮换收藏、切换抗锯齿 | `B`、`M`、`F6` |

**改完地图后**，先保存到原路径，再按 `F5`。程序会比较子区块，更新受影响的页面和邻接面。更换外部材质或需要完整重读时按 `Shift+F5` 或 `Ctrl+R`。刷新保留镜头；失败时仍能看旧画面，修复文件后可重试。

## Headless 模式

`--capture` 启用隐藏窗口渲染，`--clean` 仅隐藏界面。渲染需要能创建 OpenGL 3.3 上下文的图形环境。自动截图不读写最近地图记录。输出目录要先创建，文件名必须是新的。

### 拍整张地图

```powershell
$out = Join-Path $PWD ('captures-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $out | Out-Null
& $viewer $map --top --clean --width 1920 --height 1080 `
    --capture "$out\overview.png" | Out-Host
```

### 按坐标和角度复拍

```powershell
$view = @('--projection', 'spatial', '--at', 120, 72, 60, '--span', 80,
          '--yaw', 30, '--pitch', 35, '--width', 1600, '--height', 900, '--clean')
& $viewer $map @view --capture "$out\before.png" | Out-Host
if ($LASTEXITCODE -ne 0) { throw '截图失败' }

# 修改并保存地图后，沿用同一组参数，换一个文件名。
& $viewer $map @view --capture "$out\after.png" | Out-Host
```

**`--at` 是画面瞄准点，`--span` 是该点所在平面上的画面垂直跨度，单位为格。** 例如 `--span 80` 配合 16:9 画幅，对应约 142 × 80 格的取景。它们控制镜头，仍会读取所选世界和维度，不能用来限制只加载某几个区块。

| 参数 | 用法 |
| --- | --- |
| `--projection spatial` / `--projection perspective` | 立体 / 透视；离线截图省略投影参数时使用斜向正交视图。正俯视用 `--top` |
| `--yaw` / `--pitch` | 角度制。水平朝向 `0` 看向 −Z，`90` 看向 −X；俯仰为正向下看。默认 `-26` / `47` |
| `--width` / `--height` | 窗口尺寸，默认 `1440 × 900`；高 DPI 环境以实际帧缓冲尺寸为准 |
| `--cut 64` | 隐藏方块坐标 Y 大于 64 的部分，可检查地底空间 |
| `--dimension overworld` | 也支持 `nether`、`end` 或数字维度 ID |
| `--root "worlds/level"` | 选择压缩包内的存档根目录；有多个候选时按提示指定 |
| `--game-data <目录>` / `--rp <目录>` | 指定游戏数据 / 追加资源包目录，`--rp` 可重复 |
| `--strict` | 遇到缺失或近似资源等提示时停止，适合自动验收 |
| `--bench 120` | 隐藏窗口测量近景与总览，输出 JSON；与 `--capture` 合用时生成 `-local.png` 和 `-overview.png` |

脚本调用 Windows 图形程序时可用 `| Out-Host` 等待它退出，或用 `| ConvertFrom-Json` 接收标准输出。普通截图成功后可读取 `world`、`subchunks`、`visible_pages`、`renderer`、`notes` 等字段。自动化应同时检查退出码和新文件是否生成。

## 检查存档

`mp-inspect` 是只读命令行工具，不创建图形窗口。第一次接触陌生地图，先用它查边界，再选取 `--at` 坐标。

```powershell
$info = .\mp-inspect.exe $map | ConvertFrom-Json
$info.dimensions | Format-Table id, columns, subchunks, bounds

# 增加材质和网格统计；提供三个整数时，改为打印该位置的方块和贴图。
.\mp-inspect.exe $map --auto
.\mp-inspect.exe $map --auto 120 72 60
```

`--auto` 与预览窗口共用资源查找规则，也可以将它替换成游戏数据目录。`bounds` 顺序是 `[最小 X, 最小 Y, 最小 Z, 最大 X, 最大 Y, 最大 Z]`，表示已存储区块的范围，包含边界。坐标查询可以连续传入多组 `X Y Z`。

## 从源码构建

Windows x64 需要 MSVC 的 C++ 桌面开发工具、Windows SDK、CMake 3.25+、Ninja、Python 3.10+ 和 PowerShell 7。独立检出当前仓库即可，构建时无需游戏存档、已安装的游戏或其他项目源码。

```powershell
# 在仓库根目录执行。首次准备依赖需要联网，已有完整缓存时可加 --offline。
python -B scripts/bootstrap.py --packaging
.\scripts\compile.ps1 -Target package
```

**内嵌材质**：Git 已收录 [`resources/resource_pack.zip`](resources/resource_pack.zip)。[CMake](cmake/Vanilla.cmake) 在配置时校验 SHA-256，构建时由[生成脚本](scripts/embed_pack.py)读取 ZIP，按路径生成只读索引和连续的文件数据，分别链接进两个程序。运行时直接从内存查找并按需解码图片，不解压到磁盘。ZIP 缺失、摘要不符或索引不完整都会中止构建。

更新基础材质时，把 `blocks.json`、`manifest.json`、`textures/` 和 `font/` 直接放在 ZIP 根目录，避免额外嵌套 `vanilla/`。核对内容后同步更新 `cmake/Vanilla.cmake` 的 SHA-256，将 ZIP 与校验值一起提交。

`package` 使用 C++20、MSVC x64 和静态运行库 `/MT`，依次执行 Release 编译、CTest、安装和打包。开发时用 `-Target build`、`-Target test` 或 `-Target check-format`。有现成的 x64 开发者环境也可以直接运行 `cmake --workflow --preset windows-package`。

**其他构建环境**：Windows 可使用 VS 2026（v145）或 VS 2022（v143）。独立工具链的根目录应包含 `VC/` 和 `Common7/`，可将绝对路径写入本机 `.deps/msvc-tools.txt`。构建脚本依次使用 `MP_MSVC_TOOLS`、已激活的 x64 开发者环境、本机路径配置、缓存或 Visual Studio 自动发现。切换工具链时先清理对应的 `build/<预设名>/`。Linux 和 macOS 请安装 C++20 编译器、CMake、Ninja、Python 3 及 SDL 和 OpenGL 所需的平台开发库，再运行 `python3 -B scripts/bootstrap.py` 和 `python3 -B scripts/build.py --test --install`。脚本按平台选择 `linux-release` 或 `macos-release` 预设。

| 目录 | 内容 |
| --- | --- |
| `dist/portable-x64/` | 两个内嵌材质的程序和许可证 |
| `dist/packages/` | 安装程序、便携 ZIP 和 SHA-256 校验文件 |
| `src/blocks/`、`src/storage/`、`src/terrain/` | 方块与材质解析、存档和 NBT 读取、地形网格 |
| `src/streaming/`、`src/render/`、`src/view/` | 分批加载、GPU 渲染、相机 |
| `src/app/`、`src/ui/`、`src/platform/` | 应用流程、RmlUi 和平台集成 |
| `tools/`、`resources/`、`tests/` | 命令行工具、内嵌资源和回归测试 |
| `cmake/`、`scripts/`、`packaging/` | 依赖准备、构建模块和安装包制作 |

### 自动构建与发布

[GitHub Actions](https://github.com/AllurixStudio/bedrock-map-previewer/actions/workflows/build.yml) 在 `main` 推送、PR、手动运行和正式版本标签推送时构建 Windows x64、Linux x64 和 macOS arm64。三端从 `deps.lock.json` 校验依赖，运行同一套隐藏窗口和检查器测试。上传前，三端都用[归档检查器](tests/verify_resource_pack.py)分别校验两个可执行文件中的内嵌数据是否与源码 ZIP 的全部文件逐字节一致，并拒绝额外的外置材质。Windows 另外核对安装目录与便携包是否一致，并验证重装与卸载。测试驱动只在构建目录中使用。

普通构建的产物在对应运行的 **Artifacts** 下。推送与 `CMakeLists.txt` 版本一致的 `v主版本.次版本.修订号` 标签后，全部平台通过才会创建 GitHub Release，附 Windows 安装程序、便携 ZIP、Linux 和 macOS 的 `.tar.gz` 及 `SHA256SUMS.txt`。Linux 和 macOS 的归档包含两个内嵌材质的程序和许可证，解压后运行 `./map-previewer` 或 `./mp-inspect`。

## 常见问题

**可以删除旧的 `resource_pack/` 目录吗？** 使用内嵌版后，程序旁由旧版生成的基础材质可以移除。先确认不用旧程序、该目录没有自己的修改。源码中的 `resources/resource_pack.zip` 是构建输入，必须保留。旧版 `v1.0.0` 没有内嵌材质，可在「更多 → 选择游戏资源目录」选择游戏的 `data` 目录。

**如何换材质？** 窗口和离线截图按以下优先级查找：`--rp` 追加的资源包（后指定者优先）→ 存档启用的资源包 → 手动选择或用 `--game-data` 指定的游戏数据 → 内嵌材质。`mp-inspect <地图> --auto` 使用存档资源包和内嵌材质，改用目录参数可指定游戏数据。程序不再自动读取旁边的 `game-data.txt`、`resource_pack/` 或环境变量 `MAP_PREVIEWER_GAME_DATA`。更换外部资源文件后用 **Shift+F5** 完整重载。

**“资源提示”是缺了多少个方块吗？** 数字表示去重后的加载或渲染提示条数，同种方块的同一问题出现多次通常只计一次。窗口的统计面板显示部分提示；用 `--clean --capture` 查看输出 JSON 的 `notes`，用 `--strict` 让自动验收遇到提示时失败。

普通冰和霜冰使用半透明贴图，浮冰和蓝冰保持不透明；霜冰按开裂阶段选择贴图。冰水叠层会根据观察位置调整绘制顺序。玄武岩的端面方向读取 `pillar_axis`。

窗口与离线截图均按存档中的方块状态和方块实体绘制双面告示牌、旗帜、盆栽、饰纹陶罐、配对箱子和骷髅头等。只改文字或图案也可按 **F5** 刷新。字体和贴图来自所选资源包；缺少字库、贴图或未识别的方块仍会提示。静态预览不模拟游戏动画或粒子。

**存档和缓存放在哪里？** 原存档只读。运行时副本在程序旁的 `temp/`，正常退出后清理。最近 12 条地图记录保存在 `recent-maps.json`，请将程序安装或解压到可写目录。窗口内 `F2` 截图默认放到系统图片目录，脚本截图则使用 `--capture` 指定的路径。

**没有图形桌面能运行吗？** 只查存档用 `mp-inspect`。Headless 截图使用隐藏的 SDL/OpenGL 窗口，仍需要图形驱动和可用的显示环境。Windows x64 已实机验证；Linux 和 macOS 预设尚未在对应平台实测。
