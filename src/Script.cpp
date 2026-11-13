#include "Script.h"
#include "UIRenderer.h"
#include "UiFlow.h"
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
// WASM/Android stub: Script is fully inlined in the header, nothing needed here
#else
#include "Event.h"
#include "EventMacro.h"
#include "Font.h"
#include "NewSave.h"
#include "filefunc.h"
#include "strfunc.h"
#include <array>
#include <functional>

int rModifier(auto data_name, auto getDataFromIndex, lua_State* L)
{
    int index = lua_tonumber(L, 1);
    std::string name = lua_tostring(L, 2);
    int offset = -1;
    if (lua_isnumber(L, 2))
    {
        offset = lua_tonumber(L, 2);
    }
    int n = lua_gettop(L);
    for (auto& info : NewSave::getFieldInfo(data_name))
    {
        if (name == info.name || name == info.name0 || offset == info.offset / sizeof(int))    //偏移的方法是向下兼容，不推荐使用
        {
            char* p = (char*)(std::invoke(getDataFromIndex, Save::getInstance(), index)) + info.offset;
            if (info.type == 0)
            {
                if (n == 2)
                {
                    lua_pushnumber(L, *(int*)p);
                }
                else
                {
                    *(int*)p = lua_tonumber(L, 3);
                }
            }
            else
            {
                if (n == 2)
                {
                    lua_pushstring(L, p);
                }
                else
                {
                    std::string str = lua_tostring(L, 3);
                    memset(p, 0, info.length);
                    memcpy(p, str.c_str(), str.size());
                }
            }
            break;
        }
    }
    if (n == 2)
    {
        return 1;
    }
    else
    {
        return 0;
    }
}

int p50_32_value = 0;
int p50_32_pos = INT_MAX;

int lua_tonumber1(lua_State* L, int idx)
{
    int n = lua_gettop(L);
    int r = lua_tointeger(L, idx);
    if (idx == p50_32_pos)
    {
        r = p50_32_value;
        p50_32_pos = INT_MAX;
    }
    return r;
}

Script::Script()
{
    lua_state_ = luaL_newstate();

    luaL_openlibs(lua_state_);
    luaopen_base(lua_state_);
    luaopen_table(lua_state_);
    luaopen_math(lua_state_);
    luaopen_string(lua_state_);

    registerEventFunctions();
}

Script::~Script()
{
    lua_close(lua_state_);
}

UiTask<int> Script::runScript(UiFlow& ui, std::string filename)
{
    std::string content = filefunc::readFileToString(filename);
    LOG("{}\n", content);
    std::transform(content.begin(), content.end(), content.begin(), ::tolower);
    co_return co_await runScriptString(ui, std::move(content));
}

UiTask<int> Script::runScriptString(UiFlow& ui, std::string content)
{
    const int status = co_await UiLua::run(ui, lua_state_, std::move(content));
    if (status != LUA_OK)
    {
        LOG("\nError: {}\n", lua_tostring(lua_state_, -1));
        lua_pop(lua_state_, 1);
    }
    co_return status;
}

namespace
{
[[nodiscard]] UiTask<int> awaitVoidInstruction(UiFlow& ui, UiTask<void> task)
{
    co_await std::move(task);
    co_return 0;
}

[[nodiscard]] UiTask<int> awaitTalk(UiFlow& ui, std::string text, int head, int style, int voice)
{
    co_await Event::getInstance()->newTalk(ui, text, head, style, voice);
    co_return 0;
}

[[nodiscard]] UiTask<int> awaitMenu(UiFlow& ui, lua_State* L, std::vector<std::string> items, int x, int y)
{
    MenuText menu;
    menu.setStrings(items);
    menu.setPosition(x, y);
    const int choice = co_await ui.choose(menu);
    lua_pushinteger(L, choice + 1);
    co_return 1;
}
}    //namespace

