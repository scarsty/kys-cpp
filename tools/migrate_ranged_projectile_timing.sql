-- 棋池遠程招式。沿用武功本身的彈速欄位，裝備與羈絆仍可覆寫。
BEGIN TRANSACTION;
-- 雪山以冰鋒收成碎晶，辟邪以窄劍光直刺；起手與命中沿用同組原畫。
UPDATE magic SET 棋戰特效 = 277, 棋戰彈速 = 185 WHERE "编号" = 35;
UPDATE magic SET 棋戰特效 = 249 WHERE "编号" = 48;
-- 重劍、大剪刀、龍象掌勁多留一拍。
UPDATE magic SET 棋戰彈速 = 150 WHERE "编号" IN (45, 75, 103);
-- 斗轉的旋勁與兩種毒勁較緩。
UPDATE magic SET 棋戰彈速 = 165 WHERE "编号" IN (43, 95, 128);
-- 劍弧、蛇形與鞭梢有足夠時間看清輪廓。
UPDATE magic SET 棋戰彈速 = 185 WHERE "编号" IN (27, 29, 34, 40, 78, 79);
COMMIT;
