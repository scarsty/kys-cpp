-- 棋戰遠程投遞：0 短彈體、1 扇形氣浪、2 三節傳導、3 環形聲壓。近戰仍由實際操作判定。
BEGIN TRANSACTION;
ALTER TABLE magic ADD COLUMN 棋戰投遞 INTEGER NOT NULL DEFAULT 0 CHECK (棋戰投遞 BETWEEN 0 AND 3);
ALTER TABLE magic ADD COLUMN 棋戰彈速 INTEGER NOT NULL DEFAULT 220 CHECK (棋戰彈速 > 0);
UPDATE magic SET 棋戰投遞 = 1, 棋戰彈速 = 180 WHERE "编号" IN (6, 13, 21, 22, 24, 25, 26, 92);
UPDATE magic SET 棋戰投遞 = 2 WHERE "编号" = 18; -- 彈指神通：主目標後最多傳導兩名敵人。
UPDATE magic SET 棋戰投遞 = 3 WHERE "编号" = 92;
UPDATE magic SET 棋戰彈速 = 240 WHERE "编号" IN (17, 49);
-- 第一輪：寒霜掌浪、傳導劍氣與琴音環。
UPDATE magic SET 棋戰特效 = 334, 棋戰投遞 = 1, 棋戰彈速 = 180 WHERE "编号" = 5;
UPDATE magic SET 棋戰特效 = 338, 棋戰投遞 = 2 WHERE "编号" = 28;
UPDATE magic SET 棋戰特效 = 342, 棋戰投遞 = 3, 棋戰彈速 = 180 WHERE "编号" = 73;
-- 第二輪：六陽、空明、落英。
UPDATE magic SET 棋戰特效 = 346, 棋戰投遞 = 1, 棋戰彈速 = 180 WHERE "编号" = 8;
UPDATE magic SET 棋戰特效 = 350, 棋戰投遞 = 3, 棋戰彈速 = 180 WHERE "编号" = 15;
UPDATE magic SET 棋戰特效 = 354, 棋戰投遞 = 1, 棋戰彈速 = 180 WHERE "编号" = 12;
-- 第三輪：玄虛刀弧、太極環與伏魔金環。
UPDATE magic SET 棋戰特效 = 358, 棋戰投遞 = 1, 棋戰彈速 = 180 WHERE "编号" = 64;
UPDATE magic SET 棋戰特效 = 362, 棋戰投遞 = 3, 棋戰彈速 = 180 WHERE "编号" = 16;
UPDATE magic SET 棋戰特效 = 366, 棋戰投遞 = 3, 棋戰彈速 = 180 WHERE "编号" = 82;
COMMIT;
