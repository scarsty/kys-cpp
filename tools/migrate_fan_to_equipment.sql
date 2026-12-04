-- 武功的棋戰投遞取消自帶扇形。扇形氣浪改由打狗棒裝備羈絆賦予。
BEGIN TRANSACTION;
UPDATE magic SET 棋戰投遞 = 0 WHERE 棋戰投遞 = 1;
COMMIT;
