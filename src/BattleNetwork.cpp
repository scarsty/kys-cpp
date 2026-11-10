#include "BattleNetwork.h"

#ifdef WITH_NETWORK
#include "DrawableOnCall.h"
#include "Font.h"
#include "Save.h"
#include "TeamMenu.h"
#include "picosha2.h"
#include <random>

UiTask<void> BattleNetwork::sendMyAction(SerializableBattleAction action)
{
    asio::error_code error;
    co_await asio::async_write(socket_, asio::buffer(&action, sizeof(action)),
                               asio::redirect_error(asio::use_awaitable, error));
    if (error == asio::error::operation_aborted)
    {
        throw asio::system_error(error);
    }
    LOG("send {}\n", error.message());
}

UiTask<BattleNetwork::SerializableBattleAction> BattleNetwork::getOpponentAction()
{
    SerializableBattleAction action;
    co_await asio::async_read(socket_, asio::buffer(&action, sizeof(action)), asio::use_awaitable);
    co_return action;
}

UiTask<void> BattleNetwork::handshake(std::vector<RoleSave> myRoles)
{
    friends_ = std::move(myRoles);
    const auto endpoints = co_await resolver_.async_resolve(
        GameUtil::getInstance()->getString("network", "server", "138.197.200.52"), port_, asio::use_awaitable);
    co_await asio::async_connect(socket_, endpoints, asio::use_awaitable);
    int nameSize = static_cast<int>(strID_.size());
    const std::array<asio::const_buffer, 2> name{
        asio::buffer(&nameSize, sizeof(nameSize)), asio::buffer(strID_)
    };
    co_await asio::async_write(socket_, name, asio::use_awaitable);
    int accepted{ };
    co_await asio::async_read(socket_, asio::buffer(&accepted, sizeof(accepted)), asio::use_awaitable);
    if (!accepted)
    {
        throw asio::system_error(std::make_error_code(std::errc::not_connected));
    }
    co_await waitConnection();
    co_await exchangeSeed();
    co_await exchangeRoles();
    co_await validate();
}

UiTask<void> BattleNetwork::sendRoles()
{
    int count = static_cast<int>(friends_.size());
    co_await asio::async_write(socket_, asio::buffer(&count, sizeof(count)), asio::use_awaitable);
    co_await asio::async_write(socket_, asio::buffer(friends_), asio::use_awaitable);
    role_result_.insert(role_result_.end(), friends_.begin(), friends_.end());
}

UiTask<void> BattleNetwork::receiveRoles()
{
    int count{ };
    co_await asio::async_read(socket_, asio::buffer(&count, sizeof(count)), asio::use_awaitable);
    if (count < 0)
    {
        throw asio::system_error(std::make_error_code(std::errc::protocol_error));
    }
    const auto offset = role_result_.size();
    role_result_.resize(offset + count);
    co_await asio::async_read(socket_, asio::buffer(role_result_.data() + offset, count * sizeof(RoleSave)), asio::use_awaitable);
}

UiTask<void> BattleNetwork::validate()
{
    int count = static_cast<int>(validations_.size());
    co_await asio::async_write(socket_, asio::buffer(&count, sizeof(count)), asio::use_awaitable);
    int opponentCount{ };
    co_await asio::async_read(socket_, asio::buffer(&opponentCount, sizeof(opponentCount)), asio::use_awaitable);
    if (count != opponentCount)
    {
        throw asio::system_error(std::make_error_code(std::errc::protocol_error));
    }
    co_await asio::async_write(socket_, asio::buffer(validations_), asio::use_awaitable);
    std::vector<std::array<unsigned char, VALSIZE>> opponent(validations_.size());
    co_await asio::async_read(socket_, asio::buffer(opponent), asio::use_awaitable);
    if (validations_ != opponent)
    {
        throw asio::system_error(std::make_error_code(std::errc::protocol_error));
    }
}

