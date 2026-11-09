# Central UI runtime

Status: implemented. This is the contract used by the current runtime; practical examples are in [ui-coroutines.md](ui-coroutines.md).

## Ownership

| Component | Responsibility |
| --- | --- |
| `Widget` | Visual containment, layout, hit targets, local selection/editing, synchronous handlers and visual updates |
| `UiSession` | One main-thread executor and SDL event pump, presentations, input readiness, text-input ownership and supervised system prompts |
| `UiFlow` | Explicit session, game and navigation context passed through coroutine calls |
| `UiPresentation` | RAII drawing/input registration and the binding for the current typed wait |
| Controller coroutine | View lifetime, typed decisions, game operations, dialogs, loading and simulation sequence |

The visual tree has no execution parent, run root, coroutine queue or generic completion result. Some concrete legacy controllers remain member `run(UiFlow&)` functions; their local completion state does not participate in tree traversal or runtime scheduling. Simple decision views expose `UiOutput<Decision>` and are awaited directly with `ui.choose(view)`.

`show`, `layer` and `capture` return move-only presentation guards. A borrowed view outlives its guard. Shared ownership overloads retain existing shared views without defining execution ancestry. Each visual child has one parent, and drawing roots cannot also be visual children. Capturing an already drawn view does not draw it twice.

## Dispatch and readiness

Only `UiSessionSdl` collects and consumes SDL input. It preserves system events while rejecting ordinary input during loading, animations, transitions and modal coverage. Rendering is continuous; this design does not use coalesced `requestFrame()` rendering.

The executor gets a bounded amount of ready work per pass. One normalized input event is dispatched before yielding back to workflow continuations. Handlers update local controls or publish owned values. `UiOutput<T>` binds one pending operation, accepts at most one value and posts delivery to the executor. A command immediately makes its presentation busy, even if the continuation has not run. Busy/unbound publications are ignored rather than buffered.

Each fresh wait crosses a readiness boundary: the current model is laid out and presented, input is acquired with the gate closed, queued ordinary input is rejected, and held activation sequences must release. A later pass records a new monotonic ingress cutoff before reopening. Browser acquisition includes a platform yield while the gate remains closed. An accepted result still observes cancellation before resuming application work.

Keyboard/gamepad activation follows the focused path; pointer activation follows the hit/captured path. Handled activation stops bubbling. Tree mutations are synchronous so rebuilding controls and then reading/focusing them is coherent. Removed/replaced subtrees remain strongly retained until the outer traversal ends. Callback-bearing traversals use snapshots and stop an old dispatch path when ownership changes. Pointer capture is cancelled on removal, modal transitions and system focus changes.

Input-state ticks support held controls without fabricated frame events. Busy, covered and unfocused views receive none. Visual `backRun`, layout and drawing remain synchronous; they do not mount screens, run coroutines or advance domain simulation. Text input is owned by the active, armed presentation and refreshed when either the field or its rectangle changes.

## Time and battle

`nextFrame()` and `frames()` await presentation, while `delay()` awaits a timer. Neither operation pumps input. Loading mounts an input-blocked progress view, awaits first presentation, executes bounded work batches between frames, and presents the ready state before accepting a decision.

`BattleInbox<T>` arbitrates the active command source and frame ticks without detached competing tasks. It carries an ownership/layout generation and retries stale ticks. The controller advances the synchronous deterministic battle core and projects its state into the view.

The live battle log becomes the battle controller's active command source. An unpaused battle can continue behind it. Pausing disables simulation ticks while keeping Resume/Close available. A covering system prompt suspends that battle interaction. Completion leaves the log readable until it closes, then report/reward handling continues. Filters, follow-latest and sequence-anchored reading position survive live updates. The native battle log and changelog share clipped scrolling and draggable scrollbars; ImGui and the unused debug overlay have been removed.

## Structured cancellation

The application supervises one system-request coroutine and joins it during teardown. System presentations form a priority band above all content, including content mounted after a prompt opens.

`gameFlow(context)` creates an explicit game context; `gameUi.runGame(world.run(gameUi))` owns the supplied task and navigation scope until child cleanup completes. Return-to-title cancels only that scope and returns `GameExit::ReturnToTitle`. Shutdown propagates to the application boundary. An unrelated exception is not converted into a navigation result. Presentations, pending waits, text-input ownership, Lua threads and scoped overlays unwind before control returns to the owner.

Network handshake, reads and writes are directly awaited on the main executor, with scoped cancellation reaching the pending I/O. Native dialogs retain isolated result state. Cancellation does not wait indefinitely for an uncancellable OS dialog; its eventual callback cannot access a destroyed view. Lua remains a child of the game workflow with the existing native longjmp/yield lifetime rules. This refactor does not add new browser or Android Lua support.

## Verification

Runtime tests use an in-memory driver for modal ownership, posted delivery, rejection while busy, queued-result cancellation, system priority, paused battle commands, widget lifetime and activation acquisition. Existing game/CLI replay parity still compares completed deterministic transitions; GUI battle initiation now explicitly returns a pending transition for its controller to advance.

Build and run the existing suite according to the repository instructions. Browser checks use current WASM output and synthetic UI fixtures with an isolated in-memory save store. Do not modify player saves or the changelog source as part of verification.
