# 龙版 4× 环境与角色标注

配套游戏包解压后即可使用。为现有 [4× 游戏](Dragon-4x.md) 添加环境效果时，将 `biomes/` 放在与 `resource/` 同一层的游戏目录，保留 `biomes/biome.json` 及其引用的图集。在 `config/kysmod.ini` 的 `[game]` 中设置 `tile_scale = 4` 和 `dragon_art = 1`。只使用标准编号图时，无需开启 `dragon_art`。

![网页版实景演示，小村夜雨与环境选项](../pic/dragon-biomes.png)

## 在游戏中切换

打开「系統 → 遊戲配置」，用左右箭头调整，选择「確認」保存。「取消」放弃本次修改。桌面版保存到游戏配置文件，网页版保存到当前 SaveId 对应的浏览器存储。以下三种快捷键在行走和对话时也能使用，会直接保存。

| 菜单 | 快捷键 | 配置项 | 可选值，按数字从 0 排列 |
| --- | --- | --- | --- |
| 環境效果 | `\` | `dragon_environment` | 經典、蒼龍 |
| 光照 | `[` | `time_mode` | 循環、白天、夜晚、黃昏 |
| 天氣 | `]` | `dragon_weather` | 自動、晴天、雨天、雷雨、雪天、薄霧、沙塵 |
| 水面倒影 | 菜单 | `dragon_reflections` | 關閉、開啟 |
| 環境細節 | 菜单 | `dragon_details` | 關閉、開啟 |

默认使用蒼龍、自动天气、倒影和细节。光照沿用已有的时间设置。经典模式仍使用同一份 4× 美术，保留 KYS-CPP 的光影和天气。调整灰显的天气、倒影或细节或按光照、天气快捷键会切回蒼龍。环境选项适用于大地图、场景和传统平面战场。纸片战场使用上游独立的投影、光照和天气。

## 六个实景示例

在程序目录执行 `./kys.exe ../game-dragon --showcase`，或打开网页版的 `kys.html?showcase=1`。演示读取初始场景并使用游戏的绘制代码，跳过开场剧情，不保存偏好或进度。

- 点击底部的上一景、下一景或使用左右方向键。空格也可前进。六景依次为小村夜雨、晴天海岸、雪山湖畔、薄雾山寺、沙尘大漠和郊外雷雨。
- 用 `\` 对照经典和蒼龍，用 `[`、`]` 切换光照和天气。演示中 `R` 切换倒影，`D` 切换细节，`H` 隐藏或显示工具栏，隐藏后点击画面也能恢复。按 Esc 退出。
- 切换地点会载入该地点的光照和天气预设，保留当前环境模式、倒影和细节开关。

## 给移植 MOD 的开发者和编程助手

1. 先使用标准编号图和偏移。地图正数图片字只除以 2 一次。已有解码图号可直接使用。空层、负数和地面 0 要按图层解释，例如大地图的 0 是海水底图。保留本地事件、行走、碰撞和存档。
2. 把 `biomes/` 放在游戏根目录，按**图库和图号**绑定材质。同一编号在不同图库可以是不同的图。数组位置、文件摘要及可选的 `source` 均不决定绑定。
3. 用相同键合并 `surfaces.json` 和 `interiors.json`。混合遮罩 `mask` 的尺寸等于实际图片尺寸，`relief`、`pane` 和接地线使用一半尺寸。建议先验证 `smap/154_0.webp` 的水纹与 `smap/494.webp` 的静止石块，再检查小村的墙面灯光和室内遮雨。
4. 完整包的 `resource/pack.json` 和各图库 `index.json` 提供尺寸、变体、遮罩和山体覆盖范围等可选信息。只有标准偏移和编号图片时，引擎会读取所用图号的尺寸。完整索引可减少首次进入地图时的解码，并保留原始 MMAP 对地面的覆盖信息。修改裁切或尺寸时要同步更新索引和遮罩。可移除过时的索引以回到自动测量。
5. 战斗动作、定位点和脚底接触点统一在 `resource/fight/fightNNN/anchors.json`。当 `dragon_art=1` 且 `tile_scale=4` 时，`frames` 的五个数字给出每个动作的每方向帧数，零表示缺招。每槽四个连续方向，`sprites` 按图号从 0 排列。`x,y` 是从零计的逻辑锚点，`feet` 可标相对锚点的单脚或双脚坐标，空数组表示腾空。无接地点时仍保留墙体遮挡。缺少 JSON 或旧文件只有接地点时才读标准动作表和偏移。动作表损坏或缺少引用图时，日志会指出该组，避免播错招。
6. 共享头像的角色可以用 `[dragon_role_portraits]` 的 `R111 = you-ju` 选择变体，其他 MOD 应按自己的角色表修改。招式光晕按 `resource/eft/index.json` 的 `clips` 起点加局部帧号查询。

| 编号图，路径相对于 `resource/` | `biomes/biome.json` 的绑定 |
| --- | --- |
| `smap/154_0.webp` 至 `154_7.webp` | 场景和战场共用 `scene` 中 `id = 154` |
| `mmap/154_0.webp` 至 `154_7.webp` | `world` 中 `id = 154` |

战场使用 `warfld` 的地面和建筑两层，保留自己的深度和遮挡规则。完整美术包还附有 `biomes/AGENTS.md`、`BIOMES.md` 和 `PORTING.md`。

## 截取固定时刻的地图

在仓库根目录运行。截图路径需为新文件，屏幕比例为 16 比 9。`--actor` 指定已解码的图号，地图使用 KYS-CPP 的 X、Y 顺序。场景和战场默认只截地图，大地图默认为 2508。可另加 `--no-details` 或 `--no-reflections`。

```powershell
$game = 'D:\games\kys-cpp-dragon-4x\game-dragon'
./x64/Release/kys.exe $game --capture-map village.png scene 70 9 31 --light night --weather rain --at-ms 3456 --size 1280x720
./x64/Release/kys.exe $game --capture-map coast.png world 220 267 --actor 2508 --light day --weather clear --at-ms 3456
./x64/Release/kys.exe $game --capture-map arena.png battle 28 31 38 --light golden --weather mist --at-ms 3456
```

下图是 Windows 版海滨夜雨。用 `world 220 267 --actor 2515 --light night --weather storm --at-ms 1200 --size 1920x1080` 可复现同一视角。

![海滨夜雨，1920 × 1080](../pic/dragon-coast.png)

## Dragon 高清渲染的 CPU/GPU 分工

Dragon 根据地图网格和图号，在运行时构建摄像机附近的地图画面，不依赖预先拼好的整张地面图。材质和基础光照主要由 CPU 计算；有硬件渲染后端时，GPU 负责纹理显示和部分图层混合。资源配置见 [Dragon 4× 编号图库](Dragon-4x.md)。

### CPU 侧计算流程

1. **底图合成**：按地图网格和绘制顺序，把摄像机附近的编号图块画到 CPU 内存中的 `SDL_Surface`。图库的 `index.json` 可补充尺寸等元数据，不是图块加载的前提。
2. **材质栅格化与过滤**：按图库和图号绑定地貌，再结合贴图遮罩与遮挡信息，生成单独的材质网格。网格记录水面、墙面等材质，以及阴影、反光程度、遮雨和天光等属性；随后对阴影、地貌边缘等数据做过滤。
3. **逐行着色**：用材质网格和当前昼夜、天气参数调整底图像素，例如让雨天铺装变暗、根据遮挡减弱天光、在水面叠加倒影，结果写回 CPU 侧的着色页面。滚动时可复用缓存页面的重叠区；条件允许时只重新着色，不重建底图与材质网格。重建任务可按条带分批推进。

```text
地图网格、高清图块、地貌遮罩
        ↓ CPU 合成底图、构建材质网格并着色
