#pragma once
#include "FunctionTrait.h"
#include "GameUtil.h"
#include "Menu.h"
#include "Random.h"
#include "SubScene.h"
#include "Talk.h"
#include "UiDrawing.h"
#include "UiFlow.h"

//event_id表示在kdef中的编号，event_index表示在场景中的编号

class Event
{
public:
    static Event* getInstance()
    {
        static Event e;
        return &e;
    }

    bool loadEventData();    //加载事件数据
    //这里再设计
    [[nodiscard]] UiTask<bool> callEvent(UiFlow& ui, int event_id, Widget* subscene = nullptr, int supmap_id = -1, int item_id = -1, int event_index = -1, int x = -1, int y = -1);    //调用指令的内容写这里

    int getLeaveEvent(Role* role);
    [[nodiscard]] UiTask<void> callLeaveEvent(UiFlow& ui, Role* role);
    void forceExit();
    void setUseScript(int u);

    bool isExiting() { return exit_; }

    //以下大部分参数为int，请注意游戏数据中使用的是int16_t，有降低效率的可能
    //void clear() {}
    [[nodiscard]] UiTask<void> oldTalk(UiFlow& ui, int talk_id, int head_id, int style);
    [[nodiscard]] UiTask<void> newTalk(UiFlow& ui, const std::string& talk_content, int head_id, int style, int voice);
    [[nodiscard]] UiTask<void> addItem(UiFlow& ui, int item_id, int count);
    void modifyEvent(int submap_id, int event_index, int cannotWalk, int Num, int Event1, int Event2, int Event3,
        int BeginPic1, int EndPic, int BeginPic2, int PicDelay, int x, int y);
    bool isUsingItem(int item_id);
    [[nodiscard]] UiTask<bool> askBattle(UiFlow& ui);
    [[nodiscard]] UiTask<bool> tryBattle(UiFlow& ui, int battle_id);
    void changeMainMapMusic(int music_id);
    [[nodiscard]] UiTask<bool> askJoin(UiFlow& ui);
    [[nodiscard]] UiTask<void> join(UiFlow& ui, int role_id);
    [[nodiscard]] UiTask<bool> askRest(UiFlow& ui);
    void rest();
    [[nodiscard]] UiTask<void> lightScene(UiFlow& ui);
    [[nodiscard]] UiTask<void> darkScene(UiFlow& ui);
    void dead(UiFlow& ui);
    bool inTeam(int role_id);
    void setSubMapLayerData(int submap_id, int layer, int x, int y, int v);
    bool haveItemBool(int item_id);
    void oldSetScenePosition(int x, int y);
    bool teamIsFull();
    void leaveTeam(int role_id);
    void zeroAllMP();
    void setRoleUsePoison(int role_id, int v);
    //void blank() {}
    [[nodiscard]] UiTask<void> subMapViewFromTo(UiFlow& ui, int x0, int y0, int x1, int y1);
    void add3EventNum(int submap_id, int event_index, int v1, int v2, int v3);
    [[nodiscard]] UiTask<void> playAnimation(UiFlow& ui, int event_index, int begin_pic, int end_pic);
    bool checkRoleMorality(int role_id, int low, int high);
    bool checkRoleAttack(int role_id, int low, int high);
    [[nodiscard]] UiTask<void> walkFromTo(UiFlow& ui, int x0, int y0, int x1, int y1);
    bool checkEnoughMoney(int money_count);
    void addItemWithoutHint(int item_id, int count);
    [[nodiscard]] UiTask<void> oldLearnMagic(UiFlow& ui, int role_id, int magic_id, int no_display);
    [[nodiscard]] UiTask<void> addIQ(UiFlow& ui, int role_id, int value);
    void setRoleMagic(int role_id, int magic_index_role, int magic_id, int level);
    bool checkRoleSexual(int sexual);
    void addMorality(int value);
    void changeSubMapPic(int submap_id, int layer, int old_pic, int new_pic);
    void openSubMap(int submap_id);
    void setTowards(int towards);
    void roleAddItem(int role_id, int item_id, int count);
    bool checkFemaleInTeam();
    [[nodiscard]] UiTask<void> play2Amination(UiFlow& ui, int event_index1, int begin_pic1, int end_pic1, int event_index2, int begin_pic2, int end_pic2);
    [[nodiscard]] UiTask<void> play3Amination(UiFlow& ui, int event_index1, int begin_pic1, int end_pic1, int event_index2, int begin_pic2, int event_index3, int begin_pic3);
    [[nodiscard]] UiTask<void> addSpeed(UiFlow& ui, int role_id, int value);
    [[nodiscard]] UiTask<void> addMaxMP(UiFlow& ui, int role_id, int value);
    [[nodiscard]] UiTask<void> addAttack(UiFlow& ui, int role_id, int value);
    [[nodiscard]] UiTask<void> addMaxHP(UiFlow& ui, int role_id, int value);
    void setMPType(int role_id, int value);
    bool checkHave5Item(int item_id1, int item_id2, int item_id3, int item_id4, int item_id5);
    [[nodiscard]] UiTask<void> askSoftStar(UiFlow& ui);
    [[nodiscard]] UiTask<void> showMorality(UiFlow& ui);
    [[nodiscard]] UiTask<void> showFame(UiFlow& ui);
    void openAllSubMap();
    bool checkEventID(int event_index, int value);
    void addFame(int value);
    [[nodiscard]] UiTask<void> breakStoneGate(UiFlow& ui);
    [[nodiscard]] UiTask<void> fightForTop(UiFlow& ui);
    void allLeave();
    bool checkSubMapPic(int submap_id, int event_index, int pic);
    bool check14BooksPlaced();
    [[nodiscard]] UiTask<void> backHome(UiFlow& ui, int event_index1, int begin_pic1, int end_pic1, int event_index2, int begin_pic2, int end_pic2);
    void setSexual(int role_id, int value);
    [[nodiscard]] UiTask<void> shop(UiFlow& ui);
    void playMusic(int music_id);
    void playWave(int wave_id);

