#ifndef KYS_TESTS_UI_TEST_DRIVER_H
#define KYS_TESTS_UI_TEST_DRIVER_H

#include <chrono>
#include <thread>
#include <utility>

// 記憶體測試代替 SDL 提供 tick；正式程式只有 SDL 擁有事件迴圈。
template <class Ui, class... Tasks>
void runUi(Ui& ui, Tasks... tasks)
{
    ui.start(std::move(tasks)...);
    while (ui.iterate())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

#endif // KYS_TESTS_UI_TEST_DRIVER_H
