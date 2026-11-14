# kys-cpp

金庸群侠传复刻版，为区别于其他语言的复刻版，添加后缀cpp。

<img src='https://raw.githubusercontent.com/scarsty/kys-cpp/master/pic/title.jpg' />

目前以 KYS 自走棋為主要玩法，使用原生 C++ 棋局流程與 YAML 戰鬥效果設定。保留主地圖、子場景與即時戰鬥場景；舊版 RPG 事件指令、Lua 腳本及影片播放已移除。

github：https://github.com/scarsty/kys-cpp

码云（不定期同步）：https://gitee.com/scarsty/kys-cpp

资源文件：<http://pan.baidu.com/s/1sl2X9wD>

这是一个以SDL为基础实现的2D游戏框架，同时相当于提供了一个使用该框架制作DOS游戏《金庸群侠传》移植版的范例。

目前的开发分支为“纸片金庸”，即利用2D贴图做出3D体验的尝试。可以参考“纸片马力欧”和“饥荒”的的效果。

## 如何编译

建议使用C++23。

Windows下建议先安装vcpkg，并在vcpkg目录中执行：
```bat
.\vcpkg install sdl3 sdl3-image[png] sdl3-mixer[fluidsynth,mpg123] sdl3-ttf sqlite3 libiconv asio picosha2 yaml-cpp opencv libzip glaze imgui[sdl3-binding,sdl3-renderer-binding]
Windows/MSVC 默认使用 SDL3_mixer 播放音频，不再依赖 BASS。
```
建议执行：
```bat
.\vcpkg.exe integrate install
```
获取子模块mlcc：

```shell
git submodule init
git submodule update
# 可选
git submodule update --remote --rebase
```
之后使用Visual Studio（尽量用新版）打开kys.sln，编译即可。工程为x64版本，如需要x86版请自行修改。

目前棋局存檔以 `scene + checkpoint` JSON 保存；離線對戰則直接使用同一份 checkpoint 資料。

Linux下编译参考doc目录中的文档。需注意没有联机对战部分。

对依赖的详细解释见doc目录中的“依赖库.md”。

简繁转换的词汇表取自OpenCC，但因为这个库的依赖太复杂，没有直接使用，而是自编了一个SimpleCC代替。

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

<img src='https://raw.githubusercontent.com/scarsty/kys-cpp/master/pic/1.png' />

<img src='https://raw.githubusercontent.com/scarsty/kys-cpp/master/pic/2.png' />

<img src='https://raw.githubusercontent.com/scarsty/kys-cpp/master/pic/3.png' />


## 其他

Special thanks to ReSharper C++ for its support to the open source community.

<img src='https://resources.jetbrains.com/storage/products/company/brand/logos/ReSharperCPP_icon.svg'>

Special thanks to WangZi, NiBa, HuaKaiYeLuo, XiaoWu, LiuYunFeiYue, ZhenZhengDeQiangQiang, SanDaShan, YangYubiao SB250 and SB750.

纪念金庸先生对武侠文化的贡献。
