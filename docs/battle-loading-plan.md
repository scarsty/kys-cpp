# Battle asset loading plan

## Outcome

Players can inspect the pre-battle screen while assets load. Pressing Start once either starts the battle or queues the request and starts automatically when the required assets are ready. Combat starts with the assets it needs already resident. The same art, animation, and lighting quality applies regardless of device or connection speed. The work uses the game's existing asset pipeline and public SDL APIs.

Before milestone 1A, `BattleOverview` gated inspection and combat on one serial queue. Its `onOpen` handler held the action loop until loading finished, and opening a cold lazy file could suspend WASM during its fetch. Milestone 1A uses screen-scoped background work and checks file readiness before opening assets. A hardware WebGL fixture exercised inspection and queued Start with a stalled effect archive, then retried an HTTP 503 and entered battle. The earlier Windows fixture measured 2,752 texture creations, and loading-frame pacing still needs a baseline before changing the scheduler. [Overview](../src/ChessBattleOverview.cpp) · [Load queue](../src/ScenePreloader.cpp) · [Web loader](../wasm/wasm-loader.js)

## Milestones

| Milestone | Complexity | Can ship once |
| --- | --- | --- |
| 0. Measure the player journey | Low | Cold and warm traces identify blocking fetch, decode, upload, and scene-entry work. |
| 1A. Make inspection interactive during required loading | High | Inspection works during a stalled download, Start is reliable, retry is safe, and current preload coverage is preserved. |
| 1B. Prefetch the confirmed roster | Medium | Cold download wait falls and speculative bandwidth and compressed memory stay bounded. |
| 2. Schedule asset preparation around rendering | High | Uploads respect the renderer thread, loading frame pacing improves, and cancellation and memory limits work. |
| 3. Narrow combat dependencies and split formation readiness | High | Battle playback stays complete on cold caches, including first attacks and rule-driven effects. |
| 4. Improve persistence and packing based on measurements | Medium to high | Web cache behavior and repeat-battle memory are verified. Any pack format changes show a measured benefit. |

### 0. Measure the player journey

- Record the time from the action that enters battle preparation to the first interactive overview frame. Also record Start to the first rendered battle frame, the longest loading frame intervals, and the combat callback tail. Timestamp map confirmation, completion of the asset gate, and scene setup so terrain composition, the formation screen, and audio startup are accounted for.
- Track asset group, compressed bytes, fetch or read time, decode time, upload time, and first use. Instrument the web `FS.open` hook to identify suspend sites. Record peak pending download and decoded bytes, and texture memory where available. Keep measurements local to the profiling fixture.
- Trace first-hit flashes, the first lit actor, and switching camera view on each renderer. The shared lighting path can create and upload a sprite's white mask on first use. Also trace the track selected for playback versus the track the overview preloaded. These first-use costs are part of the baseline.
- Compare a cold browser cache, a warm HTTP cache after reload, and a warm in-session repeat separately. Include a throttled browser run, the reproducible 10-vs-10 native fixture, and a longer multi-battle run. Record solo versus position-swap-enabled entry, Classic and Paper views, actual renderer, and fixture seed. Hold renderer and visual settings constant within a comparison.

### 1A. Make inspection interactive during required loading

- Use `ChessPreparedBattleAnalysis` for text, roster, and synergy details as soon as the overview mounts. Run the loader as concurrent screen-scoped work through `ui.run(view, work)`, so the action loop can accept input. Build the existing inspection controls once. Request portraits and similar icons through the existing asynchronous UI path. Preserve keyboard focus, tap-anywhere behavior, and click handling as readiness changes.
- Keep Start intent in the view. Its action records the request and returns promptly. Repeated presses coalesce into one request. Complete when the required work is ready and the overview owns input again, including when readiness arrives while a synergy dialog is open. A screen or session exit clears the intent.
- Resolve the physical files for each cold web operation before invoking its consumer. Cover required ZIPs, loose files, atlases and indexes, terrain discovery, and audio. The JS request/status bridge lets the queue yield while files are pending. An explicit waiting result ends the current work slice and prevents repeated polling in that slice. Retain the current preload coverage in this milestone.
- Distinguish pending, usable, optional absence, and failure. Check for a usable texture or audio handle before marking work complete. Cover intentional gaps in numbered groups and optional terrain layers. Retry the failed physical request or realization step with fresh failure state and preserve completed work. Show the failing required asset and accept one retry action.
- Verify rapid and repeated Start, Start followed by inspection, stalled downloads, required-file retry, optional absence, return-to-title during loading, and warm-cache entry. Include a cold fight ZIP, loose terrain file, and audio in a throttled web run, and verify the overview and preload consumers avoid a suspending file open. [Screen-scoped work](../src/UiFlow.h) · [UI task and input rules](../.agents/skills/kys-chess-ui/references/coroutines.md) · [Existing UI asset fallback](../src/UIRenderer.cpp)

### 1B. Prefetch the confirmed roster

