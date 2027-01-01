# kys-cpp

金庸群侠传复刻版，为区别于其他语言的复刻版，添加后缀cpp。

除了经典的回合制战斗外，还包含半即时战斗（含进度条），以及两种完全即时战斗模式。即模仿黑帝斯和只狼的战斗系统。可以通过游戏中的设置选项来切换。

github：https://github.com/scarsty/kys-cpp

码云（不定期同步）：https://gitee.com/scarsty/kys-cpp

资源文件：<http://pan.baidu.com/s/1sl2X9wD>

## 目前的开发路线

目前计划新增 RTS 小队即时战术模式，采用固定斜俯视视角：通过点选、圈选友军，下达移动、指定目标攻击等命令，逐步加入编组、攻击移动和交战姿态。以少量武侠角色的站位与协作为重点，暂不涉及采集、建造或单位生产。详见[RTS 小队即时战术模式策划](doc/战斗模式RTS策划.md)。

## 现有模式

保留经典、半即时、黑帝斯和只狼等现有模式。“纸片”画法作为已有的显示实验保留，尝试用原有素材营造类似“纸片马力欧”和“饥荒”的立体效果。

## 如何编译

### Windows

Windows下建议先安装vcpkg，并在vcpkg目录中执行：
```bat
.\vcpkg install sdl3 sdl3-ttf sdl3-mixer[fluidsynth,mpg123] sdl3-image[png,webp] sqlite3 libiconv asio picosha2 yaml-cpp glaze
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

若提示找不到字体或资源，一般是资源根目录多套了一层；请确认传入的是具体游戏目录，而不是其上一级打包目录。

上面的方法不含播放视频功能。如需要此功能，例如播放开场动画，则需先编译smallpot的动态库，比较复杂，请与作者联系。

对依赖的详细解释见doc目录中的“依赖库.md”。

简繁转换的词汇表取自OpenCC，但因为这个库的依赖太复杂，没有直接使用，而是自编了一个SimpleCC代替。

### WebAssembly

先初始化子模块。Windows 需要 Emscripten SDK、vcpkg、Python 3、CMake 和 Ninja。在仓库根目录执行以下命令，`-GameDir` 指向含有 `config/kysmod.ini` 的游戏目录。

```powershell
$env:EMSDK = 'D:\projects\emsdk'
$env:VCPKG_ROOT = 'D:\projects\vcpkg'
.\wasm\build.ps1 -GameDir 'D:\games\kys-cpp-5in1\game'
python -m http.server 8765 --bind 127.0.0.1 --directory wasm/build/site
```

版本启用 `use_script=1` 时，需要对应的 `script/event-cifa` 脚本。如果五合一数据目录只有 `script/event/ka*.lua`，请在游戏数据的副本中加入[对应版本的 Cifa 脚本](https://github.com/scarsty/kys-script-dataset/tree/7632d749bce5b42a30602e18fe8209b896354a67/game/script/event-cifa)，然后把 `-GameDir` 指向副本。

打开 `http://127.0.0.1:8765/kys.html`。发布时一起上传 `kys.html`、`kys.js`、`kys.wasm` 和 `assets/`。浏览器按需下载资源包，并显示当前资源的下载进度。浏览器需要支持 WebAssembly 和 `DecompressionStream`。
为每个发布版本使用独立的 `-BuildDir` 和 `-SaveId`。同一版本更新时保留旧的哈希资源包，已打开的页面可能仍会请求它们。

浏览器将存档和配置保存在 IndexedDB 中。存档按站点（含端口）和版本标识隔离。版本标识默认取游戏目录名，也可以通过 `-SaveId` 指定。新版沿用相同站点和标识即可继续使用之前的存档。新游戏从资源包读取初始存档，退出游戏时会等浏览器写完待处理的存档和配置。

桌面和浏览器共用 `RunNode::run()` 的嵌套循环：输入由共享队列逐条派发，随后单独更新当前交互场景，再执行后台更新和绘制。浏览器版在帧间经由 Emscripten Asyncify 让出控制权，等待期间保留菜单、场景与 Cifa 脚本的调用栈。

### Android

提供了 Android Studio 的工程目录，建议用AI编译，里面可能有些目录需要调整一下。

### 其他平台

其他平台均没有正式的支持。一般来说，桌面系统（Mac、Linux等）都比较简单，虽然作者有这两种桌面系统，但不想弄。

此外，本项目没有任何支持需要破解或越狱的系统的计划，也不会考虑在任何App商店上架。

如果你在其他地方见到声称本项目支持其他平台，均为误传。

当然任何人都可以自己移植，且现在用AI会很简单。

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

目前的高清方案修改为：使用4x拼图，并加上一层动态效果（称为生态层和天气层）。

此方案由fyt000提交。

<img src='pic/dragon-coast.png' />

物品菜单
<img src='pic/2.png' />

黑帝斯战斗模式
<img src='pic/3.png' />

只狼战斗模式+纸片画法
<img src='pic/4.png' />

RTS战斗模式
<img src='pic/5.png' />

## 字体

不同的字体可能需要细微调整Font类中的y轴的位置。

## 剧情脚本

剧情脚本使用作者自己编写的类 C 风格脚本 Cifa（<https://github.com/scarsty/cifa>）执行。

## 其他

Special thanks to ReSharper C++ for its support to the open source community.

<img src='https://resources.jetbrains.com/storage/products/company/brand/logos/ReSharperCPP_icon.svg'>

Special thanks to GitHub Copilot, Codex and so on.

Special thanks to WangZi, NiBa, HuaKaiYeLuo, XiaoWu, LiuYunFeiYue, ZhenZhengDeQiangQiang, LSL_LSQ, LSL330, SanDaShan, YangYubiao, SB250 and SB750.

纪念金庸先生对武侠文化的贡献。

