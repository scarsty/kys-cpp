# 4× 编号图库

注意：之所以采用苍龙逐日MOD进行高清化，是因为原版缺人物太多，而此MOD的人物比较全，方便MOD作者取用。

此MOD一般使用 `dragon`，或者 `We are dragons` 作为标记。

桌面版和网页版读取同一个游戏目录。使用已配好的 4× 游戏包时，解压到新目录，直接指定其中的 `game-dragon` 启动。美术包只含图片和标注，需要配套的地图、剧情和初始存档。

```powershell
./x64/Release/kys.exe D:\games\kys-cpp-dragon-4x\game-dragon
```

![苍龙逐日版小村开场](../pic/dragon-4x.png)

带有地貌和角色标注的游戏包可开启[环境效果](Dragon-biomes.md)。Dragon 高清包使用地图数据驱动的编号图运行时拼合，不需要主地图或场景的整图地面资源。普通编号图库按下列步骤配置即可。

## 给 MOD 作者

在 `config/kysmod.ini` 的 `[game]` 下设置以下选项。4× 地块为 144 × 72 像素，画布尺寸决定视野。示例中所有图库均为散图。

```ini
[game]
tile_scale = 4
png_from_path = 1
render_width = 1920
render_height = 1080
```

4× 模式下，主纹理随窗口放大到场景分辨率。以上配置在 1920 × 1080 窗口中直接绘制 1080p 地图，菜单和鼠标仍使用 1280 × 720 的逻辑坐标。Windows 优先使用 Direct3D 11。已有的 `renderer` 设置优先，例如 `renderer = direct3d12`。

- 场景和战场共用 `resource/smap/`，大地图用 `resource/mmap/`。战场布局仍来自 `warfld.idx` 和 `warfld.grp`。头像、物品、战斗和特效分别放在 `resource/` 下的 `head/`、`item/`、`fight/fightNNN/`、`eft/eftNNN/`。
- 同组图片统一使用 WebP 或 PNG。默认设置 `png_from_path = 0` 优先打开同名 ZIP，图片和索引应放在 ZIP 根目录。Dragon 高清包使用 `resource/pack.json` 和各图库的 `index.json` 描述图号、图片路径、尺寸、倍率、锚点以及可选的地图覆盖关系；全散图设置会跳过所有图库 ZIP。
- 替换地图图块时按图号命名，如 `154.webp`。动画从 `154_0.webp` 起连续编号，最多 10 帧，每帧 100 毫秒。单图优先，换成动画时要移开同号单图。各帧共用一组偏移。
- `index.txt` 每行写 `编号: x, y`，优先于 `index.ka`。二进制索引在 `4 × 图号` 处存两个小端有符号 16 位整数。两者都是物理像素偏移。
- Dragon 的 `index.json` 是独立的高清元数据格式，不是 `index.txt` 或 `index.ka` 的替代偏移表。地图图库使用 `sprites` 数组中的 `id` 绑定地图图号，`image` 指向 `mmap/` 或 `smap/` 图片，`width`、`height`、`scale` 记录源图尺寸和倍率，`x`、`y` 记录逻辑像素锚点；`world.overviewIndex`、`world.coveredCells` 和 `tilesets` 等字段用于主地图覆盖关系和场景连接地形。缺少这些可选字段时仍可使用标准编号图和传统偏移。
- 每个战斗组包含编号图、`index.ka` 和 `fightframe.txt`。动作表每行写 `动作编号, 每方向帧数`，未列出的动作没有帧。待机显示当前方向首个有效动作的第一帧。

### Dragon 运行时绘制

主地图仍由 `earth.002`、`surface.002`、`building.002` 和建筑坐标层决定布局。Dragon 渲染器按图号取用 `mmap` 高清图块，在摄像机附近合成并缓存地图画面；`mmap/index.json` 可补充尺寸和覆盖范围。场景与传统平面战场在本项目中共用 `smap` 图库，但分别使用自己的地图布局和遮挡规则。水面动画、连接地形、光照、反射和天气均在运行时处理，无需预绘整张地面图。字段示例及兼容规则见[图片资源](图片资源.md#dragon-高清方案)。

动画图块可写成 `154.webp` 或 `154_0.webp`、`154_1.webp` 等序列。单图优先，序列最多 10 帧；索引中的尺寸、倍率和锚点对同一编号的所有帧保持一致。

## WebAssembly

在已配置 `EMSDK` 和 `VCPKG_ROOT` 的 PowerShell 中指定同一份游戏目录。使用干净副本，保留初始存档。打包会包含游戏配置，跳过个人存档。

```powershell
./wasm/build.ps1 -GameDir D:\games\kys-cpp-dragon-4x\game-dragon -SaveId kys-dragon-4x -BuildDir build/web
```

发布 `build/web/site/`，入口为 `kys.html`。服务器应将 `.wasm` 作为 `application/wasm` 并按原字节提供 `.pack`。浏览器按需解压，清单保留桌面的相对路径。更新同一游戏时沿用 `SaveId`，不同 MOD 使用不同值。
