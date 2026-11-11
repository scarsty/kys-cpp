# Central UI runtime

Status: implemented. Authoring examples and callable lifetime rules are in [ui-coroutines.md](ui-coroutines.md).

## Ownership and composition

`UiSession` owns one main-thread executor, SDL input, drawing order and input acquisition. `Widget` owns visuals, gesture recognition and repeatable task registrations. `UiFlow` carries explicit session, navigation and current presentation context by value to action factories.

`co_await ui.run(view)` borrows the root view for its entire presentation. It owns the foreground action, hover effect and explicitly launched work, propagates failures, cancels and joins all work, then detaches. `choose(view)` uses the same lifecycle for decision views. Constructors register `onClick`, `onHover`, `onChange`, `onDismiss`, `onContextMenu`, `onUpdate` and `onOpen` factories without runtime context; the runner injects `UiFlow` when invoking them. There is no bind phase, implicit executor lookup or per-widget busy protocol.

Accepted invocations pin their binding owner and visual ancestors using the existing child ownership. Root lifetime is guaranteed by the caller awaiting `run`. A replacement registration affects future invocations; the accepted invocation keeps its registration. Removed owners cannot accept more input. Launched work retains the invoking owner's lifetime too. Arbitrary captured references and raw child pointers still require stable data across rebuilding.

## Dispatch and readiness

Raw events follow hit testing, focus and gesture recognition before reaching semantic activation. Event consumption remains synchronous. The runtime closes the foreground gate immediately on acceptance and posts factory invocation until after the routing stack unwinds. The entire returned task owns the foreground gate across every suspension. Child dialogs receive independent scopes while the parent action remains busy.

Initial `onOpen` work finishes before foreground readiness. Rearming retains presentation, input acquisition, ingress cutoff and release checks, preventing old holds or queued clicks from activating a newly rebuilt control. Existing tree traversal snapshots, retired child retention and the dispatch revision still protect synchronous control mechanics. This change does not claim to remove that guard while synchronous navigation and gesture code can rebuild controls.

Hover has its own cancellable task. Retargeting, removal, modal transitions and focus loss cancel it without occupying the foreground gate. A previous effect finishes cleanup before its replacement starts. Every render re-hits the stationary pointer, or follows keyboard focus in keyboard mode. Preparation's effect keeps its existing dwell, touch, pinned preview and popover grace behavior outside drawing.

Value controls edit synchronously and route changes to the nearest registered ancestor. Change factories run after dispatch, retain capture, and serialize by registration. Edits arriving during a running task request another invocation with the latest value. These tasks share the screen's cancellation and join boundary without occupying its foreground gate. Focus and visual focus use the same widget path; controller repeat is generated at the input boundary and uses semantic navigation, including menus.

## Structured completion

`UiScreen<Result>` owns the result channel and exposes `complete(value)`. Publishing a screen's typed decision requests close and returns immediately. It never waits for the requesting handler. The awaiting `run` closes acceptance, disconnects its result, cancels children and asynchronously joins them with cancellation disabled for cleanup. Only after joining does its presentation detach. Expected child cancellation is distinguished from failures.

`ui.launch(task)` deliberately creates concurrent work owned by the current presentation. No work is detached. Capturing coroutine lambdas explicitly use `ui::co_invoke`, which owns a fresh closure before invocation; ordinary factories returning named coroutine tasks need no such wrapper. The task boundary uses one `UiAction` type erasure, rather than application callback chains.

## Low-level workflows and rendering

`open(view)` and `openWithoutInput(view)` immediately return drawing/input registration handles. `waitFor`, `blockInput` and `presented` remain available to actual loading, animation and simulation controllers. Those handles provide synchronous RAII only; the managed action APIs require `ui.run`. Map scenes, battle playback and incremental verification use `onUpdate` for one coroutine step after each rendered frame. Updates share the foreground action lane: suspended steps prevent actions and further updates; actions pause updates. Covered screens receive no new steps. Instant steps preserve input readiness and pointer capture; a step that rebuilds controls reacquires input before accepting another action. There is no command/frame inbox or scene-local event dispatcher. Live logs retain pause/resume, completion reading, filters and draggable scrolling. ImGui and the unused debug overlay remain removed.

Presentation owns background visibility. A screen's `UiBackground::SceneOnly` suppresses earlier foreground trees while retaining their `drawBackground()` passes; `PreviousScreen` overlays retain the previous controls. Passive presentations do not suppress interactive screens. Weather draws with scene backgrounds, without its own presentation lifetime. Scene art and world drawing are separated from foreground UI, so drawing no longer depends on input ownership.

Rendering is continuous with no `requestFrame` API. `nextFrame` and `delay` suspend work without changing its readiness policy. `UiScreen<Result>` prevents raw device-handler overrides. `UiScrollArea`, `UiChoiceList` and `UiRegion` own reusable scrolling, selection and hit targets; semantic `UiNavigation` and shared focus/portrait recognizers remove repeated device mapping from screens. Custom controls, text editing, camera and multitouch mechanics use the `Widget` extension point. Live battle logs use a managed screen with scoped playback updates. System prompts use the same executor at system presentation priority. Application and navigation supervision retain their existing cancellation boundaries.

## Verification

The memory-driver coroutine tests cover posted factory invocation, immediate acceptance gating, nested dialogs, owner removal, scoped background joins, hover retargeting and asynchronous shutdown cleanup, alongside existing input acquisition, serialized updates, pause/resume and pointer capture checks. UI checks use fresh WASM and synthetic 1280×720 fixtures with isolated saves. Follow the repository build instructions and avoid unrelated gameplay verification.
