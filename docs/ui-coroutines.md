# UI 協程

`TextInput` 是單行、尾端追加的輸入控制項。Backspace 刪除一個 UTF-8 碼位，不保證刪除整個字素叢集；預編輯獨立於 `getText()`，以青色底線及選取範圍顯示。SDL 3 的組字位置以字元計算，再換算成位元組邊界。IME 使用的 Enter、空白、Escape 與 Backspace 不會啟動對話框或修改已提交文字；空白在一般輸入中也只輸入文字。

文字與 IME 按鍵由文字控制項的 `onTextInputEvent()` 處理，優先於子項確認／取消；一般畫面不提供原始事件 hook。文字工作階段隨輸入焦點、視窗焦點及呈現就緒狀態切換；結束時呼叫 `onTextInputEnded()` 清除預編輯，移除控制項也會停止文字輸入。自訂輸入外觀應呼叫 `drawInputText()`，共用組字及游標顯示。SDL 3.4.2 的 Emscripten 後端透過 keypress 產生文字，尚未轉送瀏覽器組字事件；網頁上的完整 IME 支援仍受該平台限制。

應用程式只建立一個 `UiSession`。SDL 的 `SDL_AppInit` 啟動工作，`SDL_AppEvent` 複製並排入事件，`SDL_AppIterate` 執行就緒工作及繪製，`SDL_AppQuit` 取消並等待剩餘工作。原生與網頁使用相同入口；Boost.Cobalt continuation、呈現與所有 UI 工作都使用同一個主執行緒。繪製持續進行，沒有 `requestFrame()`。

## 一般畫面

呼叫端持有畫面，等待 `co_await ui.run(view)`。框架負責掛載、輸入就緒、執行操作、取消與等待所有子工作，最後才解除呈現。畫面不需要自己建立 presentation，也不需要等待命令的迴圈或忙碌旗標。

建構控制項時即可註冊操作；不用另外 `bind()`，也不需要在建構子傳入 `UiFlow`。動作可接受 `UiFlow` 或省略參數，回傳 `void` 或 `UiTask<void>`；框架在工作開始時注入上下文。

```cpp
class InventoryScreen : public UiScreen<int>
{
public:
    InventoryScreen()
    {
        onClick(useButton_, [this](UiFlow ui) -> UiTask<void>
        {
            ItemDialog dialog(selectedItemId_);
            const auto result = co_await ui.run(dialog);
            apply(result);
        });
    }
};
```

此範例省略視覺子項的建立與具體業務資料；實際操作可參考 `ChessSelectionScreen::showCombo` 及 `BattleStatsView::selectAction`。一般畫面繼承 `UiScreen<Result>`，以 `co_await complete(value)` 完成結果；不必自行宣告輸出通道。同步控制項可用 `completeFromInput(value)` 排入完成操作。

## 必要操作

| 操作 | 責任 |
| --- | --- |
| `ui.run(view)` | 管理一次完整畫面生命週期並回傳 `Decision` |
| `onClick(target, factory)` | 滑鼠／觸控點擊、鍵盤確認、控制器確認的前景操作 |
| `onDismiss(factory)` | 根畫面的取消／關閉操作 |
| `onContextMenu(factory)` | 獨立的右鍵或平台選單操作 |
| `onBack(action)` | 明確將返回鍵及右鍵／平台選單綁定為相同操作 |
| `resultAction(value)` | 建立回傳固定畫面結果的動作，可綁定至按鈕或返回輸入 |
| `onHover(target, factory)` | 獨立的預覽工作，不佔用前景輸入閘門 |
| `onOpen(factory)` | 初始工作；完成後才接受前景操作 |
| `onShortcut(key, factory)` | 在鍵盤按鍵或控制器按鈕放開時啟動相同範圍的操作 |

前景工廠在輸入路徑完全返回後才呼叫，連普通 lambda 的同步部分也不會在分派中執行。接受操作時立即停止接收其他操作；整個 task（包含巢狀對話框及其他等待）完成後，再等待下一個操作。忙碌直接來自這個等待是否存在，不另存狀態或執行輸入重新取得流程。畫面不需要回報 `isBusy()`。子對話框有自己的操作範圍，因此父畫面忙碌時子畫面仍可操作。結果完成不受輸入就緒狀態限制；並行工作即使被模態視窗覆蓋，也能結束自己的畫面。

只有開啟、恢復畫面或視窗切換時，才等待呈現並記錄輸入時間界線；一般操作完成不需要再等一幀。切換畫面或開始操作會取消既有手勢，並拒絕當時仍按住的輸入；其他新的按壓可獨立使用，不必等待全部按鍵放開。

