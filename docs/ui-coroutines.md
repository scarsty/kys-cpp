# UI 協程

`Application::run()` 建立 `UiSession` 與 `UiFlow`，只在應用程式入口呼叫一次 `session.run(...)`。Asio continuation、SDL 輸入、繪製與呈現都在同一個主執行緒執行。畫面持續繪製，沒有 `requestFrame()`。

`UiTask<T>` 是 `asio::awaitable<T>` 的別名。呼叫協程會建立尚未執行的 task，由 `co_await` 或入口的 `co_spawn` 開始執行；區域變數會跨越等待保留，結果與例外傳回等待者。`UiTask<void>` 已有 `co_await` 時，函數結尾不需要再寫 `co_return;`。提前結束仍使用 `co_return;`；完全沒有其他協程關鍵字的函數也需要它，才能成為協程。泛型指令轉接器同樣保留明確的 `co_return;`，因為純同步指令會在樣板實體化時捨棄所有 `co_await` 分支。

## 視覺與流程

- `Widget` 管理視覺子項、版面、同步輸入與局部控制項狀態。它不擁有協程、事件佇列或流程結果，也沒有通用 `run()`。
- `UiSession` 管理平台事件、單一執行器、呈現順序、輸入擁有者、文字輸入與系統提示。
- `UiFlow` 是明確傳入的流程上下文；它使用同一個 session，並保留遊戲與地點的導航範圍。
- 控制器協程管理畫面生命週期、等待選擇、執行遊戲操作及組合子流程。部分具體控制器保留為畫面類別的 `run(UiFlow&)`；它們不啟動事件迴圈。

視覺子項只能有一個父項。`show(view)` 在區域 handle 存活期間呈現畫面並取得模態輸入；`showWithoutInput(view)` 只呈現，不接管輸入。兩者立即回傳可移動的 RAII `UiPresentation`，不等待使用者操作。介面只接受 view 參考；呼叫端持有畫面，且畫面必須比 handle 及使用它的協程活得久。堆疊畫面先宣告，再宣告呈現 handle；既有 `shared_ptr` 擁有者以 `*view` 傳入。

`screen.waitFor(output)` 等待該畫面的一個具型別輸出，取得結果後畫面仍保留。`choose(view)` 是建立 `show(view)`、等待一次 `view.decisions()`，再離開呈現作用域的便利函數。位置、角色等資料在呼叫前以一般同步程式碼設定。應用程式入口使用 `UiTask<void>`；子流程仍可回傳具型別的結果。`session.run(application)` 搭配內建系統請求流程，底層 `run(application, system)` 直接組合兩個 task。任一流程結束便取消另一個，兩者完成清理後才返回；預期的取消不掩蓋真正的例外。只有應用程式入口建立 `UiSession`；一般畫面使用傳入的 `UiFlow`，不直接存取 `UiLoop`。

```cpp
UiTask<int> pickPiece(UiFlow& ui, PiecePicker& view)
{
    co_return co_await ui.choose(view);
}

UiTask<void> prepare(UiFlow& ui, ChessGameSession& game)
{
    ChessPreparationScreen view(game);
    view.prepare();
    auto screen = ui.show(view);
    for (;;)
    {
        const auto command = co_await screen.waitFor(view.commands());
        if (std::holds_alternative<PreparationClose>(command)) co_return;
        co_await applyPreparationCommand(ui, game, view, command);
        view.refresh();
    }
}
```

這裡的 `applyPreparationCommand` 代表具體控制器操作；實作可參考 `ChessGuiSessionAdapter::showContextMenu`。命令持有值與穩定 ID，不攜帶來源控制項指標。控制器不搜尋視覺子樹的完成旗標。

## 流程組合

業務流程直接呼叫並等待子協程，不把下一步存入選單或畫面的函數欄位。`ChessSelection` 持有掛載中的選擇畫面；`choose()` 只處理搜尋、檢視及返回選擇，禁棋擁有者自行等待放棄確認及提交操作。拒絕確認後可再次等待同一個 picker，原畫面與閱讀位置仍保留。離線陣形同樣回傳 `ChessAction`，交由棋局控制器提交，再更新畫面。

