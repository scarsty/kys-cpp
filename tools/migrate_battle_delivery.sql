-- 棋戰遠程投遞：0 短彈體、1 扇形氣浪、2 三節傳導、3 環形聲壓。近戰仍由實際操作判定。
BEGIN TRANSACTION;
ALTER TABLE magic ADD COLUMN 棋戰投遞 INTEGER NOT NULL DEFAULT 0 CHECK (棋戰投遞 BETWEEN 0 AND 3);
ALTER TABLE magic ADD COLUMN 棋戰彈速 INTEGER NOT NULL DEFAULT 220 CHECK (棋戰彈速 > 0);
UPDATE magic SET 棋戰投遞 = 1, 棋戰彈速 = 180 WHERE "编号" IN (6, 13, 21, 22, 24, 25, 26, 92);
UPDATE magic SET 棋戰投遞 = 2 WHERE "编号" = 18; -- 彈指神通：主目標後最多傳導兩名敵人。
UPDATE magic SET 棋戰投遞 = 3 WHERE "编号" = 92;
UPDATE magic SET 棋戰彈速 = 240 WHERE "编号" IN (17, 49);
COMMIT;
