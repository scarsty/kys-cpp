#!/usr/bin/env python3
"""Idempotent, transactional migration for BattleAttackForm single-source-of-truth.

Migrates the `magic` table to:
  - CHECK (棋戰投遞 BETWEEN 0 AND 4) (0=Ranged, 1=Fan, 2=Chain, 3=Ring, 4=Melee)
  - Drops legacy `攻击范围类型` and per-skill `棋戰傳導*` columns
  - Maps `攻击范围类型 = 0` to `棋戰投遞 = 4` (Melee), keeping ID 116 (彈指神通) as Chain (2)
  - Assigns 楊逍 (role 11) Melee normal skill 23 (七傷拳) across all three stars

Safe to rerun: if `攻击范围类型` is already absent, exits cleanly without modifying data.
"""

from __future__ import annotations

import argparse
import sqlite3
from pathlib import Path

DEFAULT_DB = Path(__file__).resolve().parent.parent / "work" / "game-dev" / "save" / "game.db"


def migrate(db_path: Path) -> bool:
    """Run the migration on `db_path`. Returns True if migrated, False if already migrated."""
    if not db_path.exists():
        raise FileNotFoundError(f"Database not found: {db_path}")

    con = sqlite3.connect(str(db_path), isolation_level=None)
    try:
        cur = con.cursor()
        cur.execute("PRAGMA foreign_keys = OFF")
        cur.execute("BEGIN IMMEDIATE")
        in_tx = True
        try:
            columns = {row[1] for row in cur.execute("PRAGMA table_info(magic)").fetchall()}
            if not columns:
                raise RuntimeError("Table `magic` does not exist.")
            if "攻击范围类型" not in columns:
                if "棋戰投遞" not in columns:
                    raise RuntimeError("Table `magic` is missing both `攻击范围类型` and `棋戰投遞`.")
                row_count = cur.execute("SELECT COUNT(*) FROM magic").fetchone()[0]
                cur.execute("ROLLBACK")
                in_tx = False
                print(f"Already migrated ({row_count} magic rows preserved): {db_path}")
                return False

            expected_count = cur.execute("SELECT COUNT(*) FROM magic").fetchone()[0]
            if expected_count <= 0:
                raise RuntimeError("Source `magic` table is empty; refusing to migrate.")

            cur.execute("DROP TABLE IF EXISTS magic_new")
            cur.execute(
                """
                CREATE TABLE magic_new (
                    编号 INTEGER PRIMARY KEY,
                    名称 TEXT,
                    出招音效 INTEGER,
                    武功类型 INTEGER,
                    武功动画 INTEGER,
                    伤害类型 INTEGER,
                    消耗内力 INTEGER,
                    敌人中毒 INTEGER,
                    移动范围 INTEGER,
                    杀伤范围 INTEGER,
                    加内力 INTEGER,
                    杀伤内力 INTEGER,
                    棋戰特效 INTEGER NOT NULL DEFAULT -1 CHECK (棋戰特效 >= -1),
                    棋戰彈速 INTEGER NOT NULL DEFAULT 220 CHECK (棋戰彈速 > 0),
                    棋戰投遞 INTEGER NOT NULL DEFAULT 0 CHECK (棋戰投遞 BETWEEN 0 AND 4),
                    命中音效 INTEGER NOT NULL DEFAULT -1,
                    棋戰出招音效 INTEGER NOT NULL DEFAULT -1
                )
                """
            )
            cur.execute(
                """
                INSERT INTO magic_new (
                    编号, 名称, 出招音效, 武功类型, 武功动画, 伤害类型,
                    消耗内力, 敌人中毒, 移动范围, 杀伤范围, 加内力, 杀伤内力,
                    棋戰特效, 棋戰彈速, 棋戰投遞, 命中音效, 棋戰出招音效
                )
                SELECT
                    编号, 名称, 出招音效, 武功类型, 武功动画, 伤害类型,
                    消耗内力, 敌人中毒, 移动范围, 杀伤范围, 加内力, 杀伤内力,
                    棋戰特效, 棋戰彈速,
                    CASE WHEN 攻击范围类型 = 0 AND 编号 != 116 THEN 4 ELSE 棋戰投遞 END,
                    命中音效, 棋戰出招音效
                FROM magic
                """
            )
            copied_count = cur.execute("SELECT COUNT(*) FROM magic_new").fetchone()[0]
            if copied_count != expected_count:
                raise RuntimeError(
                    f"Copied row count mismatch: expected {expected_count}, got {copied_count}."
                )

            cur.execute("DROP TABLE magic")
            cur.execute("ALTER TABLE magic_new RENAME TO magic")
            cur.execute(
                """
                UPDATE role
                SET 一星武功2 = 23, 二星武功2 = 23, 三星武功2 = 23
                WHERE 编号 = 11
                """
            )
            fk_issues = cur.execute("PRAGMA foreign_key_check").fetchall()
            if fk_issues:
                raise RuntimeError(f"Foreign key check failed after migration: {fk_issues}")

            integrity_rows = [row[0] for row in cur.execute("PRAGMA integrity_check").fetchall()]
            if integrity_rows != ["ok"]:
                raise RuntimeError(f"Integrity check failed before commit: {integrity_rows}")

            cur.execute("COMMIT")
            in_tx = False
        except Exception:
            if in_tx:
                cur.execute("ROLLBACK")
            raise
        finally:
            cur.execute("PRAGMA foreign_keys = ON")

        print(f"Migrated {expected_count} magic rows successfully: {db_path}")
        return True
    finally:
        con.close()


def main() -> int:
    parser = argparse.ArgumentParser(description="Migrate game.db magic table to BattleAttackForm.")
    parser.add_argument("--db", type=Path, default=DEFAULT_DB, help="Path to SQLite database.")
    args = parser.parse_args()
    migrate(args.db)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
