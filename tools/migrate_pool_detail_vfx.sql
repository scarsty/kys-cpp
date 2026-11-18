-- 棋池武功專屬分鏡，沿用既有的出招形式與彈速。
BEGIN TRANSACTION;
UPDATE magic SET 棋戰特效 = 441 WHERE 编号 = 14; -- 天山折梅手
UPDATE magic SET 棋戰特效 = 445 WHERE 编号 = 75; -- 大剪刀
UPDATE magic SET 棋戰特效 = 449 WHERE 编号 = 71; -- 裴將軍帖
UPDATE magic SET 棋戰特效 = 453 WHERE 编号 = 40; -- 金蛇劍法
COMMIT;
