-- 套用至 work/game-dev/save/game.db。
BEGIN TRANSACTION;

-- 近戰保留裝備遠程化時的原有投遞。
UPDATE magic SET 攻击范围类型 = 0 WHERE 编号 IN (10, 23, 45, 131);
UPDATE role SET 一星武功2 = 22, 二星武功2 = 22, 三星武功2 = 22 WHERE 编号 = 160;

-- 環形從施術者身邊擴散，扇形向前掃掠。
UPDATE magic SET 棋戰投遞 = 3 WHERE 编号 IN (2, 94, 95, 96, 102, 103, 108);
UPDATE magic SET 攻击范围类型 = 3, 棋戰投遞 = 3 WHERE 编号 = 7;
UPDATE magic SET 棋戰投遞 = 1 WHERE 编号 = 27;
UPDATE magic SET 攻击范围类型 = 1, 棋戰投遞 = 1 WHERE 编号 = 90;
UPDATE magic SET 棋戰投遞 = 1, 移动范围 = 3 WHERE 编号 = 14;
UPDATE magic SET 攻击范围类型 = 1, 棋戰投遞 = 1, 移动范围 = 2 WHERE 编号 = 55;

-- 連鎖武功逐一傳導。四門武功各自使用專屬特效。
UPDATE magic SET 棋戰投遞 = 2 WHERE 编号 IN (37, 77);
UPDATE magic SET 攻击范围类型 = 3, 棋戰投遞 = 2, 棋戰特效 = 481 WHERE 编号 = 21;  -- 玄冥神掌
UPDATE magic SET 棋戰投遞 = 2, 棋戰特效 = 485 WHERE 编号 = 73;  -- 持瑤琴
UPDATE magic SET 棋戰投遞 = 2, 棋戰特效 = 489 WHERE 编号 = 79;  -- 銀索金鈴
UPDATE magic SET 棋戰投遞 = 2, 棋戰特效 = 493 WHERE 编号 = 107; -- 九陰神功

COMMIT;