同步載入使用 `auto loading = co_await ScenePreloader::showLoading(ui, message)`，接著直接執行資料操作；區域物件離開作用域便關閉提示。逐批資源載入仍以 `LoadQueue` 的同步進度提供器推進，每一批之間讓出執行器。傳統戰鬥的行動協程依序套用數據、提交網路行動、等待動畫，動畫資料保留在協程的區域變數。

保留的 `std::function` 用於同步繪圖、局部控制項操作、唯讀資料提供器、載入批次及執行器／平台橋接。這些函數不接收後續業務流程；控制項只更新局部狀態或發布具型別的命令。`UiSession::Driver` 只保留同步平台操作。系統請求協程直接等待具名的退出提示協程，不透過流程 callback 注入。

## 輸入與等待

控制項以 `UiOutput<T>::publish(value)` 同步提交資料。綁定接受第一個值後立刻關閉輸入閘門，continuation 一律 post 回執行器，不能在指標或鍵盤 callback 中重入控制器。未綁定及忙碌期間的輸出會被忽略，沒有稍後重播的佇列。

每次 `screen.waitFor(output)` 都在新模型完成 layout、呈現一幀並跨過平台輸入取得邊界後重新開放。舊時間戳、仍按住的啟動按鍵與舊觸控不能啟動下一個操作。呈現一律繪製，`show` 與 `showWithoutInput` 分別使用 `UiInputOwnership::Modal` 與 `None`。一般流程使用 `UiPriority::Content`；系統服務在建立流程時指定 `System`，該流程的子對話框及無輸入裝飾自動繼承優先權。系統呈現永遠高於之後新增的一般內容；忙碌、被覆蓋與失焦的畫面不取得控制項重複輸入。

鍵盤、控制器持續輸入與文字輸入使用同一條 `focusedChild()` 路徑；焦點可與保留的視覺選取分開。頁面快捷鍵直接呼叫同步導航操作，不切換通用事件開關。Confirm／Cancel 沿焦點路徑或指標目標向上傳遞，已處理的啟動不再交給祖先；取消自動戰鬥也使用一般 Cancel 處理。視覺樹修改立即可見；移除的子項保留到最外層同步 callback 返回後才銷毀。遍歷使用子項快照，樹或輸入擁有權改變後停止舊路徑。

`nextFrame()` 等待下一幀完成呈現；`delay()` 等待計時器。它們不讀取或清空 SDL 事件；等待畫面輸出時也不需要靠它們維持繪製。需要多幀的動畫由自己的迴圈等待 `nextFrame()`，臨時的數字及淡入淡出由動畫持有的視覺物件繪製，計時介面不接受繪圖 callback。載入流程先持有 `screen.blockInput()`，等待首次呈現，逐批工作並等待下一幀，最後將就緒狀態呈現一幀才開放操作。

`BattleInbox<T>` 在目前畫面的命令與模擬節拍之間提供單一等待點。同步戰鬥核心由控制器推進；日誌開啟時仍可更新，暫停時保留 Resume／Close，結束後可繼續閱讀。原生日誌與更新日誌共用捲動狀態與可拖曳的捲軸。

## 取消與外部操作

`auto gameUi = ui.gameFlow(context)` 建立具明確身分的遊戲取消範圍，`co_await gameUi.runGame(world.run(gameUi))` 直接等待遊戲協程。返回開頭取消該範圍並等待解構完成，再回傳 `GameExit::ReturnToTitle`；關閉應用程式則取消到入口。一般選單的返回以選擇值表示。`LocationScope` 在進入及離開地點時更新並還原目前地點。

原生 Lua 由 `UiLua` 保留每次呼叫的 Lua 執行緒。非同步指令 yield，所屬控制器等待後恢復腳本；取消時釋放 registry 與執行緒。Lua yield 使用 longjmp，呼叫前必須結束持有 C++ 區域物件的作用域。網路握手、傳送與接收使用同一個主執行器的 Asio awaitable，取消直接傳入 I/O。外部檔案對話框 callback 只更新自己持有的結果資料，不保留 view 或協程框架指標。

`UiLoopUnitTests.cpp` 驗證執行順序、計時、取消、例外與 Lua 組合；`UiSessionUnitTests.cpp` 使用記憶體驅動器驗證模態、系統優先權、已排程結果取消、忙碌拒絕、戰鬥暫停、樹修改生命週期及捲軸，不依賴即時設定或遊戲資產。