指標取消只有 `PointerPhase::Cancel` 一條路徑；擷取控制項與根畫面各自清理持有的手勢，同一個目標只接收一次。切換輸入擁有者時取消離開的畫面，恢復的畫面只清除按壓外觀，不沿子樹呼叫額外的重設 hook。直接觸控的多指狀態也在畫面的 Cancel 分支清理。

`onHover` 在進入目標時開始，離開、改變目標、控制項移除、模態覆蓋或失焦時取消。每幀重新命中，因此滑鼠靜止時版面變動也會更新目標；鍵盤模式改用焦點路徑。預覽是有限工作：等待延遲、顯示內容後結束；取消直接向外傳遞，以同步 RAII 清理。Cobalt 等待舊工作結束後才開始最新目標，不提供另一套非同步取消清理協定。一般懸停顏色仍是同步視覺狀態。整備在背景註冊延遲關閉預覽的 hover 工作；進入浮窗或回到裝備時，共用 hover 範圍取消這個延遲，保留閱讀位置。觸控每次按下重新註冊預覽，放開或取消後不顯示舊的長按工作。

每次開啟的初始化使用 `onOpen`，呼叫端不需要另外呼叫 `prepare()`；持續工作以 task 傳給 `ui.run(view, work)`。畫面關閉會取消並等待進行中的工作；例外回傳 `ui.run` 的等待者。框架不再沿子樹呼叫 `onPresentation()`。`draw()` 只繪製當前狀態，每次呈現都可能執行；固定控制項在建構子建立，每次開啟時重設資料或開始工作則使用 `onOpen`。

## Lambda 與生命週期

同步 lambda、回傳具名協程 task 的 lambda，以及捕捉式協程 lambda 都直接註冊：

```cpp
onClick(refreshButton, [this]
{
    refresh();
});
onClick(confirmButton, [this](UiFlow ui) -> UiTask<void>
{
    ConfirmDialog dialog;
    if (co_await ui.run(dialog) == 0)
    {
        apply();
    }
});
onBack(resultAction(-1));
```

操作、開啟及懸停工作都先將已註冊的動作複製到區域變數，保留閉包直到其 task 結束；同步動作在相同位置執行。註冊不會提早執行同步部分，也不需要額外的閉包保留協程。這個保證來自畫面動作範圍；在範圍外直接呼叫協程 lambda 時，呼叫端仍須持有閉包直到工作結束。閉包的存活不會延長其捕捉的參考或裸指標所指物件的生命週期。

根畫面由等待 `ui.run` 的呼叫端持有；子控制項由畫面以 unique ownership 持有。執行中的動作保留自己的工廠閉包，移除控制項不會取消該次動作，也不會延長控制項生命週期。跨越等待後可能失效的子控制項／遊戲資料應使用穩定 ID 或值快照。

動態建立的控制項應連同資料、樣式及 task 工廠一起更新。每幀組版時保留相同的 widget，讓按下到放開之間的擷取持續有效；改換邏輯內容時使舊手勢失效。特殊棋子捷徑可呼叫 `Widget::activate(factory)`，使用相同的前景閘門及工作範圍；普通點擊直接使用 `onClick`。

## 共用互動

一般畫面繼承 `UiScreen<Result>`，輸入由子控制項處理。`TextBox`、`Button`、`Head`、`TextInput` 及 `MenuList` 都是普通控制項，不持有完成結果。獨立對話框才使用 `UiScreen<Result, Content>`：例如 `InputBox` 包裝 `TextInput`，`MenuText` 是 `MenuDialog<MenuList>`。父畫面不必改寫子畫面的操作，也不從子控制項讀取上次結果；結果直接由 `co_await` 回傳。`Widget` 是自訂控制項及場景的低階擴充點。`UiRegion` 是不繪製外觀的互動目標，自繪按鈕也能沿用 `onClick`、命中及擷取。

點擊任意處繼續的畫面在其他控制項後方放置 `UiCanvasRegion`，範圍隨遊戲畫布更新。它沿用普通點擊擷取，確認沿祖先路徑交給畫面；沒有另一套全域啟動序列。在畫布外放開會取消該次點擊。

`setFocusNavigation(direction)` 設定共同的方向與焦點導航；`MenuList` 及 `UiFocusGroup` 只配置這套實作，沒有另一層 `Menu` 基類。`Widget::navigateFocus` 使用子項的順序或位置管理焦點，略過隱藏或停用的項目。確認使用焦點路徑判斷目標，不讀取按下的繪製狀態。`UiRegion::interaction()` 提供一致的懸停、鍵盤焦點及停用外觀；焦點來自同一條 widget 路徑，不另存畫面旗標。整備與選擇畫面的自繪控制項也使用此路徑。`UiToggle`、`UiSlider`、`UiChoice` 分別處理開關、百分比及循環選項，畫面只提供版面與資料。確認操作都使用 `onClick` task 綁定，沒有 `onActivate()`、`onConfirm()` 或 `onCancel()` 虛擬介面。