    void arrangeBag();
    void clearTalkBox();

    void blank() { }

    const std::string& getTalkContent(int talk_id)
    {
        static const std::string empty;
        if (talk_id < 0 || talk_id >= talk_contents_.size())
        {
            return empty;
        }
        return talk_contents_[talk_id];
    }

    int e_GetValue(int bit, int t, int x)
    {
        int i = t & (1 << bit);
        if (i == 0)
        {
            return x;
        }
        else
        {
            return x50[x];
        }
    }

    //扩展的50指令，传入下一个指令的指针，某一条需要
    [[nodiscard]] UiTask<void> instruct_50e(UiFlow& ui, int code, int e1, int e2, int e3, int e4, int e5, int e6, int* code_ptr = nullptr, int* code_value = nullptr);

    void print_e(const std::vector<int>& e, int i, int size)
    {
        auto v = std::vector<int>(e.begin() + i, e.begin() + i + size);
        LOG("{}\n", v);
    }

    template <typename F, typename C, std::size_t... I>
    [[nodiscard]] UiTask<void> runner_impl(UiFlow& ui, F f, C* c, const std::vector<int>& e, int& i, std::index_sequence<I...>)
    {
        const auto start = i;
        i += sizeof...(I) + 1;
        using Result = decltype(invokeUiInstruction(ui, f, c, e[I + start + 1]...));
        constexpr bool branches = std::is_same_v<Result, bool> || std::is_same_v<Result, UiTask<bool>>;
        print_e(e, start + 1, sizeof...(I) + (branches ? 2 : 0));
        if constexpr (branches)
        {
            bool accepted{ };
            if constexpr (std::is_same_v<Result, bool>)
            {
                accepted = invokeUiInstruction(ui, f, c, e[I + start + 1]...);
            }
            else
            {
                accepted = co_await invokeUiInstruction(ui, f, c, e[I + start + 1]...);
            }
            i += e[i + (accepted ? 0 : 1)];
            i += 2;
        }
        else if constexpr (std::is_same_v<Result, UiTask<void>>)
        {
            co_await invokeUiInstruction(ui, f, c, e[I + start + 1]...);
        }
        else
        {
            invokeUiInstruction(ui, f, c, e[I + start + 1]...);
        }
        // 純同步指令的樣板實體也必須建立協程。
        co_return;
    }

    template <typename F, typename C>
    [[nodiscard]] UiTask<void> runner(UiFlow& ui, F f, C* c, const std::vector<int>& e, int& i)
    {
        co_await runner_impl(ui, f, c, e, i, std::make_index_sequence<arg_counter<F, C>::value>{ });
    }

private:
    UiDrawing eventDrawing_;

    [[nodiscard]] UiTask<bool> executeEvent(UiFlow& ui, int event_id, Widget* subscene = nullptr, int supmap_id = -1,
        int item_id = -1, int event_index = -1, int x = -1, int y = -1);

    Event();
    virtual ~Event();

    std::vector<int> offset, length;
    std::vector<std::string> talk_contents_;
    std::vector<std::vector<int>> kdef_;

    std::unordered_map<std::string, int> talk_to_num_;

    int leave_event_0_;
    std::vector<int> leave_event_id_;

    // 两个对话，用于上面和下面，两个可以同时显示
    // 视需要可增加更多
    std::unique_ptr<Talk> talk_box_up_;
    std::unique_ptr<Talk> talk_box_down_;

    // 专用于显示确认和取消选项
    std::unique_ptr<MenuText> menu2_;
    // 专用于显示一个文本框
    std::unique_ptr<DismissibleTextBox> text_box_;
    int event_id_ = -1;

    RandomDouble rand_;

    SubScene* subscene_;
    int submap_id_;
    int x_, y_;
    int event_index_;
    int item_id_;
    Item* item_;
    //Save* save_;
    bool exit_ = false;
    int use_script_ = 1;

    SubMapInfo* getSubMapRecordFromID(int submap_id);

    int x50[0x10000];
};