SDL_Surface 地图页
        ↓ 复制到 SDL 流式纹理
SDL_Renderer 显示地图并混合覆盖层
```

### GPU 侧工作与回退

`gpuLayers = true` 允许 SDL 使用硬件后端绘制地图纹理，并混合由 CPU 准备的夜灯、雨、洞穴和天空等覆盖层。若无法创建夜灯纹理，提交阶段会把夜灯直接画到 CPU 锁定的纹理表面。即使窗口使用 Direct3D 或 WebGL 加速，地图底图的材质与基础光照仍不由 GPU 着色器计算。

## 接入共享渲染库

桌面、Android 和网页构建都链接 [kys-map-effects](https://github.com/fyt000/kys-map-effects) 的同一提交。在仓库根目录运行 `git submodule update --init --recursive` 即可取得指定版本。CMake 目标和 C++ 命名空间均为 `kys::map_effects`，入口为 `#include <kys/map_effects.hpp>`。

- [MapEffects.cpp](../src/MapEffects.cpp) 从 KYS-CPP 读取地图、图库、偏移和设置。KYS-CPP 的坐标为列、行，传入 `Camera` 时交换顺序。地图和战斗帧每轴用 `round(offset / 4) - 1` 将标准偏移转换成逻辑像素，恰好一半时向远离零的方向取整。用 `numberedTile(MapKind::World, id)` 查询大地图可选标注，场景和战场分别用 `Scene` 和 `Battle`。
- [SpriteMetadata.cpp](../src/SpriteMetadata.cpp) 处理头像变体、战斗分帧接地点和招式标注。[MapCapture.cpp](../src/MapCapture.cpp) 与 [MapShowcase.cpp](../src/MapShowcase.cpp) 调用游戏内同一绘制入口。
- 共享库负责地貌、房间、光照、天气和 SDL 合成。游戏保留剧情、事件、交互和存档。收到 `DrawResult::Fallback` 时用原绘制路径。捕获 `kys::map_effects::Error` 时记录 `code()` 和诊断信息，停用本次运行中的环境效果，编号图仍可用。

保留同一个 `SdlMapTarget`，让共享库复用 GPU 上的地形，移动时只更新新露出的边缘和角色变化区域，分帧预载下一页。`terrainDensity` 根据输出、视野和纹理上限选择 2× 或 4× 采样。网页版在 1080p 及以下用 2× 采样，仍读取同一套 4× 图库。

更新渲染库时，先在库中构建并运行测试，再让两个游戏的 `kys-map-effects` 子模块指向同一提交。对照固定时刻的截图，确认效果后提交子模块指针。
