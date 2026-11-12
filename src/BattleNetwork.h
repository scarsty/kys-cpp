#pragma once
#include "UiFlow.h"
#ifdef WITH_NETWORK
#include <boost/asio.hpp>
#endif
#include "BattleMenu.h"
#include "GameUtil.h"
#include <array>
#include <memory>
#include <system_error>

class BattleNetwork
{
public:
    static constexpr std::size_t VALSIZE = 32;

    struct SerializableBattleAction
    {
        int Action{ };
        int MoveX{ }, MoveY{ };
        int ActionX{ }, ActionY{ };
        int magicID = 0;
        int itemID = -1;

        void print()
        {
            LOG("action {}, movex {}, movey {}, actionx {}, actiony {} magic {}, item {}\n", Action, MoveX, MoveY, ActionX, ActionY, magicID, itemID);
        }
    };

    static_assert(sizeof(SerializableBattleAction) == 28, "introduced extra struct padding");

    virtual ~BattleNetwork() = default;

    bool isHost() const
    {
        return is_host_;
    }

    void getResults(unsigned int& seed, int& friends, std::vector<RoleSave>& finalRoles)
    {
        seed = seed_;
        friends = static_cast<int>(friends_.size());
        finalRoles = std::move(role_result_);
    }
#ifdef WITH_NETWORK
    [[nodiscard]] UiTask<void> sendMyAction(SerializableBattleAction action);
    [[nodiscard]] UiTask<SerializableBattleAction> getOpponentAction();
    [[nodiscard]] UiTask<void> handshake(std::vector<RoleSave> myRoles);

    void addValidation(std::array<unsigned char, VALSIZE> bytes)
    {
        validations_.push_back(std::move(bytes));
    }

#else
    [[nodiscard]] UiTask<void> sendMyAction(SerializableBattleAction)
    {
        throw boost::system::system_error(boost::asio::error::operation_not_supported);
        co_return;
    }

    [[nodiscard]] UiTask<SerializableBattleAction> getOpponentAction()
    {
        throw boost::system::system_error(boost::asio::error::operation_not_supported);
        co_return SerializableBattleAction{ };
    }
#endif

protected:
#ifdef WITH_NETWORK
    BattleNetwork(boost::asio::any_io_executor executor, const std::string& id, const std::string& port, bool host) : resolver_(executor), socket_(executor), strID_(id), port_(port), is_host_(host)
    {
    }

    virtual UiTask<void> waitConnection() = 0;
    virtual UiTask<void> exchangeSeed() = 0;
    virtual UiTask<void> exchangeRoles() = 0;
    UiTask<void> sendRoles();
    UiTask<void> receiveRoles();
    UiTask<void> validate();

    boost::asio::ip::tcp::resolver resolver_;
    boost::asio::ip::tcp::socket socket_;
    std::string strID_;
    std::string port_;
    std::vector<std::array<unsigned char, VALSIZE>> validations_;
#endif
    bool is_host_{ };
    std::vector<RoleSave> friends_;
    std::vector<RoleSave> role_result_;
    unsigned int seed_{ };
};

#ifdef WITH_NETWORK
class BattleHost : public BattleNetwork
{
public:
    BattleHost(boost::asio::any_io_executor executor, const std::string& id, const std::string& port) : BattleNetwork(executor, id, port, true)
    {
    }

protected:
    UiTask<void> waitConnection() override;
    UiTask<void> exchangeSeed() override;
    UiTask<void> exchangeRoles() override;
};

class BattleClient : public BattleNetwork
{
public:
    static constexpr int GO = 42;

    BattleClient(boost::asio::any_io_executor executor, const std::string& id, const std::string& port) : BattleNetwork(executor, id, port, false)
    {
    }

protected:
    UiTask<void> waitConnection() override;
    UiTask<void> exchangeSeed() override;
    UiTask<void> exchangeRoles() override;
};
#endif

class BattleNetworkFactory
{
public:
#ifdef WITH_NETWORK
    [[nodiscard]] static UiTask<std::unique_ptr<BattleNetwork>> MakeHost(UiFlow& ui, const std::string& id);
    [[nodiscard]] static UiTask<std::unique_ptr<BattleNetwork>> MakeClient(UiFlow& ui, const std::string& id);

private:
    [[nodiscard]] static UiTask<bool> UI(UiFlow& ui, BattleNetwork& net);
#else
    [[nodiscard]] static UiTask<std::unique_ptr<BattleNetwork>> MakeHost(UiFlow&, const std::string&)
    {
        co_return nullptr;
    }

    [[nodiscard]] static UiTask<std::unique_ptr<BattleNetwork>> MakeClient(UiFlow&, const std::string&)
    {
        co_return nullptr;
    }
#endif
};