開關與選項在確認動作中更新值；滑桿拖曳及方向鍵編輯仍在同步輸入中更新。需要預覽時，在該值控制項以 `onChange(value)` 明確註冊同步監聽者；只有實際改變的值才通知，不沿 widget 樹尋找處理者。這個監聽者不能等待或重建控制項，協程操作仍使用 `onClick`。設定畫面以此更新預覽，接受後保存回傳的設定，取消或例外則由呼叫端還原。文字輸入只保留已提交的值與預編輯，不發出無人使用的值通知。

已註冊的動作消耗對應輸入；忙碌或拒絕時直接丟棄，不再傳給祖先。未註冊的輸入才沿祖先路徑傳遞。滑桿與捲動區直接消耗確認輸入，避免 Enter 啟動畫面的完成操作。`onDismiss` 綁定 Escape／返回鍵，`onContextMenu` 綁定右鍵／平台選單操作；需要兩者執行相同操作時使用 `onBack`，分派時沒有右鍵改用 dismissal 的後備路徑。

動作由控制項的包含關係找到所屬根畫面的工作範圍，不再透過全域分派狀態借用範圍。區域 `InputDispatch` 只斷言不能在輸入走訪中重建控制項，沒有全域分派深度計數器或動作範圍。動作工廠離開走訪後才執行。Hover 註冊仍有唯一編號，供替換或重新綁定控制項時辨識並取消舊預覽。

焦點容器借用一個直接子項的指標；子項由 `unique_ptr` 唯一持有，容器擴充不會移動控制項。移除子項時清除對應焦點，沒有 child tag 或重新編號。`focusedChild()` 是不可覆寫的查詢，儲存欄位只由框架管理；浮窗開啟時對實際子項呼叫 `focus()`，關閉時明確恢復原控制項。`focus()` 不改寫外觀狀態；應用程式自行持有選取項目及頁碼。選擇畫面返回時，以已保留的選取項目恢復焦點，不儲存結構索引。

戰前總覽預設將焦點放在繼續按鈕；方向鍵／Tab 可選取其他控制項，Enter 操作目前焦點。點擊棋子後，Enter 會操作該棋子，開始戰鬥仍需選取繼續按鈕。啟用空白處繼續時，棋子、裝備與羈絆仍可互動，只有背景空白處使用繼續操作。

`UiScreen<Result>` 預設使用 `UiBackground::SceneOnly`，覆蓋先前畫面的控制項而保留 `drawBackground()`。需要保留先前完整畫面的覆層以 `setBackgroundPolicy(PreviousScreen)` 配置，完全取代背景的場景使用 `None`；背景及導航按鍵配置不再使用虛擬方法。背景覆蓋與 `setDimBackground` 只在根呈現處處理，不影響子項輸入，也不沿樹傳遞繪製回呼。世界與標題背景在 `drawBackground()` 繪製；畫面的 `draw()` 不必檢查輸入擁有者來決定是否顯示。這項規則獨立於操作是否忙碌。

`layout()` 在繪製前準備自身幾何與子控制項，框架接著準備子項；`draw()` 只畫自身，子項由框架依序繪製。`drawBackground()` 及 `drawTopmostOverlay()` 僅呼叫可見的呈現根控制項，後者在一般內容全部完成後繪製提示或淡入淡出；被動裝飾仍可使用它，不要求取得輸入擁有權。

`UiScrollArea` 持有捲動狀態、滾輪、內容拖曳、滑桿、鍵盤捲動及取消。畫面提供 `layout(viewport, contentSize)`，使用 `offset()` 繪製內容，再呼叫 `drawScrollbars()`。`setFollowLatest` 用於即時日誌；使用者捲動會停止追蹤，內容增長則保留閱讀位置。`UiChoiceList` 加上等高選項、鍵盤選取及拖曳後不提交的規則。兩個日誌檢視都使用這些控制項。

