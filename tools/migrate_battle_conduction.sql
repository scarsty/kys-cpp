-- 傳導每跳的最終傷害衰減共用 80% 總減傷上限；不是武功威力或複利衰減。
BEGIN TRANSACTION;
ALTER TABLE magic ADD COLUMN 棋戰傳導跳數 INTEGER NOT NULL DEFAULT 2 CHECK (棋戰傳導跳數 >= 0);
ALTER TABLE magic ADD COLUMN 棋戰傳導距離 INTEGER NOT NULL DEFAULT 220 CHECK (棋戰傳導距離 > 0);
ALTER TABLE magic ADD COLUMN 棋戰傳導衰減 INTEGER NOT NULL DEFAULT 25 CHECK (棋戰傳導衰減 BETWEEN 0 AND 100);
UPDATE magic SET 棋戰特效 = 370, 棋戰投遞 = 2 WHERE "编号" = 39; -- 七星劍法
UPDATE magic SET 棋戰特效 = 374, 棋戰投遞 = 2 WHERE "编号" = 19; -- 幻陰指
UPDATE magic SET 棋戰特效 = 378, 棋戰投遞 = 2 WHERE "编号" = 38; -- 玉簫劍法
COMMIT;
