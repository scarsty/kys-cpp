# kys-cpp

金庸群侠传复刻版，为区别于其他语言的复刻版，添加后缀cpp。

除了经典的回合制战斗外，还包含半即时战斗（含进度条），以及两种完全即时战斗模式。即模仿黑帝斯和只狼的战斗系统。可以通过游戏中的设置选项来切换。

github：https://github.com/scarsty/kys-cpp

码云（不定期同步）：https://gitee.com/scarsty/kys-cpp

资源文件：<http://pan.baidu.com/s/1sl2X9wD>

## 目前的开发路线

目前计划新增 RTS 小队即时战术模式，采用固定斜俯视视角：通过点选、圈选友军，下达移动、指定目标攻击等命令，逐步加入编组、攻击移动和交战姿态。以少量武侠角色的站位与协作为重点，暂不涉及采集、建造或单位生产。详见[RTS 小队即时战术模式策划](doc/战斗模式RTS策划.md)。

已创建独立的 `BattleSceneRTS` 类，可在战斗模式设置中选择“RTS”（`game.battle_mode=4`）。支持鼠标左键拖框选择友军，右键点击敌人指定攻击，右键拖动地图及边缘卷屏。我方默认原地待命，受击时就地还击；地面移动指令尚未实现。

## 现有模式

保留经典、半即时、黑帝斯和只狼等现有模式。“纸片”画法作为已有的显示实验保留，尝试用原有素材营造类似“纸片马力欧”和“饥荒”的立体效果。

## 如何编译

Windows下建议先安装vcpkg，并在vcpkg目录中执行：
```bat
.\vcpkg install sdl3 sdl3-ttf sdl3-mixer[fluidsynth,mpg123] sdl3-image[png,webp] sqlite3 libiconv asio picosha2 yaml-cpp glaze boost-cobalt boost-context
```
建议执行：
```bat
.\vcpkg.exe integrate install
```
获取子模块：

```shell
git submodule sync --recursive
git submodule update --init --recursive
# 可选
git submodule update --remote --rebase --recursive
```
之后使用 Visual Studio （需安装“使用 C++ 的桌面开发”组件）打开 `kys.sln`，编译 `x64` 配置即可。当前工程使用 v145 工具集，Visual Studio 2026 已验证；如需要 x86 版请自行修改工程。

macOS下可使用Homebrew安装依赖：
```shell
brew install cmake sdl3 sdl3_image sdl3_ttf sdl3_mixer sqlite yaml-cpp glaze boost
```

同样建议先获取子模块：

```shell
git submodule sync --recursive
git submodule update --init --recursive
```

之后执行：

```shell
mkdir -p src/build
cmake -S src -B src/build
cmake --build src/build -j8
```

编译产物为 `src/build/kys`。

运行时需要提供资源目录，作为命令行参数。例如：

```shell
./src/build/kys kys-cpp-4in1/game
```

若提示找不到字体或资源，一般是资源根目录多套了一层；请确认传入的是具体游戏目录，而不是其上一级打包目录。

上面的方法不含播放视频功能。如需要此功能，例如播放开场动画，则需先编译smallpot的动态库，比较复杂，请与作者联系。

Linux下编译参考doc目录中的文档。需注意没有联机对战部分。

对依赖的详细解释见doc目录中的“依赖库.md”。

简繁转换的词汇表取自OpenCC，但因为这个库的依赖太复杂，没有直接使用，而是自编了一个SimpleCC代替。

## WebAssembly

先按上文初始化子模块。Windows 需要 Emscripten SDK、vcpkg、Python 3、CMake 和 Ninja。以五合一的 `game` 版本为例，在仓库根目录执行以下命令。首次构建会按 `wasm/vcpkg.json` 安装浏览器版本的依赖。

```powershell
$env:EMSDK = 'D:\projects\emsdk'
$env:VCPKG_ROOT = 'D:\projects\vcpkg'
.\wasm\build.ps1 -GameDir 'D:\games\kys-cpp-5in1\game'
python -m http.server 8765 --bind 127.0.0.1 --directory wasm/build/site
```

使用五合一原版 `game` 数据且启用了 `use_script=1` 时，请先确认所选数据目录包含 `script/event-cifa/691.cifa`（开场事件）。如果只有 `script/event/ka*.lua`，可以复制一份游戏数据，将[对应版本的 Cifa 脚本](https://github.com/scarsty/kys-script-dataset/tree/7632d749bce5b42a30602e18fe8209b896354a67/game/script/event-cifa)放入副本的 `script/event-cifa`，然后把 `-GameDir` 指向副本并传入 `-SaveId game`。其他版本需要各自匹配的脚本。

打开 `http://127.0.0.1:8765/kys.html`。发布时只需同目录的 `kys.html`、`kys.js`、`kys.wasm`、`game-data.js` 和 `game.data`。数据包包含所选目录的全部资源和已有存档。打包其他版本时请指定对应的数据目录。

浏览器启动时先从 IndexedDB 恢复存档和配置。首次读取的存档来自数据包，玩家保存后由浏览器中的版本覆盖。存档按站点（含端口）和版本标识隔离。版本标识默认取数据目录名，可用 `-SaveId` 指定。后续更新需沿用同一站点和标识才能继承进度。清除站点数据会删除浏览器中的存档。

新游戏始终读取本次发布的初始存档。多个标签页可以分别保存到不同槽位；写入同一槽位时，以最后提交的存档为准。从游戏菜单退出会等待待写入的存档完成，写入失败时可点击「重試」。

原生和浏览器共用 SDL3 的应用回调及 Boost.Cobalt 的 UI 流程。SDL 提交事件、推进界面并绘制，场景、对话、战斗和脚本可以在同一线程等待选择、动画帧或定时器。Cifa 在调用异步游戏操作时保留解释器调用栈。桌面用 Boost.Context，浏览器用 Emscripten fiber。

## MCP（CLI / stdio）

桌面版支持通过 `--mcp-stdio` 启动本地 MCP Server，提供游戏状态、UI 查询、键盘操作、鼠标点击和截图。配置、工具参数、坐标说明和测试方法见 [MCP 使用说明](doc/MCP.md)。

## 授权

以下文本，若中文和英文存在冲突，则以中文为准。

```
以 BSD 3-Clause License 授权发布，但是包含两个附加条款：
一般情况下，可以自由使用代码，也可自由用于商业。
但若将其用于金庸武侠题材的游戏，则严禁任何形式的牟利行为。

The source codes are distributed under BSD 3-Clause License license, with two additional clauses.
Full right of the codes is granted.
If the codes are used in Jin Yong's novels related games, the game is strictly prohibited for profit.
```

## 运行截图

2x高清素材图使用深度学习模型放大，增加了一点伪光照。

<img src='pic/1.png' />

<img src='pic/2.png' />

<img src='pic/3.png' />

<img src='pic/4.png' />

## 字体

不同的字体可能需要细微调整Font类中的y轴的位置。

## 剧情脚本

剧情脚本使用作者自己编写的类 C 风格脚本 Cifa（<https://github.com/scarsty/cifa>）执行。

## 其他

Special thanks to ReSharper C++ for its support to the open source community.

<img src='https://resources.jetbrains.com/storage/products/company/brand/logos/ReSharperCPP_icon.svg'>

Special thanks to GitHub Copilot.

Special thanks to WangZi, NiBa, HuaKaiYeLuo, XiaoWu, LiuYunFeiYue, ZhenZhengDeQiangQiang, SanDaShan, YangYubiao SB250 and SB750.

纪念金庸先生对武侠文化的贡献。