控制器按住重複在輸入邊界產生相同的導航事件，放開或切換輸入擁有者即停止。裝置按鍵在共用邊界轉為 `UiNavigation`；`onNavigate` 只處理自訂操作，回傳 `false` 後框架繼續已配置的焦點導航，覆寫不需呼叫基底實作。子控制項消耗導航後，祖先不會再次處理；日誌等畫面的全域捲動快捷鍵使用 `UiScrollArea::scroll` 命令，不呼叫子控制項的輸入 hook。`nextUiFocus` 與 `spatialUiFocus` 共用焦點移動及停用目標的略過規則。戰鬥鏡頭的持續輸入在播放協程中、取得輸入時更新；全螢幕由 Engine 與 SystemSettings 同步，不另發 widget 回呼。

自繪棋子以 `UiPressGesture` 共用按下／放開配對、穩定目標、雙擊、觸控長按及取消。畫面只提供目標與操作；棋子身分或上陣狀態改變後，不會把舊手勢套用到替代目標。裝備浮窗是整備畫面的普通子項，內含 `UiScrollArea` 與關閉按鈕；釘選時顯示背景擷取區，外側第一下只關閉浮窗。捲動、拖曳、可拖動滑桿及鍵盤操作由共用控制項處理，不另存浮窗手勢或捲動狀態。命中與 hover 路徑不可覆寫；自繪控制項更換邏輯內容時仍使用版面 revision 取消舊手勢。樹的增刪直接取消被移除子樹的擷取，沒有逐祖先傳遞的樹 revision。

## 時間與持續流程

`UiTask<T>` 是 `boost::cobalt::task<T>`。呼叫協程只建立 task，`co_await` 才開始執行。具型別結果及例外回到等待者。事件迴圈入口只接受 `UiTask<void>`，結果在應用程式協程內以 `co_await` 組合。輸入及繪製本身也是 task，與應用程式以 Cobalt `left_race` 組合；SDL 每次呼叫 `SDL_AppIterate` 時輪詢同一個執行器。`UiTask<void>` 已有 `co_await` 時，結尾不必加 `co_return;`；提前返回，或純同步但必須成為協程的函數仍需要它。

`nextFrame()` 等待下一幀呈現；`delay()` 等待計時器。它們不泵送事件，也不表示畫面可以接受另一個操作。一般等待畫面結果不需要自己的逐幀迴圈。

有實際模擬／載入序列的控制器仍可使用低階 `ui.open(view)` 與 `openWithoutInput(view)`。它們立即註冊呈現，回傳 RAII `UiPresentation`；`presented()` 等待首次呈現。`open` 取得輸入擁有權，但沒有 `run` 的操作範圍便不接受輸入，適合阻擋下層操作的載入畫面；`openWithoutInput` 只呈現裝飾，不改變輸入擁有者。這些 handle 的析構只有同步解除呈現；操作工廠必須在 `ui.run` 管理的範圍中使用。

戰鬥、地圖與分段驗證以普通協程迴圈組合 `nextFrame()` 及業務操作，再作為工作傳給 `ui.run`，沒有逐幀操作工廠或指令／節拍 inbox。戰鬥播放與日誌更新是獨立工作，日誌開啟後仍可播放，戰鬥結束後仍可閱讀；返回戰場時才離開已結束的戰鬥。捲動、滑桿、鏡頭、文字輸入及觸控縮放保留同步辨識。

## 取消與驗證

並行組合直接使用 Cobalt `left_race`，以轉移所有權的 task 作為引數：第一個完成者決定結果或例外，其餘工作取消並等待結束，最後才解除呈現；落敗工作的較晚錯誤不覆蓋結果。已完成的等待保留成功結果，不在恢復後另外改判取消。框架不另外收集、排序或仲裁子工作的例外，也不為失敗另啟取消迴圈；程式錯誤直接向外傳遞。必要的儲存或其他業務操作應先 `co_await` 完成，再發出畫面結果。一般操作讓取消直接向外傳遞，以同步 RAII 清理，不需要攔截 `operation_aborted`。

`gameFlow(context)` 及 `runGame(workflow)` 保留遊戲導航範圍。返回開頭與關閉應用程式都是一般完成通知，由所屬的 `left_race` 取消及等待其他工作；通知端不自行拋出取消例外。系統提示透過同一個執行器、較高呈現優先權及受監督的系統協程運行。

UI 單元測試使用記憶體驅動器檢查延後執行、忙碌閘門、巢狀對話框、移除擁有者、懸停重定向、失敗與取消時的同步清理；不依賴遊戲資產或即時設定。

棋局戰鬥由 `BattleSceneHades : UiScreen<int>` 直接持有鏡頭、地圖呈現及播放狀態，不再繼承回合制戰鬥。腳本戰鬥也經由 `ChessStandaloneBattle` 及同一個棋局運行時執行；友軍先採用腳本指定角色，再由存檔隊伍補滿，不另開舊式隊伍選擇畫面。
