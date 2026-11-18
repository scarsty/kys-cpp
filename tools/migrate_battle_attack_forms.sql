-- 棋戰投遞調整。共用武功資料的出招距離及其他模式的攻擊範圍維持原設定。
BEGIN TRANSACTION;
-- 百花錯拳、昊天掌沿用掌風素材。萬花劍法、六合刀法分別使用花瓣與刀弧波前。
UPDATE magic SET 棋戰投遞 = 1, 棋戰彈速 = 180 WHERE 编号 IN (10, 129);
UPDATE magic SET 棋戰投遞 = 1, 棋戰彈速 = 180, 棋戰特效 = 354 WHERE 编号 = 30;
UPDATE magic SET 棋戰投遞 = 1, 棋戰彈速 = 180, 棋戰特效 = 358 WHERE 编号 = 122;
-- 混元功、乾坤大挪移由自身向外擴散。
UPDATE magic SET 棋戰投遞 = 3, 棋戰彈速 = 180, 棋戰特效 = 350 WHERE 编号 = 90;
UPDATE magic SET 棋戰投遞 = 3, 棋戰彈速 = 180, 棋戰特效 = 362 WHERE 编号 = 97;
-- 吸星大法、逆運真經逐一傳導，保留各自的氣勁顏色。
UPDATE magic SET 棋戰投遞 = 2 WHERE 编号 IN (88, 104);
COMMIT;