The WebAssembly loader queues the confirmed roster before map selection. It limits speculative downloads to two concurrent requests and 8 MiB of compressed bytes across encounters. A hardware WebGL smoke test delayed fight ZIP responses by 1.2 seconds. Two ZIPs started before map confirmation, each was fetched once, and one Start press entered combat. The test verifies overlap and reuse. The effect on end-to-end loading time still needs a baseline comparison.

- Own each encounter's load request at `drainPreparedBattle`, across both map selection and automatically selected maps. After preparation succeeds and both rosters exist, use the snapshot to request portraits, equipment icons, and fight packs. Add terrain and initialized rule-dependent packs after the map is confirmed. Keep Start intent in the overview.
- Use the same physical file keys and request state as 1A. Prioritize foreground demand, cap speculative concurrency, and admit speculative requests under a compressed-byte budget. Use packed sizes from the manifest or a conservative admission policy for unknown sizes. Discard queued work for a superseded encounter. Shared requests already in flight can finish within the budget without affecting the old scene.
- Measure downloaded and retained MEMFS bytes separately from HTTP cache hits and GPU residency. Verify map changes, back-to-back encounters, and low bandwidth. Native reads continue through the existing texture loader in this milestone. [Preparation and map flow](../src/ChessGuiSessionAdapter.cpp) · [Pre-map analysis](../src/ChessPreparedBattleAnalysis.cpp) · [Web manifest](../wasm/gen_manifest.py)

### 2. Schedule asset preparation around rendering

- Keep one loading owner for an encounter across the relevant screens. Hand it the finalized asset list, and let background completions update it by stable asset key. Keep texture lifetimes with `TextureManager`. Track queued and resident assets by bytes. Give required work priority over speculative work.
- Track compressed data available, decoded data ready, and SDL texture uploaded separately. Decode on a worker only where decoder and archive ownership are safe and the measurements show a benefit. Use the existing archive and decoder on narrow inputs, and limit the queue of completed decoded surfaces waiting to upload. Upload on the SDL main thread. Preserve the usable-result and retry checks from 1A.
- Replace the fixed 6 ms animation-tick slice with work driven by available frame time. Reserve room for input, rendering, and present. Yield cooperatively when the deadline approaches. Record single jobs that overrun the budget, since a started decode or upload cannot be preempted by checking a clock. If a large job still hitches, split or move that job before increasing the budget further.
- Test a slow fetch, a saturated decode queue, a renderer upload failure, and cancellation while work is outstanding. Results for a superseded encounter may enter a shared compressed cache. They cannot trigger its old Start intent or hold old UI objects alive. Verify the same encounter is still loaded once when a prefetch and a foreground request overlap.

### 3. Narrow combat dependencies and split formation readiness

- Split formation from combat before pruning dependencies. Formation needs the visible map, composed terrain, render targets, preview runtime, frame metadata, idle roster art, and placement controls. Put the combat gate before `beginAction(StartBattle)` for both placement confirmation and direct entry. Record overview to interactive formation and confirmation to first combat frame separately. Keep the current full combat coverage until the split is verified.
- Choose the battle music once for both preload and playback, preserving its current selection rules. Define a shared readiness policy for lighting assets at the existing quality, including hit flashes and camera switches. Use the traces from milestone 0 to find cases where first use still creates a texture.
- Reuse the prepared battle's roster, skill, and bound-rule data for exact dependencies where it is complete. Cover phase variants, waves, fallback fight styles, terrain lighting, position swap, and rule-driven appearances. Keep the broader dependency set for categories the analysis cannot predict reliably. Fixture tracing must verify that required assets are resident at first use across representative recordings. [Prepared asset analysis](../src/ChessPreparedBattleAnalysis.cpp) · [Battle scene entry and playback](../src/BattleSceneHades.cpp)

### 4. Improve persistence and packing where measurements justify it

- Keep existing roster and effect ZIPs initially. Version asset URLs by content and verify that the deployed manifest stays fresh and unchanged packs reuse cached responses across reloads. Measure request count, transferred bytes, and any extra metadata overhead before repacking.
- Pin assets needed by an active scene. Add eviction only after tracing the lifetimes of archive readers and queued texture wrappers, including their cached white masks. Test long sessions, a rematch, and a roster change under memory pressure. Consider frame atlases only if texture allocation count remains a measured bottleneck after reducing scope and overlapping loading. [Web manifest](../wasm/gen_manifest.py) · [Texture manager](../src/TextureManager.cpp)

## Release checks

- On a cold battle, overview controls respond during loading and Windows and WebAssembly reach the correct battle after a single Start action. A failure has a stable retry path, with no duplicate transition or stale completion.
- On warm battles, time to interaction and Start to battle improve or match baseline. On the cold fixture, time to interaction and loading frame pacing improve together. Show the full timing distributions, including a weak device or throttled browser where available.
- On sampled combats, required assets are ready at first use, the battle starts and plays with equivalent visuals, and callback tail latency stays within the measured baseline. Validate memory across multiple battles, with bounded in-flight and decoded work.

Measure roster prefetch independently of scheduling, formation entry, dependency pruning, and asset format changes. Frame-aware asset preparation is the next implementation milestone.
