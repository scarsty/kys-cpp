-- 棋池招式。既有六陽、空明與降龍波前改為基礎出招。
BEGIN TRANSACTION;
UPDATE magic SET 攻击范围类型 = 1 WHERE 编号 IN (8, 15, 26);
-- 打狗棒法與胡家刀法以扇面掃過，太極劍法借用太極環。
UPDATE magic SET 棋戰投遞 = 1, 棋戰彈速 = 180, 棋戰特效 = 382 WHERE 编号 = 80;
UPDATE magic SET 棋戰投遞 = 1, 棋戰彈速 = 180, 棋戰特效 = 386 WHERE 编号 = 67;
UPDATE magic SET 棋戰投遞 = 3, 棋戰彈速 = 180, 棋戰特效 = 362 WHERE 编号 = 46;
-- 張無忌的九陽日輪，南希仁與韋小寶的棋子傳導。
UPDATE magic SET 棋戰投遞 = 3, 棋戰彈速 = 180, 棋戰特效 = 390 WHERE 编号 = 106;
UPDATE magic SET 棋戰投遞 = 2, 棋戰特效 = 394 WHERE 编号 = 72;
COMMIT;
