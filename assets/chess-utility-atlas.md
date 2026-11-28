# 整備操作圖示來源

原有生成圖集保存在專案外的 `../asset-sources/chess-preparation/chess-utility-atlas.png`，不納入 Git。原始來源為 `tmp/asset-sources/preparation-icons/utility-atlas.png`，解析度 1024×1024。

圖集為 **3 欄 × 3 列**，採用前兩列的人物、佈陣、讀檔、存檔、搜尋、調度。第三列為未採用的變體。原先以兩列切圖會跨越格線及相鄰圖示，造成存讀檔輪廓失真。

執行 `python tools/pack_chess_utility_icons.py --utility-only`，從原稿重新縮放為 192×192 無損透明 WebP（22–27），遊戲再依按鈕尺寸縮放；不放大先前的 96×96 打包檔。

## 武學形態圖示

ImageGen 原稿與提示存於專案外的 `../asset-sources/chess-preparation/chess-attack-forms-atlas.png` 和 `chess-attack-forms-prompt.txt`。圖集為 3 欄 × 2 列，依序為近戰、遠程、扇形、環形、連鎖，右下留空。

執行 `python tools/pack_chess_utility_icons.py --attack-forms-only`，將白色剪影轉成 96×96 透明無損 WebP（50–54），寫入 `work/game-dev/resource/chess-preparation.zip`。檢視器以共用的象牙白顯示，圖示佔 20 個邏輯像素。
