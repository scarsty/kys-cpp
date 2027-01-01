# 龙版 4× 资源

使用已有的 KYS-CPP 龙版 2× 目录和苍龙编号美术包 `KYS-Dragon-HD.zip` 生成独立的 Windows 游戏。保留龙版的初始数据库、地图、剧情、战斗规则、音乐和菜单。安装器要求一个新目录，只复制初始档 `save/0.zip`。不要把本地游戏数据、存档或生成的资源提交到 Git。

![4× 编号图与头像，龙版小村开场](../pic/dragon-4x.png)

## 构建和安装

准备好 Visual Studio 2026 C++、已执行过 `vcpkg integrate install` 的 vcpkg 和 Python 3.10+。在仓库根目录的开发者 PowerShell 中运行。下面把依赖安装在当前仓库，避免改动其他项目的安装目录。

```powershell
git submodule update --init --recursive
$deps = "$PWD\vcpkg_installed"
vcpkg install --classic "--x-install-root=$deps" --triplet=x64-windows sdl3 'sdl3-mixer[fluidsynth,mpg123]' 'sdl3-image[png,webp]' sdl3-ttf sqlite3 libiconv asio picosha2 yaml-cpp glaze
msbuild kys.sln /t:Build /p:Configuration=Release /p:Platform=x64 /p:VcpkgTriplet=x64-windows "/p:VcpkgInstalledDir=$deps/" "/p:VCPKG_LIB_PATH=$deps"
python -m pip install 'Pillow>=9.1'
python tools/install_dragon.py D:\games\kys-cpp-2x\game-dragon D:\packs\KYS-Dragon-HD.zip D:\games\kys-cpp-dragon-4x
D:\games\kys-cpp-dragon-4x\play-dragon.bat
```

已有程序可以传 `--bin` 指定包含 `kys.exe` 和 DLL 的目录。更新程序时只需要替换新目录中的 `bin`。安装器不会覆盖已有目录。

此分支默认一并安装[环境和角色标注](Dragon-biomes.md)。双击 `demo-effects.bat` 可在六处实景对照光照和天气。正常游戏中打开「系統 → 遊戲配置」切换环境，或直接按 `\`、`[`、`]`。只要标准图库时，在安装命令末尾加 `--numbered-only`。两种安装使用相同的编号图、偏移和动作表。

## 给其他 MOD

- 在 `config/kysmod.ini` 的 `[game]` 下设置 `tile_scale = 4`。一格为 144 × 72 像素。标准画布默认为 1920 × 1080，用 `render_width` 和 `render_height` 调整。带环境包时，大地图和场景分别使用 640 × 360 与 800 × 450 逻辑视野，随窗口比例扩展，切换环境时保持机位。头像和物品保留原图，在界面中按逻辑尺寸绘制。
- 编号文件直接放在 `resource/smap`、`mmap`、`item`、`head`、`fight/fightNNN` 和 `eft/eftNNN`。每组只用一种图片格式。引擎优先读取同名 ZIP，其次读取目录。打包时图片和索引要放在 ZIP 根部。不要同时提供旧的同名 ZIP 或 2× 的 `*-earth.zip`。
- `index.txt` 使用 `编号: x, y`，`index.ka` 每项为两个小端有符号 16 位整数。偏移已经是物理像素。战斗组开启 `dragon_art` 时优先读取 `anchors.json` 的动作表和逻辑定位点。没有此文件或旧版只含接地点时，使用 `index.ka` 定位并读取 `fightframe.txt`，每行 `动作编号, 每方向帧数`。替换战斗组时整组复制图片和标注。
- 同号替换无需校验码。比如地块 154 可以放一张 `154.webp`，也可以用 `154_0.webp` 至 `154_7.webp` 做动画。单图优先。使用动画时移开同号单图。4× 的 `smap` 和 `mmap` 从 `_0` 起按序播放，每帧 100 毫秒，最多 10 帧。所有帧共用同一行偏移，改变构图时同步调整偏移和对应标注。
- 场景和战场共用 `smap` 的地面、建筑和偏移表。`warfld.idx` 和 `warfld.grp` 仍提供战场布局。战斗待机沿用每个方向首个有效动作的第一帧。安装器只使用高清包中的战斗动作，缺图清单见 `resource/fight/MISSING.md`。仅放大 2× 龙版独有的地图图块和特效。物品与头像直接补齐。
- 传统视角下的场景和战场按可见区域绘制。纸片战场将一张等距地面纹理直接投影到网格，4× 时最大为 9216 × 4608。显卡纹理上限较低时自动减半地面缓存尺寸，保留全图范围、人物和建筑原图以及 2× 版的相机视野。

## WebAssembly

直接把新建的 `game-dragon` 副本传给网页构建，不需要另一套图库。打包器会跳过个人存档，但会包含游戏配置，因此建议用刚安装的干净副本。使用全新的构建目录可避免带上旧版缓存包。在已设置 `EMSDK` 和 `VCPKG_ROOT` 的 PowerShell 中运行。

```powershell
./wasm/build.ps1 -GameDir D:\games\kys-cpp-dragon-4x\game-dragon -SaveId kys-dragon-4x -BuildDir build/web
python -B wasm/test_package_assets.py
node --test wasm/test_game_assets.cjs
```

将 `build/web/site/` 整体作为静态网站，正常入口是 `kys.html`，实景演示是 `kys.html?showcase=1`。`.wasm` 使用 `application/wasm`，`.pack` 按原字节提供，浏览器负责 gzip 解压。`assets/manifest.json` 应重新验证，带内容摘要的传输包可长期缓存。清单保留桌面版相对路径和文件内容。地图按图号排序后分组，每包目标为 512 KiB，战斗和特效按角色或招式分组。可见图块按需预取，最多同时预取六包。换版本想沿用同一组网页存档时保留 `SaveId`，不同 MOD 使用不同值。

## 验证

`python tools/test_install_dragon.py` 使用临时生成的小图验证覆盖、负偏移、动画分帧、存档隔离和目录保护。用 `tools/Test-McpStdio.ps1 -Executable <bin\kys.exe> -GameDirectory <game-dragon>` 验证真实启动和输入。进入新游戏后检查小村第一段对话、人物与墙的前后关系、背包图标、世界地图行走和战场。测试存档应放在独立副本中。
