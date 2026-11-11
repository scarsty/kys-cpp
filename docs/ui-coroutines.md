# UI 協程

應用程式只建立一個 `UiSession`，在入口呼叫 `session.run(...)`。SDL、Asio continuation、呈現與所有 UI 工作都使用同一個主執行緒。繪製持續進行，沒有 `requestFrame()`。

## 一般畫面

呼叫端持有畫面，等待 `co_await ui.run(view)`。框架負責掛載、輸入就緒、執行操作、取消與等待所有子工作，最後才解除呈現。畫面不需要自己建立 presentation，也不需要等待命令的迴圈或忙碌旗標。`ui.choose(view)` 是同一個操作的選擇用途名稱。

建構控制項時即可註冊操作；不用另外 `bind()`，也不需要在建構子傳入 `UiFlow`。工作開始時，框架把上下文以值傳給工廠。所有操作工廠回傳 `UiTask<void>`。

```cpp
class InventoryScreen : public UiScreen<int>
{
public:
    InventoryScreen()
    {
        onClick(useButton_, [this](UiFlow ui)
        {
            return useSelectedItem(std::move(ui));
        });
    }

private:
    UiTask<void> useSelectedItem(UiFlow ui)
    {
        ItemDialog dialog(selectedItemId_);
        const auto result = co_await ui.run(dialog);
        apply(result);
    }
};
```

此範例省略視覺子項的建立與具體業務資料；實際操作可參考 `UIItem::useItem`、`ChessSelectionScreen::showCombo` 及 `BattleStatsView::selectAction`。一般畫面繼承 `UiScreen<Result>`，以 `complete(value)` 完成結果；不必自行宣告輸出通道。底層控制器仍可使用 `UiOutput<T>`，選擇、關閉、計時完成都能使用同一個具型別出口。發出結果只是請求結束，不會在目前 handler 裡等待自己。

## 必要操作

| 操作 | 責任 |
| --- | --- |
| `ui.run(view)` | 管理一次完整畫面生命週期並回傳 `Decision` |
| `onClick(target, factory)` | 滑鼠／觸控點擊、鍵盤確認、控制器確認的前景操作 |
| `onDismiss(factory)` | 根畫面的取消／關閉操作 |
| `onChange(target, factory)` | 值控制項變更後，循序處理最新值，不阻擋拖曳或前景輸入 |
| `onHover(target, factory)` | 獨立的預覽工作，不佔用前景輸入閘門 |
| `onOpen(factory)` | 初始工作；完成後才接受前景操作 |
| `onShortcut(key, factory)` | 在放開快捷鍵時啟動相同範圍的操作 |
| `ui.launch(task)` | 明確啟動屬於目前畫面的並行工作 |

前景工廠在輸入路徑完全返回後才呼叫，連普通 lambda 的同步部分也不會在分派中執行。接受操作時立即關閉閘門，直到整個 task（包含巢狀對話框及其他等待）完成才重新取得輸入。畫面不需要回報 `isBusy()`。子對話框有自己的操作範圍，因此父畫面忙碌時子畫面仍可操作。 結果完成不受輸入就緒狀態限制；並行工作即使被模態視窗覆蓋，也能結束自己的畫面。

`onHover` 在進入目標時開始，離開、改變目標、控制項移除、模態覆蓋或失焦時取消。每幀重新命中，因此滑鼠靜止時版面變動也會更新目標；鍵盤模式改用焦點路徑。舊預覽完成清理後才開始新預覽。一般懸停顏色仍是同步視覺狀態。整備的提示延遲、浮窗跨越間隙、釘選及長按由 `trackPreview` 保留，計時狀態不在 draw 中推進。

初始化若還要持續模擬，可在 `onOpen` 中先等待初始化，再 `ui.launch(simulate(ui))`；不要用任意一次 suspension 推斷輸入已就緒。並行工作都屬於目前畫面，關閉會取消並等待；例外回傳 `ui.run` 的等待者，沒有 detached task。

## Lambda 與生命週期

普通 lambda 回傳具名協程的 task，不是協程，不會產生額外的閉包保留協程框架。捕捉式協程 lambda 使用明確的 `ui::co_invoke`：

```cpp
onClick(button, ui::co_invoke([this](UiFlow ui) -> UiTask<void>
{
    ConfirmDialog dialog;
    if (co_await ui.run(dialog) == 0) apply();
}));

// 直接產生一次有閉包擁有權的工作：
ui.launch(ui::co_invoke([this](UiFlow ui) -> UiTask<void>
{
    for (;;) { updatePreview(); co_await ui.nextFrame(); }
}, ui));
```

單參數形式建立可重複呼叫的工廠；帶引數形式建立一次 task。每次執行都先把閉包與值引數放入協程框架，再呼叫閉包，保留到工作結束。它不會延長捕捉到的任意參考或裸指標之生命週期。C++ callable 型別不能一般性判斷 lambda 是否是協程，這是明確的撰寫規則。

框架在接受操作時保留註冊擁有者與視覺祖先。根畫面由等待 `ui.run` 的呼叫端保留；子控制項使用既有內部 shared ownership。移除控制項不會銷毀尚在執行的擁有者，新的操作也不再連到已離開畫面的註冊。`ui.launch` 繼承目前操作的擁有者保留。跨越等待後可能失效的子控制項／遊戲資料仍應使用穩定 ID 或值快照。

動態建立的控制項應連同資料、樣式及 task 工廠一起重建。自繪棋盤／卡片仍自行辨識手勢，完成後呼叫 `Widget::activate(factory)`，使用相同的前景閘門及保留規則。

