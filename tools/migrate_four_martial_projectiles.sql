-- 配對刀沿用原刀光，第二道由實際出招的友軍決定。
BEGIN TRANSACTION;
UPDATE magic SET 棋戰特效 = 457 WHERE 编号 = 79;  -- 銀索金鈴
UPDATE magic SET 棋戰特效 = 461 WHERE 编号 = 105; -- 葵花神功
UPDATE magic SET 棋戰特效 = 465 WHERE 编号 = 59;  -- 五虎斷門刀
UPDATE magic SET 棋戰特效 = 469 WHERE 编号 = 62;  -- 夫妻刀法
COMMIT;
