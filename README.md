<p align="center">
  <img src="resources/assets/map-previewer.svg" width="88" alt="Map Previewer">
</p>
<h1 align="center">Map Previewer</h1>
<p align="center"><strong>Minecraft 基岩版地图预览器 · 三维浏览、定点截图与存档检查</strong></p>
<p align="center">
  <a href="https://github.com/AllurixStudio/bedrock-map-previewer/releases/latest">下载</a> ·
  <a href="#窗口模式">窗口模式</a> ·
  <a href="#headless-模式">Headless 模式</a> ·
  <a href="#存档检查">存档检查</a> ·
  <a href="#构建">构建</a>
</p>

Map Previewer 直接读取基岩版存档目录、`.mcworld` 和 `.zip`。原存档只读，基础材质已内置，无需安装游戏或转换地图。

| 工具 | 用途 |
| --- | --- |
| `map-previewer` | 浏览地图、测距、剖切，或通过命令行渲染 PNG |
| `mp-inspect` | 查询维度、区块范围和指定坐标的方块状态，无需图形环境 |

## 窗口模式

从 [Releases](https://github.com/AllurixStudio/bedrock-map-previewer/releases/latest) 下载 Windows x64、macOS arm64 或 Linux x64 版本。启动 `map-previewer`，拖入地图文件或包含 `level.dat` 和 `db/` 的目录。按 `F` 查看全图，按 `Ctrl+K` 跳转到坐标。

| 视图 | 左键拖动 | 滚轮 |
| --- | --- | --- |
| 立体 | 绕画面中心旋转，按住 `Alt` 可绕点选位置旋转 | 前进或后退 |
| 透视 | 原地转向 | 前进或后退 |
| 俯视 | 平移地图 | 以指针为中心缩放 |

| 操作 | 快捷键 |
| --- | --- |
| 平移 | 中键或右键拖动，或 `Q` + 左键拖动 |
| 飞行 / 升降 / 调速 | `WASD` / `空格`、`左 Shift` / `=`、`-` |
| 俯视 / 切换立体与透视 | `T` / `P` |
| 选点 / 测距 / 返回移动工具 | `I` / `R` / `H` |
| 调整剖切高度 / 切换网格 | `[`、`]` / `G` |
| 截图 / 统计 / 帮助 | `F2` / `F3` / `F1` |

大地图采用工作集流式加载：首屏先提交镜头附近的页，后台按相机位置继续调度其余页。超过显存缓存预算的网格使用程序旁 `temp/` 的按需映射文件，不把整张地图复制到内存。远处页按屏幕误差切换为包围体代理，近处恢复完整方块几何；因此地图尺寸不再由单次 GPU 上传大小决定。关闭地图后临时文件自动清理。

### 大世界渲染策略

- **数据不受地图尺寸限制**：存档记录通过内存映射和页缓存读取，GPU 只保留当前工作集；超出预算的页从程序旁的临时映射文件绘制。
- **首屏优先**：交互模式先提交镜头附近的首批页，后台队列按镜头位置重排，移动镜头时优先补齐新的工作集。`--capture` 和 `--bench` 使用完整加载，保证验收覆盖全图。
- **屏幕误差驱动 LOD**：近处页绘制原始方块、透明排序和方块实体；远处页用页边界代理体，阈值随可见页数量自动提高。代理只改变远景几何细节，不改变存档数据。

保存地图后按 `F5`，在当前视角刷新有变化的区块。更换资源包后按 `Shift+F5` 完整重载。

## Headless 模式

`--capture` 在隐藏窗口中渲染，保存 PNG 后输出 JSON 并退出。需要支持 OpenGL 3.3 的图形环境。以下示例在程序目录中使用 PowerShell 7 运行，输出文件名须未被占用。

```powershell
$map = 'D:\Maps\示例世界.mcworld'

# 全图俯视
.\map-previewer.exe $map --top --clean --width 1920 --height 1080 --capture overview.png | Out-Host

# 固定机位，检查同一地点的前后变化
$view = @('--projection', 'spatial', '--at', 120, 72, 60, '--span', 80, '--yaw', 30, '--pitch', 35)
.\map-previewer.exe $map @view --clean --capture before.png | Out-Host
# 修改并保存地图后执行
.\map-previewer.exe $map @view --clean --capture after.png | Out-Host
```

`--at` 指定镜头瞄准点，`--span` 指定该处画面覆盖的垂直高度，单位为格。两者控制取景范围，不裁剪存档。

| 参数 | 说明 |
| --- | --- |
| `--top` / `--projection spatial` / `--projection perspective` | 俯视 / 立体 / 透视 |
| `--yaw` / `--pitch` | 水平角与俯仰角，单位为度。水平角 0° 朝 −Z，90° 朝 −X；俯仰角为正时向下看 |
| `--cut 64` | 隐藏 Y > 64 的方块，查看地下结构 |
| `--dimension` | `overworld`、`nether`、`end` 或维度 ID |
| `--root` | 指定压缩包内的存档根目录 |
| `--game-data` / `--rp` | 指定游戏数据目录 / 追加资源包目录，`--rp` 可重复 |
| `--clean` / `--strict` | 隐藏界面 / 遇到资源提示时以失败状态退出 |

## 存档检查

```powershell
$map = 'D:\Maps\示例世界.mcworld'
$world = .\mp-inspect.exe $map | ConvertFrom-Json
$world.dimensions | Format-Table id, columns, subchunks, bounds

.\mp-inspect.exe $map --auto              # 材质和网格统计
.\mp-inspect.exe $map --auto 120 72 60    # 指定坐标的方块、状态和贴图
```

`bounds` 按 `[minX, minY, minZ, maxX, maxY, maxZ]` 排列，包含边界。`--auto` 使用存档资源包及内嵌材质，也可替换为游戏数据目录。

## 构建

需要 C++20、CMake 3.25+、Ninja 和 Python 3.10+。在仓库根目录执行：

**Windows x64** · MSVC、Windows SDK、PowerShell 7

```powershell
python -B scripts/bootstrap.py --packaging
.\scripts\compile.ps1 -Target package
```

**Linux / macOS** · GCC 或 Apple Clang、SDL 和 OpenGL 开发环境

```sh
python3 -B scripts/bootstrap.py
python3 -B scripts/build.py --test --install
```

构建产物位于 `dist/`。平台预设见 [CMakePresets.json](CMakePresets.json)，自动构建见 [GitHub Actions](.github/workflows/build.yml)。

## 许可证

Map Previewer 的原创代码采用 [BSD-3-Clause](LICENSE) 许可证。第三方依赖和内嵌材质包 `resources/resource_pack.zip` 按各自的许可条款使用。
