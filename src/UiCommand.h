#pragma once

// 傳統遊戲畫面的具值指令；只保留接受時的選項，不保留控制項指標。
struct UiCommand
{
    enum class Kind
    {
        Confirm,
        Cancel,
        ContextMenu,
        Console,
        QuickChess,
        Interact
    };
    Kind kind{ };
    int value = -1;
};
