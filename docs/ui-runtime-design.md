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

`UiFlow::show(view)` registers drawing and modal input ownership for the lifetime of its move-only presentation handle. `showWithoutInput(view)` registers drawing without taking input ownership. Both return immediately. The interfaces accept references only; the caller owns each view and keeps it alive through its presentation and any task that uses it. Declare stack views before their presentation handles, and pass existing smart-pointer-owned views as `*view`. Presentations never own views. Each visual child has one parent, and drawing roots cannot also be visual children.

`screen.waitFor(output)` awaits one typed output while keeping the screen mounted. `choose(view)` combines `show(view)` with one wait for `view.decisions()`, then releases the presentation. Position and role setup remain ordinary synchronous calls. Concrete `run(UiFlow&)` functions compose interactions rather than define another runtime operation. Normal screen code receives `UiFlow`; `UiSession` is constructed at application startup and `UiLoop` stays inside the runtime.

## Dispatch and readiness

Only `UiSessionSdl` collects and consumes SDL input. It preserves system events while rejecting ordinary input during loading, animations, transitions and modal coverage. Rendering is continuous; this design does not use coalesced `requestFrame()` rendering.

The executor gets a bounded amount of ready work per pass. One normalized input event is dispatched before yielding back to workflow continuations. Handlers update local controls or publish owned values. `UiOutput<T>` binds one pending operation, accepts at most one value and posts delivery to the executor. A command immediately makes its presentation busy, even if the continuation has not run. Busy/unbound publications are ignored rather than buffered.

Each fresh wait crosses a readiness boundary: the current model is laid out and presented, input is acquired with the gate closed, queued ordinary input is rejected, and held activation sequences must release. A later pass records a new monotonic ingress cutoff before reopening. Browser acquisition includes a platform yield while the gate remains closed. An accepted result still observes cancellation before resuming application work.

Keyboard events, held gamepad navigation and text input follow the same `focusedChild()` path; pointer activation follows the hit/captured path. Focus may differ from retained visual selection, as with item categories and the item grid. Page shortcuts call explicit synchronous navigation operations. There is no per-widget event-enable flag or passive event pass. Handled activation stops bubbling. Tree mutations are synchronous so rebuilding controls and then reading/focusing them is coherent. Removed/replaced subtrees remain strongly retained until the outer traversal ends. Callback-bearing traversals use snapshots. `input_dispatch_revision_` changes when the tree, presentation input ownership or an accepted decision invalidates the current synchronous route; handlers stop following that old route immediately. Pointer capture is cancelled on removal, modal transitions and system focus changes.

Input-state ticks support held controls without fabricated frame events. Busy, covered and unfocused views receive none. Visual `backRun`, layout and drawing remain synchronous; they do not mount screens, run coroutines or advance domain simulation. Text input is owned by the active, armed presentation and refreshed when either the field or its rectangle changes.

## Time and battle

`nextFrame()` awaits the next frame presentation, while `delay()` awaits a timer. Neither operation pumps input, and neither is needed to keep drawing while awaiting a screen decision. Animation code owns any repeated frame waits and temporary visual objects; timing operations do not install drawing callbacks. Loading mounts an input-blocked progress view, awaits first presentation, executes bounded work batches between frames, and presents the ready state before accepting a decision.

`BattleInbox<T>` arbitrates the active command source and frame ticks without detached competing tasks. It carries an ownership/layout generation and retries stale ticks. The controller advances the synchronous deterministic battle core and projects its state into the view.

The live battle log becomes the battle controller's active command source. An unpaused battle can continue behind it. Pausing disables simulation ticks while keeping Resume/Close available. A covering system prompt suspends that battle interaction. Completion leaves the log readable until it closes, then report/reward handling continues. Filters, follow-latest and sequence-anchored reading position survive live updates. The native battle log and changelog share clipped scrolling and draggable scrollbars; ImGui and the unused debug overlay have been removed.

## Structured cancellation

The application entry is `UiTask<void>`; child workflows retain typed results. `session.run(application)` composes it with the named system-request coroutine, which directly awaits the exit dialog. The platform driver contains only synchronous operations. The underlying `run(application, system)` coordinates two tasks on the same executor with Asio's parallel group: the first completion cancels its sibling, and both finish cleanup before the group returns. Real failures propagate in completion order; cancellation caused by the sibling or requested shutdown is expected. The system task must remain alive until cancellation or shutdown. There is no separate shared completion record or completion notification output. Presentations always draw and use the named `UiInputOwnership::None` or `Modal` policy. Flows carry `UiPriority::Content` by default; the system service constructs its flow with `System` priority. Every presentation created through that flow inherits its priority, including child dialogs and drawing-only decorations. System presentations remain above all content, including content mounted after a prompt opens.

`gameFlow(context)` creates an explicit game context; `gameUi.runGame(world.run(gameUi))` owns the supplied task and navigation scope until child cleanup completes. Return-to-title cancels only that scope and returns `GameExit::ReturnToTitle`. Shutdown propagates to the application boundary. An unrelated exception is not converted into a navigation result. Presentations, pending waits, text-input ownership, Lua threads and scoped overlays unwind before control returns to the owner.

Network handshake, reads and writes are directly awaited on the main executor, with scoped cancellation reaching the pending I/O. Native dialogs retain isolated result state. Cancellation does not wait indefinitely for an uncancellable OS dialog; its eventual callback cannot access a destroyed view. Lua remains a child of the game workflow with the existing native longjmp/yield lifetime rules. This refactor does not add new browser or Android Lua support.

## Verification

Runtime tests use an in-memory driver for modal ownership, posted delivery, rejection while busy, queued-result cancellation, system priority, paused battle commands, widget lifetime and activation acquisition. Existing game/CLI replay parity still compares completed deterministic transitions; GUI battle initiation now explicitly returns a pending transition for its controller to advance.

Build and run the existing suite according to the repository instructions. Browser checks use current WASM output and synthetic UI fixtures with an isolated in-memory save store. Do not modify player saves or the changelog source as part of verification.