int Script::registerEventFunctions()
{
#define REGISTER_INSTRUCT_ALIAS(name, function) \
    { \
        auto function = [](lua_State* L) -> int \
        { \
            constexpr std::size_t arg_count = arg_counter<decltype(&Event::function), Event>::value; \
            std::array<int, arg_count> args; \
            for (int i = 0; i < arg_count; i++) \
            { \
                args[i] = lua_tonumber1(L, i + 1); \
            } \
            return runner(&Event::function, Event::getInstance(), args, L); \
        }; \
        std::string name_str = name; \
        std::transform(name_str.begin(), name_str.end(), name_str.begin(), ::tolower); \
        lua_register(lua_state_, name_str.c_str(), function); \
    }

#define REGISTER_INSTRUCT(function) REGISTER_INSTRUCT_ALIAS(#function, function)

    auto blank = [](lua_State* L) -> int
    {
        return 0;
    };

#define FOR_EXIT_TO_TITLE \
    if (Event::getInstance()->isExiting()) { return 0; }

    REGISTER_INSTRUCT(oldTalk);
    REGISTER_INSTRUCT(addItem);
    REGISTER_INSTRUCT(modifyEvent);
    REGISTER_INSTRUCT(isUsingItem);
    REGISTER_INSTRUCT(askBattle);
    REGISTER_INSTRUCT(tryBattle);
    REGISTER_INSTRUCT(forceExit);
    REGISTER_INSTRUCT(changeMainMapMusic);
    REGISTER_INSTRUCT(askJoin);
    REGISTER_INSTRUCT(join);
    REGISTER_INSTRUCT(askRest);
    REGISTER_INSTRUCT(rest);
    REGISTER_INSTRUCT(lightScene);
    REGISTER_INSTRUCT(darkScene);
    REGISTER_INSTRUCT(dead);
    REGISTER_INSTRUCT(inTeam);
    REGISTER_INSTRUCT(setSubMapLayerData);
    REGISTER_INSTRUCT(haveItemBool);
    REGISTER_INSTRUCT(oldSetScenePosition);
    REGISTER_INSTRUCT(teamIsFull);
    REGISTER_INSTRUCT(leaveTeam);
    REGISTER_INSTRUCT(zeroAllMP);
    REGISTER_INSTRUCT(setRoleUsePoison);
    REGISTER_INSTRUCT(subMapViewFromTo);
    REGISTER_INSTRUCT(add3EventNum);
    REGISTER_INSTRUCT(playAnimation);
    REGISTER_INSTRUCT(checkRoleMorality);
    REGISTER_INSTRUCT(checkRoleAttack);
    REGISTER_INSTRUCT(walkFromTo);
    REGISTER_INSTRUCT(checkEnoughMoney);
    REGISTER_INSTRUCT(addItemWithoutHint);
    REGISTER_INSTRUCT(oldLearnMagic);
    REGISTER_INSTRUCT(addIQ);
    REGISTER_INSTRUCT(setRoleMagic);
    REGISTER_INSTRUCT(checkRoleSexual);
    REGISTER_INSTRUCT(addMorality);
    REGISTER_INSTRUCT(changeSubMapPic);
    REGISTER_INSTRUCT(openSubMap);
    REGISTER_INSTRUCT(setTowards);
    REGISTER_INSTRUCT(roleAddItem);
    REGISTER_INSTRUCT(checkFemaleInTeam);
    REGISTER_INSTRUCT(play2Amination);
    REGISTER_INSTRUCT(play3Amination);
    REGISTER_INSTRUCT(addSpeed);
    REGISTER_INSTRUCT(addMaxMP);
    REGISTER_INSTRUCT(addAttack);
    REGISTER_INSTRUCT(addMaxHP);
    REGISTER_INSTRUCT(setMPType);
    REGISTER_INSTRUCT(checkHave5Item);
    REGISTER_INSTRUCT(askSoftStar);
    REGISTER_INSTRUCT(showMorality);
    REGISTER_INSTRUCT(showFame);
    REGISTER_INSTRUCT(openAllSubMap);
    REGISTER_INSTRUCT(checkEventID);
    REGISTER_INSTRUCT(addFame);
    REGISTER_INSTRUCT(breakStoneGate);
    REGISTER_INSTRUCT(fightForTop);
    REGISTER_INSTRUCT(allLeave);
    REGISTER_INSTRUCT(checkSubMapPic);
    REGISTER_INSTRUCT(check14BooksPlaced);
    REGISTER_INSTRUCT(backHome);
    REGISTER_INSTRUCT(setSexual);
    REGISTER_INSTRUCT(shop);
    REGISTER_INSTRUCT(playMusic);
    REGISTER_INSTRUCT(playWave);

    REGISTER_INSTRUCT(instruct_0);
    REGISTER_INSTRUCT(instruct_1);
    REGISTER_INSTRUCT(instruct_2);
    REGISTER_INSTRUCT(instruct_3);
    REGISTER_INSTRUCT(instruct_4);
    REGISTER_INSTRUCT(instruct_5);
    REGISTER_INSTRUCT(instruct_6);
    REGISTER_INSTRUCT(instruct_7);
    REGISTER_INSTRUCT(instruct_8);
    REGISTER_INSTRUCT(instruct_9);
    REGISTER_INSTRUCT(instruct_10);
    REGISTER_INSTRUCT(instruct_11);
    REGISTER_INSTRUCT(instruct_12);
    REGISTER_INSTRUCT(instruct_13);
    REGISTER_INSTRUCT(instruct_14);
    REGISTER_INSTRUCT(instruct_15);
    REGISTER_INSTRUCT(instruct_16);
    REGISTER_INSTRUCT(instruct_17);
    REGISTER_INSTRUCT(instruct_18);
    REGISTER_INSTRUCT(instruct_19);
    REGISTER_INSTRUCT(instruct_20);
    REGISTER_INSTRUCT(instruct_21);
    REGISTER_INSTRUCT(instruct_22);
    REGISTER_INSTRUCT(instruct_23);
    REGISTER_INSTRUCT(instruct_24);
    REGISTER_INSTRUCT(instruct_25);
    REGISTER_INSTRUCT(instruct_26);
    REGISTER_INSTRUCT(instruct_27);
    REGISTER_INSTRUCT(instruct_28);
    REGISTER_INSTRUCT(instruct_29);
    REGISTER_INSTRUCT(instruct_30);
    REGISTER_INSTRUCT(instruct_31);
    REGISTER_INSTRUCT(instruct_32);
    REGISTER_INSTRUCT(instruct_33);
    REGISTER_INSTRUCT(instruct_34);
    REGISTER_INSTRUCT(instruct_35);
    REGISTER_INSTRUCT(instruct_36);
    REGISTER_INSTRUCT(instruct_37);
    REGISTER_INSTRUCT(instruct_38);
    REGISTER_INSTRUCT(instruct_39);
    REGISTER_INSTRUCT(instruct_40);
    REGISTER_INSTRUCT(instruct_41);
    REGISTER_INSTRUCT(instruct_42);
    REGISTER_INSTRUCT(instruct_43);
    REGISTER_INSTRUCT(instruct_44);
    REGISTER_INSTRUCT(instruct_45);
    REGISTER_INSTRUCT(instruct_46);
    REGISTER_INSTRUCT(instruct_47);
    REGISTER_INSTRUCT(instruct_48);
    REGISTER_INSTRUCT(instruct_49);
    REGISTER_INSTRUCT(instruct_50);
    REGISTER_INSTRUCT(instruct_51);
    REGISTER_INSTRUCT(instruct_52);
    REGISTER_INSTRUCT(instruct_53);
    REGISTER_INSTRUCT(instruct_54);
    REGISTER_INSTRUCT(instruct_55);
    REGISTER_INSTRUCT(instruct_56);
    REGISTER_INSTRUCT(instruct_57);
    REGISTER_INSTRUCT(instruct_58);
    REGISTER_INSTRUCT(instruct_59);
    REGISTER_INSTRUCT(instruct_60);
    REGISTER_INSTRUCT(instruct_61);
    REGISTER_INSTRUCT(instruct_62);
    REGISTER_INSTRUCT(instruct_63);
    REGISTER_INSTRUCT(instruct_64);
    lua_register(lua_state_, "instruct_65", blank);
    REGISTER_INSTRUCT(instruct_66);
    REGISTER_INSTRUCT(instruct_67);

    //REGISTER_INSTRUCT(instruct_50e);

    auto instruct_50e = [](lua_State* L) -> int
    {
        std::array<int, 7> args{ };
        for (int i = 0; i < 7; i++)
        {
            args[i] = lua_tonumber1(L, i + 1);
        }
        UiLua::queue(L, awaitVoidInstruction(UiLua::flow(L), Event::getInstance()->instruct_50e(UiLua::flow(L), args[0], args[1], args[2], args[3], args[4], args[5], args[6], &p50_32_pos, &p50_32_value)));
        return UiLua::yield(L);
    };
    lua_register(lua_state_, "instruct_50e", instruct_50e);

    //以下为新指令

    auto newTalk = [](lua_State* L) -> int
    {
        {
            std::vector<int> args(7, -1);
            int i1 = 1;
            std::string str, name;
            int n = lua_gettop(L);
            for (int i = 0; i < n; i++)
            {
                if (lua_isnumber(L, i + 1))
                {
                    args[i1++] = lua_tonumber(L, i + 1);
                }
                else if (lua_isstring(L, i + 1))
                {
                    if (str.empty())
                    {
                        str = lua_tostring(L, i + 1);
                    }
                    else
                    {
                        name = lua_tostring(L, i + 1);
                    }
                }
            }
            if (str.empty())
            {
                str = (lua_tostring(L, 1));
            }
            UiLua::queue(L, awaitTalk(UiLua::flow(L), std::move(str), args[1], args[2], args[3]));
        }
        return UiLua::yield(L);
    };
    lua_register(lua_state_, "newtalk", newTalk);
    lua_register(lua_state_, "talk", newTalk);

    auto getItemCountInBag = [](lua_State* L) -> int
    {
        int i = lua_tonumber(L, 1);
        i = Save::getInstance()->getItemCountInBag(i);
        lua_pushnumber(L, i);
        return 1;
    };
    lua_register(lua_state_, "getitemcountinbag", getItemCountInBag);

    auto autoSave = [](lua_State* L) -> int
    {
        Save::getInstance()->save(11);
        return 0;
    };
    lua_register(lua_state_, "autosave", autoSave);

    auto runSql = [](lua_State* L) -> int
    {
        std::string cmd(lua_tostring(L, 1));
        Save::getInstance()->runSql(cmd);
        return 0;
    };
    lua_register(lua_state_, "runsql", runSql);

    auto getRole = [](lua_State* L)
    {
        return rModifier("Role", &Save::getRole, L);
    };
    lua_register(lua_state_, "getrole", getRole);
    lua_register(lua_state_, "setrole", getRole);

    auto getItem = [](lua_State* L)
    {
        return rModifier("Item", &Save::getItem, L);
    };
    lua_register(lua_state_, "getitem", getItem);
    lua_register(lua_state_, "setitem", getItem);

    auto getMagic = [](lua_State* L)
    {
        return rModifier("Magic", &Save::getMagic, L);
    };
    lua_register(lua_state_, "getmagic", getMagic);
    lua_register(lua_state_, "setmagic", getMagic);

    auto getSubMapInfo = [](lua_State* L)
    {
        return rModifier("SubMapInfo", &Save::getSubMapInfo, L);
    };
    lua_register(lua_state_, "getsubmapinfo", getSubMapInfo);
    lua_register(lua_state_, "setsubmapinfo", getSubMapInfo);

    auto getShop = [](lua_State* L)
    {
        return rModifier("Shop", &Save::getShop, L);
    };
    lua_register(lua_state_, "getshop", getShop);
    lua_register(lua_state_, "setshop", getShop);

    auto drawRect = [](lua_State* L)
    {
        int x = lua_tonumber(L, 1);
        int y = lua_tonumber(L, 2);
        int width = lua_tonumber(L, 3);
        int height = lua_tonumber(L, 4);
        UIRenderer::getInstance()->fillColor({ 0, 0, 128 }, x, y, width, height);
        return 0;
    };
    lua_register(lua_state_, "drawrect", drawRect);

    auto drawString = [](lua_State* L)
    {
        std::string str = lua_tostring(L, 1);
        int x = lua_tonumber(L, 2);
        int y = lua_tonumber(L, 3);
        Font::getInstance()->draw(str, 20, x, y, { 255, 255, 255, 255 });
        return 0;
    };
    lua_register(lua_state_, "drawstring", drawRect);

    auto getTalk = [](lua_State* L)
    {
        int index = lua_tonumber(L, 1);
        std::string str = Event::getInstance()->getTalkContent(index);
        lua_pushstring(L, str.c_str());
        return 1;
    };
    lua_register(lua_state_, "gettalk", getTalk);

    auto menu = [](lua_State* L) -> int
    {
        {
            std::vector<std::string> items;
            int x = lua_tonumber(L, 1);
            int y = lua_tonumber(L, 2);
            int n = lua_tonumber(L, 4);
            for (int i = 0; i <= n; i++)
            {
                lua_pushnumber(L, i);
                lua_gettable(L, 3);    //获取table中的第i个元素
                if (lua_isstring(L, -1))
                {
                    items.push_back(lua_tostring(L, -1));
                }
                lua_pop(L, 1);    //弹出table中的元素
            }
            UiLua::queue(L, awaitMenu(UiLua::flow(L), L, std::move(items), x, y));
        }
        return UiLua::yield(L);
    };
    lua_register(lua_state_, "menu", menu);

    auto getItemAmount = [](lua_State* L) -> int
    {
        int item_id = lua_tonumber(L, 1);
        int amount = Save::getInstance()->getItemCountInBag(item_id);
        lua_pushnumber(L, amount);
        return 1;
    };
    lua_register(lua_state_, "getitemamount", getItemAmount);

    luaL_dostring(lua_state_, "x = {}; for i = 0,32767 do x[i] = 0; end;");

    return 0;
}

#endif // !__EMSCRIPTEN__ && !__ANDROID__