UiTask<void> BattleHost::waitConnection()
{
    int command{ };
    do
    {
        co_await asio::async_read(socket_, asio::buffer(&command, sizeof(command)), asio::use_awaitable);
    } while (command != BattleClient::GO);
}

UiTask<void> BattleClient::waitConnection()
{
    const int command = GO;
    co_await asio::async_write(socket_, asio::buffer(&command, sizeof(command)), asio::use_awaitable);
}

UiTask<void> BattleHost::exchangeSeed()
{
    seed_ = std::random_device{ }();
    co_await asio::async_write(socket_, asio::buffer(&seed_, sizeof(seed_)), asio::use_awaitable);
}

UiTask<void> BattleClient::exchangeSeed()
{
    co_await asio::async_read(socket_, asio::buffer(&seed_, sizeof(seed_)), asio::use_awaitable);
}

UiTask<void> BattleHost::exchangeRoles()
{
    co_await sendRoles();
    co_await receiveRoles();
}

UiTask<void> BattleClient::exchangeRoles()
{
    co_await receiveRoles();
    co_await sendRoles();
}

UiTask<std::unique_ptr<BattleNetwork>> BattleNetworkFactory::MakeHost(UiFlow& ui, const std::string& id)
{
    auto host = std::make_unique<BattleHost>(ui.executor(), id, "31111");
    if (!co_await UI(ui, *host))
    {
        co_return nullptr;
    }
    co_return std::move(host);
}

UiTask<std::unique_ptr<BattleNetwork>> BattleNetworkFactory::MakeClient(UiFlow& ui, const std::string& id)
{
    auto client = std::make_unique<BattleClient>(ui.executor(), id, "31112");
    if (!co_await UI(ui, *client))
    {
        co_return nullptr;
    }
    co_return std::move(client);
}

UiTask<bool> BattleNetworkFactory::UI(UiFlow& ui, BattleNetwork& net)
{
    // 选择队友
    auto team = std::make_shared<TeamMenu>();
    team->setMode(1);
    co_await team->run(ui);
    auto friends = team->getRoles();

    std::vector<RoleSave> serializableRoles;
    for (auto r : friends)
    {
        RoleSave me;
        std::memcpy(&me, r, sizeof(me));
        serializableRoles.push_back(me);
    }

    static_assert(BattleNetwork::VALSIZE == picosha2::k_digest_size, "validation size mismatch");
    // 版本验证
    std::array<unsigned char, BattleNetwork::VALSIZE> version = { 0 };
    std::string verStr(GameUtil::VERSION());
    if (verStr.size() > BattleNetwork::VALSIZE)
    {
        co_return false;
    }
    if (!verStr.empty())
    {
        std::memcpy(version.data(), verStr.data(), verStr.size());
    }
    net.addValidation(std::move(version));

    const auto MagicSize = sizeof(MagicSave);
    std::vector<unsigned char> magicByteArr(Save::getInstance()->getMagics().size() * MagicSize);
    int idx = 0;
    for (auto magic : Save::getInstance()->getMagics())
    {
        std::memcpy(&magicByteArr[idx * MagicSize], magic, MagicSize);
        idx += 1;
    }
    std::array<unsigned char, BattleNetwork::VALSIZE> magicHash;
    picosha2::hash256(magicByteArr, magicHash);
    net.addValidation(std::move(magicHash));

    auto waitThis = std::make_shared<DrawableOnCall>([](DrawableOnCall*)
                                                     {
                                                         Font::getInstance()->draw("等待對方玩家連線...", 40, 30, 30, { 200, 200, 50, 255 });
                                                     });
    auto waiting = ui.show(*waitThis);
    auto inputBlock = waiting.blockInput();
    co_await waiting.presented();
    try
    {
        co_await net.handshake(std::move(serializableRoles));
    } catch (const asio::system_error& error)
    {
        if (error.code() == asio::error::operation_aborted)
        {
            throw;
        }
        LOG("handshake {}\n", error.what());
        co_return false;
    }
    co_return true;
}
#endif
