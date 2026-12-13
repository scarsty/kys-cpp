---
name: kys-chess-hd-fighters
description: Restore KYS Chess fight sprites at 2×, recolor existing sheets with Nano Banana, or diagnose and correct animation drift in fightNNN packs.
---

# HD fight sprites

Use `../asset-sources/hd-chess-pool/` for the local pipeline, prompts and artwork. Run the Python commands below there. Match pool role IDs to fight IDs using `roster.json` and `tools/fight_frame_viewer.py` in the checkout. Preserve each `fightNNN/original.zip`. The installed pack may already be HD.

## Restore or revise

- **First restoration.** Read `fightframe.txt` and the per-frame pivots in `index.txt` or `index.ka`. Map distinct body poses in `poses.txt` and run `prepare.py`. Reuse the same painting for held frames, even as effects change. Derive timing per move and facing. 喬峰’s three poses are specific to his move.
- **Generate.** Give Hydrogen Medium’s Nano Banana up to three actual image inputs in order. Use the distinct-pose sheet for exact layout, `full.png` for motion and `portrait.png` for likeness. Request a transparent 3:4 PNG, exact rows and columns, elevated isometric camera, consistent painted wuxia style and separated figures without effects. Save each result as `<stem>-out.png`.
- **Revisions.** Feed the accepted HD sheet back as image 1. Request one precise change and lock the rest. For example, “Recolor only pink fabric to apricot. Preserve every face, fold, outline, pose, position and transparent pixel.” Use an already recolored sheet as palette reference. For a retouch, specify rows and columns and import only those cells. Keep distinct stems for trials. See `original-edits.json`.

## Pack and check

1. Run `python -X utf8 pack.py --rebuild 593` with the intended fight IDs. Check alpha, cell separation and clipping. Keep body and effects separate until compositing. Encode WebP Q80 at twice the canvas dimensions with root marker `sprites@2x`. Keep pivots in game units and preserve frame numbers and counts.
2. Run `python -X utf8 motion_check.py --play 593` and inspect the candidate `play-*.webp` alongside the original. Check all four facings, feet, held poses, turns and effect alignment. Compare mirrored motion before correcting a pivot. Keep intentional jumps and lunges.
3. Install only reviewed IDs with `python -X utf8 pack.py --install 593`. Respect hash mismatches. Run `gallery.py`, `verify.py`, then `package.py` in order. Check `index.html` offline at 1× and 2×.

Keep generated sources outside Git. Never stage `work/game-dev/resource/fight/` or `work/game-dev/resource/eft/`.
