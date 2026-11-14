# kys-tools

## abc

将旧版的存档，列表等转为cpp版。

包含扩大存档，转存档为数据库等。

具体用法参见doc中的“转换DOS版资源”。

## makeRanger

从xlsx文件生成存档。

用法为：
```
makeRanger.exe ranger.xlsx
```
会生成ranger.idx和ranger.grp两个文件。

## pack_smap_atlas.py

將 `tmp/asset-sources/smap` 下的完整來源打包為單個 atlas blob 和清單檔案，供 wasm 下減少檔案數使用。

默认用法：

```bash
python tools/pack_smap_atlas.py
```

会生成：

```text
output/assets/smap.atlas
output/assets/smap.atlas.json
```

執行時先讀取 `smap.zip`；正式套件使用 ZIP，完整來源與待檢查的 atlas 不放在執行目錄。


## pack_chess_smap_zip.py

根據棋局模式實際會用到的資源，從 `tmp/asset-sources/smap` 打包更小的 `smap.zip`。腳本會從 `ChessBattleMapCatalog.cpp` 讀取策劃過的戰鬥 ID，再由 `war.sta` 解析其戰場 ID，讀取 `warfld.idx` / `warfld.grp` 的戰場圖層資料，並合併主場景 `53` 的地形與事件資源，最後把需要的貼圖和 `index.ka` 寫入一個 zip。可用 `--source-dir` 指定另一份完整來源。

預設用法：

```bash
python tools/pack_chess_smap_zip.py
```

預設輸出：

```text
output/assets/smap.chess-battle.zip
```

如果要直接替換執行時讀取的套件，可以把輸出路徑改成 `work/game-dev/resource/smap.zip`。若要檢查另一份目錄，可用 `--battle-map-catalog` 指定對應的 `ChessBattleMapCatalog.cpp`。

天賦圖片、戰鬥特效與本機執行目錄的整理方式，請參閱 [runtime-assets.md](../docs/runtime-assets.md)。


## convert_index_ka_to_txt.py

将资源里的 `index.ka` 转成稀疏的 `index.txt`，供运行时直接读取。

文本格式为：

```text
12: 51, 59
13: 48, 60
```

默认只写入非零偏移；如果整份 `index.ka` 全是 `0, 0`，则默认不生成 `index.txt`。

默认用法：

```bash
python tools/convert_index_ka_to_txt.py work/game-dev/resource
```

脚本会递归处理目录下的独立 `index.ka` 文件和 `.zip` 资源包。默认会保留原始 `index.ka`；如果确认要切换到纯文本格式，可以加 `--remove-ka`。