## 共用互動

一般畫面繼承 `UiScreen<Result>`，其原始裝置輸入方法為 final；輸入由子控制項處理。`Widget` 是自訂控制項及場景的低階擴充點。`UiRegion` 是不繪製外觀的互動目標，自繪按鈕也能沿用 `onClick`、命中及擷取。

`UiFocusGroup` 使用視覺子項的順序與位置管理焦點，略過隱藏或停用的項目。`UiRegion::interaction()` 提供一致的懸停、鍵盤焦點及停用外觀；焦點來自同一條 widget 路徑，不另存畫面旗標。`UiToggle`、`UiSlider`、`UiChoice` 分別處理開關、百分比及循環選項，畫面只提供版面與資料。

`onChange` 可註冊在值控制項或其祖先。值立即更新，工廠延至分派結束才執行，不佔用前景閘門。每個註冊只執行一個工作；執行期間繼續變更會要求完成後再處理最新值，關閉時仍取消並等待。設定預覽由呼叫端註冊，接受後保存回傳的設定，取消或例外則在同一處還原。

`UiScreen<Result>` 預設使用 `UiBackground::SceneOnly`，覆蓋先前畫面的控制項而保留 `drawBackground()`。需要保留先前完整畫面的覆層明確使用 `PreviousScreen`。世界與標題背景在 `drawBackground()` 繪製；畫面的 `draw()` 不必檢查輸入擁有者來決定是否顯示。這項規則獨立於操作是否忙碌。

`UiScrollArea` 持有捲動狀態、滾輪、內容拖曳、滑桿、鍵盤捲動及取消。畫面提供 `layout(viewport, contentSize)`，使用 `offset()` 繪製內容，再呼叫 `drawScrollbars()`。`setFollowLatest` 用於即時日誌；使用者捲動會停止追蹤，內容增長則保留閱讀位置。`UiChoiceList` 加上等高選項、鍵盤選取及拖曳後不提交的規則。兩個日誌檢視都使用這些控制項。

控制器按住重複在輸入邊界產生相同的導航事件，放開或切換輸入擁有者即停止。`Menu` 與一般畫面共用這個路徑，不再各自輪詢控制器。裝置按鍵在共用邊界轉為 `UiNavigation`；畫面以 `onNavigate` 處理方向、分頁或焦點的意圖，不再自行對照 SDL 鍵盤與控制器事件。`nextUiFocus` 與 `spatialUiFocus` 共用焦點移動及停用目標的略過規則。子控制項消耗導航後，祖先不會再次處理。

自繪棋子以 `UiPressGesture` 共用按下／放開配對、穩定目標、雙擊、觸控長按及取消。畫面只提供目標與操作；棋子身分或上陣狀態改變後，不會把舊手勢套用到替代目標。特殊裝備浮窗及場景手勢仍在 `Widget` 擴充點處理，因此同步分派的 revision guard 仍保留。

## 時間與持續流程

`UiTask<T>` 是 `asio::awaitable<T>`。呼叫協程只建立 task，`co_await` 才開始執行。具型別結果及例外回到等待者。`UiTask<void>` 已有 `co_await` 時，結尾不必加 `co_return;`；提前返回，或純同步但必須成為協程的函數仍需要它。

`nextFrame()` 等待下一幀呈現；`delay()` 等待計時器。它們不泵送事件，也不表示畫面可以接受另一個操作。一般等待畫面結果不需要自己的逐幀迴圈。

有實際模擬／載入序列的控制器仍可使用低階 `ui.open(view)` 與 `openWithoutInput(view)`。它們立即註冊呈現，回傳 RAII `UiPresentation`；`screen.waitFor(output)` 等待一次值，`blockInput()` 暫時阻擋輸入，`presented()` 等待首次呈現。這些 handle 的析構只有同步解除呈現；操作工廠與 `launch` 必須在 `ui.run` 管理的範圍中使用。

即時戰鬥日誌使用 `ui.run`；日誌範圍內的背景工作更新戰鬥及內容，關閉、暫停或繼續決定會先取消並等待該工作。戰鬥、地圖與分段驗證使用 `onUpdate(factory)` 註冊每次呈現後的一步協程。更新與前景操作共用執行範圍：任一工作暫停等待時，不啟動另一個更新或前景操作；被覆蓋的畫面也不啟動新步驟。即時完成的步驟保留輸入就緒狀態與拖曳擷取，不再需要指令／節拍 inbox。戰鬥日誌開啟後仍可更新，暫停時保留 Resume／Close，戰鬥結束後仍可閱讀。捲動、滑桿、鏡頭、文字輸入及觸控縮放保留同步辨識，不強行轉成 click。

## 取消與驗證

畫面結果、失敗或父流程取消都先關閉輸入，再取消及等待前景、預覽與並行工作，最後解除呈現。非同步清理發生在 `ui.run` 裡，不依賴 destructor 暫停。子工作的實際失敗不當成正常關閉。

`gameFlow(context)` 及 `runGame(workflow)` 保留遊戲導航範圍。返回開頭取消該範圍並等待清理；應用程式關閉取消到入口。系統提示透過同一個執行器、較高呈現優先權及受監督的系統協程運行。

`UiSessionUnitTests.cpp` 使用記憶體驅動器檢查延後執行、忙碌閘門、巢狀對話框、移除擁有者、懸停重定向、失敗與非同步取消清理；不依賴遊戲資產或即時設定。
