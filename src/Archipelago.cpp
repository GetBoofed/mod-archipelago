/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license: https://github.com/azerothcore/azerothcore-wotlk/blob/master/LICENSE-AGPL3
 */

#include "Chat.h"
#include "ConfigValueCache.h"
#include "Player.h"
#include "ScriptMgr.h"
#include <boost/asio.hpp>
#include <thread>
#include "Log.h"

using boost::asio::ip::tcp;

enum class ArchipelagoConfig
{
    ENABLED,
    DOCKER,
    NUM_CONFIGS,
};

enum class ConnectionStatus
{
    DISCONNECTED,
    CONNECTED,
    RECONNECTING
};

struct ArchipelagoPlayerEntry
{
    ObjectGuid guid = ObjectGuid::Empty;
    bool uk_unlock = false;
    bool nex_unlock = false;
    bool an_unlock = false;
    bool ak_unlock = false;
    bool dt_unlock = false;
    bool vh_unlock = false;
    bool gun_unlock = false;
    bool hos_unlock = false;
    bool cos_unlock = false;
    bool ocu_unlock = false;
    bool up_unlock = false;
    bool hol_unlock = false;
    bool fos_unlock = false;
    bool totc_unlock = false;
    bool pos_unlock = false;
    bool hor_unlock = false;
    bool has_won = false;
};

const uint32 DEATH_LINK_ID = 999;
const uint32 VICTORY_ID = 1000;
const std::vector<std::string> DEATH_LINK_MESSAGES = 
    {
        "DEATHLINK - Everybody point and laugh.",
        "DEATHLINK - Pehaps a git gud is in order?",
        "DEATHLINK - Have fun walking back."
        "DEATHLINK - Who is your teammate, star0chris?",
        "DEATHLINK - Maybe it's time for some Burger King?",
        "DEATHLINK - I hope you got life alert.",
        "DEATHLINK - Alright, thats enough, tell them to quit dying.",
        "DEATHLINK - Damn, he ain't gonna be in Rush Hour 3.",
        "DEATHLINK - Hope you weren't trying to win that fight or anything.",
        "DEATHLINK - What? Expecting something funny here? Too bad.",
        "DEATHLINK - Aw man, guess Arthas wins now.",
        "DEATHLINK - Fun Fact: You are now dead."
    };


class ArchipelagoConfigData : public ConfigValueCache<ArchipelagoConfig>
{
public:
    ArchipelagoConfigData() : ConfigValueCache(ArchipelagoConfig::NUM_CONFIGS) { };

    void BuildConfigCache() override
    {
        SetConfigValue<bool>(ArchipelagoConfig::ENABLED, "Archipelago.Enable", true);
        SetConfigValue<bool>(ArchipelagoConfig::DOCKER, "Archipelago.Docker", false);
    }
};

static ArchipelagoConfigData archipelagoConfigData;


class ArchipelagoCommClient
{
public:
    ArchipelagoCommClient(boost::asio::io_context& io_context) : socket_(io_context), resolver_(io_context), timer_(io_context)
    { instance = this; DoConnect(); }

    ~ArchipelagoCommClient() { Close(); instance=nullptr; }

private:
    inline static ArchipelagoCommClient* instance;
    tcp::socket socket_;
    tcp::resolver resolver_;
    boost::asio::steady_timer timer_;
    boost::asio::streambuf data;
    std::deque<uint32> out_;
    ConnectionStatus status_ = ConnectionStatus::DISCONNECTED;

public:
    static ArchipelagoCommClient* GetInstance() { return instance; }
    void Close() { socket_.close(); status_ = ConnectionStatus::DISCONNECTED; }
    void Send(uint32 ach_id);

private:
    void DoConnect();
    void WaitForMessage();
    void DoWrite();
    void CloseAndReconnect();
};


class ArchipelagoPlayerScript : PlayerScript
{
public:
    ArchipelagoPlayerScript() : PlayerScript("ArchipelagoPlayerScript",{
        PLAYERHOOK_ON_LOGIN,
        PLAYERHOOK_ON_PLAYER_JUST_DIED,
        PLAYERHOOK_ON_ACHI_COMPLETE,
        PLAYERHOOK_CAN_ENTER_MAP
    }) { instance = this; }

private:
    inline static ArchipelagoPlayerScript* instance;
    inline static const struct ArchipelagoPlayerEntry empty_player_entry;
    ArchipelagoPlayerEntry current_player;
    std::vector<ArchipelagoPlayerEntry> saved_players;
    bool killed_by_death_link;

public:
    static ArchipelagoPlayerScript* GetInstance() { return instance; }
    void OnPlayerLogin(Player* player) override;
    void OnPlayerAchievementComplete(Player* player, AchievementEntry const* achievement) override;
    void OnPlayerJustDied(Player* player) override;
    bool OnPlayerCanEnterMap(Player* player, MapEntry const* entry, InstanceTemplate const* /*instance*/, MapDifficulty const* /*mapDiff*/, bool /*loginCheck*/) override;
    bool SetCurrentPlayer(Player* player);
    ObjectGuid GetCurrentPlayerGuid() { return current_player.guid; }
    bool CurrentPlayerEmpty() { return current_player.guid.IsEmpty(); }
    void SaveCurrentPlayer();
    void UnlockMap(MapIDs map_id);
    void DeathlinkPlayer();
    void PlayerHasWon() { current_player.has_won = true; SaveCurrentPlayer();}
    void ResetSavedPlayers() { saved_players.clear(); }
    void AddSavedPlayer(ArchipelagoPlayerEntry player) { saved_players.push_back(player); }

private:
    bool CanEnterMap(uint32 map_id);
};


class ArchipelagoWorldScript : public WorldScript
{
public:
    ArchipelagoWorldScript() : WorldScript("ArchipelagoWorldScript", {
        WORLDHOOK_ON_BEFORE_CONFIG_LOAD,
        WORLDHOOK_ON_STARTUP,
        WORLDHOOK_ON_SHUTDOWN,
        WORLDHOOK_ON_UPDATE
    }) { instance = this; }

public:
    std::mutex w_mutex;
    std::queue<uint32> w_queue;

private:
    std::thread comm_thread;
    boost::asio::io_context io_context;
    boost::asio::executor_work_guard<boost::asio::io_context::executor_type> work_guard = boost::asio::make_work_guard(io_context);
    std::unique_ptr<ArchipelagoCommClient> client;
    uint32 timer = 0;
    inline static ArchipelagoWorldScript* instance;
    const std::map<uint32, MapIDs> item_to_instance =
    {
        {1, MAP_UTGARDE_KEEP},
        {2, MAP_THE_NEXUS},
        {3, MAP_AZJOL_NERUB},
        {4, MAP_AHN_KAHET_THE_OLD_KINGDOM},
        {5, MAP_DRAK_THARON_KEEP},
        {6, MAP_VIOLET_HOLD},
        {7, MAP_GUNDRAK},
        {8, MAP_HALLS_OF_STONE},
        {9, MAP_THE_CULLING_OF_STRATHOLME},
        {10, MAP_THE_OCULUS},
        {11, MAP_UTGARDE_PINNACLE},
        {12, MAP_HALLS_OF_LIGHTNING},
        {13, MAP_THE_FORGE_OF_SOULS},
        {14, MAP_TRIAL_OF_THE_CHAMPION},
        {15, MAP_PIT_OF_SARON},
        {16, MAP_HALLS_OF_REFLECTION}
    };

public:
    void OnBeforeConfigLoad(bool reload) override { archipelagoConfigData.Initialize(reload); }
    void OnStartup() override;
    void OnShutdown() override;
    void OnUpdate(uint32 diff) override;
    static ArchipelagoWorldScript* GetInstance() { return instance; }
    void RegenSavedPlayers();

private:
    void StartCommClient();
};


void ArchipelagoCommClient::Send(uint32 ach_id)
{
    //LOG_INFO("module", "Archi: Achievement id being sent: {}", ach_id);
    boost::asio::post(socket_.get_executor(),
    [this, ach_id]
    {
        bool writing = !out_.empty();
        out_.push_back(ach_id);
        if (!writing && status_ == ConnectionStatus::CONNECTED)
        {
            DoWrite();
        }
    });
}

void ArchipelagoCommClient::DoConnect()
{
    std::string host_name = "127.0.0.1";
    if (archipelagoConfigData.GetConfigValue<bool>(ArchipelagoConfig::DOCKER))
    {
        host_name = "host.docker.internal";
    }
    boost::asio::async_connect(socket_, resolver_.resolve(host_name, "9876"),
    [this](boost::system::error_code ec, tcp::endpoint)
    {
        if (!ec)
        {
            status_ = ConnectionStatus::CONNECTED;
            LOG_INFO("module", "Archi: Communication to AP client established.");
            WaitForMessage();
            if (!out_.empty())
            {
                DoWrite();
            }
        }
        else
        {
            status_ = ConnectionStatus::DISCONNECTED;
            CloseAndReconnect();
        }
    });
}

void ArchipelagoCommClient::WaitForMessage()
{
    boost::asio::async_read_until(socket_, data, "\n",
    [this](boost::system::error_code ec, std::size_t /*length*/)
    {
        if (!ec)
        {
            std::istream is(&data);
            std::string message;
            std::getline(is, message);
            uint32 item_id = std::stoul(message);
            std::unique_lock<std::mutex> lock(ArchipelagoWorldScript::GetInstance()->w_mutex);
            ArchipelagoWorldScript::GetInstance()->w_queue.push(item_id);

            WaitForMessage();
        }
        else
        {
            LOG_ERROR("module", "Archi: Read error: {} \nRetrying Connection...", ec.what());
            CloseAndReconnect();
        }
    });
}

void ArchipelagoCommClient::DoWrite()
{
    std::shared_ptr<std::string> message = std::make_shared<std::string>(std::to_string(out_.front()) + "\n");
    boost::asio::async_write(socket_, boost::asio::buffer(*message),
    [this, message](boost::system::error_code ec, std::size_t /*length*/)
    {
        if (!ec)
        {
            out_.pop_front();
            if (!out_.empty()) DoWrite();
        }
        else
        {
            LOG_ERROR("module", "Archi: Write failed: {} \nRetrying Connection...", ec.message());
            CloseAndReconnect();
        }
    });
}

void ArchipelagoCommClient::CloseAndReconnect()
{
    if (status_ == ConnectionStatus::RECONNECTING) return;

    status_ = ConnectionStatus::RECONNECTING;

    socket_.close();

    timer_.expires_after(std::chrono::seconds(5));
    timer_.async_wait([this](boost::system::error_code ec)
        {
            if (ec)
            {
                status_ = ConnectionStatus::DISCONNECTED;
                LOG_ERROR("module", "Archi reconnect error, module giving up until server restart: {}", ec.what());
                return;
            }
            else
            {
                DoConnect();
            }
        });
}


void ArchipelagoPlayerScript::OnPlayerLogin(Player* player)
{
    if (archipelagoConfigData.GetConfigValue<bool>(ArchipelagoConfig::ENABLED))
    {
        ChatHandler(player->GetSession()).PSendSysMessage("Archipelago module enabled. To start playing, use command `.archi start`.");
    }
    else
    {
        ChatHandler(player->GetSession()).PSendSysMessage("Archipelago module disabled by config.");
    }
}

void ArchipelagoPlayerScript::OnPlayerAchievementComplete(Player* player, AchievementEntry const* achievement)
{
    ObjectGuid player_guid = player->GetGUID();

    if (player_guid != current_player.guid) return;

    ArchipelagoCommClient::GetInstance()->Send(achievement->ID);
}

void ArchipelagoPlayerScript::OnPlayerJustDied(Player* player)
{
    ObjectGuid player_guid = player->GetGUID();

    if (player_guid != current_player.guid) return;

    if (killed_by_death_link)
    {
        killed_by_death_link = false;
        return;
    }

    ArchipelagoCommClient::GetInstance()->Send(DEATH_LINK_ID);
}

bool ArchipelagoPlayerScript::OnPlayerCanEnterMap(Player* player, MapEntry const* entry, InstanceTemplate const* /*instance*/, MapDifficulty const* /*mapDiff*/, bool /*loginCheck*/)
{
    ObjectGuid player_guid = player->GetGUID();

    if (player_guid != current_player.guid) return true;

    bool can_enter = CanEnterMap(entry->MapID);

    if (!can_enter)
    {
        ChatHandler(player->GetSession()).PSendSysMessage("You do not have this dungeon unlocked yet. Wait for it to arrive from the multiworld.");
    }

    return can_enter;
}

bool ArchipelagoPlayerScript::SetCurrentPlayer(Player* player)
{
    if (player == nullptr)
    {
        ResetSavedPlayers();
        ArchipelagoWorldScript::GetInstance()->RegenSavedPlayers();
        current_player = empty_player_entry;
        return true;
    }

    ObjectGuid new_player_guid = player->GetGUID();
    for (auto& i : saved_players)
    {
        if (i.guid == new_player_guid)
        {
            if (i.has_won)
            {
                ChatHandler(player->GetSession()).PSendSysMessage(std::format("This character has already won AP. To use again, delete its entry from the character DB `Archipelago Players` table. GUID: {}", i.guid.GetCounter()));
                return false;
            }
            
            current_player = i;
            ChatHandler(player->GetSession()).PSendSysMessage("This character has saved data, resuming.");
            return true;
        }
    }
    current_player.guid = player->GetGUID();
    return true;
}

void ArchipelagoPlayerScript::SaveCurrentPlayer()
{
    //this is HORRIBLE please help idk what im doing
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();

    const std::string query = std::format("INSERT INTO Archipelago_Players (guid, uk_unlock, nex_unlock, an_unlock, ak_unlock, dt_unlock, vh_unlock, gun_unlock, hos_unlock, cos_unlock, "
        "ocu_unlock, up_unlock, hol_unlock, fos_unlock, totc_unlock, pos_unlock, hor_unlock, has_won) VALUES ({0}, {1}, {2}, {3}, {4}, {5}, {6}, {7}, {8}, {9}, {10}, {11}, {12}, {13}, {14}, {15}, {16}, {17}) "
        "ON DUPLICATE KEY UPDATE uk_unlock={1}, nex_unlock={2}, an_unlock={3}, ak_unlock={4}, dt_unlock={5}, vh_unlock={6}, gun_unlock={7}, hos_unlock={8}, cos_unlock={9}, ocu_unlock={10}, "
        "up_unlock={11}, hol_unlock={12}, fos_unlock={13}, totc_unlock={14}, pos_unlock={15}, hor_unlock={16}, has_won={17}", current_player.guid.GetCounter(), current_player.uk_unlock, current_player.nex_unlock, 
        current_player.an_unlock, current_player.ak_unlock, current_player.dt_unlock, current_player.vh_unlock, current_player.gun_unlock, current_player.hos_unlock, current_player.cos_unlock, 
        current_player.ocu_unlock, current_player.up_unlock, current_player.hol_unlock, current_player.fos_unlock, current_player.totc_unlock, current_player.pos_unlock, current_player.hor_unlock, current_player.has_won);

    CharacterDatabase.ExecuteOrAppend(trans, query);
    CharacterDatabase.CommitTransaction(trans);
}

void ArchipelagoPlayerScript::UnlockMap(MapIDs map_id)
{
    switch (map_id)
    {
    case MAP_UTGARDE_KEEP:
        current_player.uk_unlock = true;
        break;
    case MAP_THE_NEXUS:
        current_player.nex_unlock = true;
        break;
    case MAP_AZJOL_NERUB:
        current_player.an_unlock = true;
        break;
    case MAP_AHN_KAHET_THE_OLD_KINGDOM:
        current_player.ak_unlock = true;
        break;
    case MAP_DRAK_THARON_KEEP:
        current_player.dt_unlock = true;
        break;
    case MAP_VIOLET_HOLD:
        current_player.vh_unlock = true;
        break;
    case MAP_GUNDRAK:
        current_player.gun_unlock = true;
        break;
    case MAP_HALLS_OF_STONE:
        current_player.hos_unlock = true;
        break;
    case MAP_THE_CULLING_OF_STRATHOLME:
        current_player.cos_unlock = true;
        break;
    case MAP_THE_OCULUS:
        current_player.ocu_unlock = true;
        break;
    case MAP_UTGARDE_PINNACLE:
        current_player.up_unlock = true;
        break;
    case MAP_HALLS_OF_LIGHTNING:
        current_player.hol_unlock = true;
        break;
    case MAP_THE_FORGE_OF_SOULS:
        current_player.fos_unlock = true;
        break;
    case MAP_TRIAL_OF_THE_CHAMPION:
        current_player.totc_unlock = true;
        break;
    case MAP_PIT_OF_SARON:
        current_player.pos_unlock = true;
        break;
    case MAP_HALLS_OF_REFLECTION:
        current_player.hor_unlock = true;
        break;
    
    default:
        break;
    }
}

void ArchipelagoPlayerScript::DeathlinkPlayer()
{
    if (current_player.guid.IsEmpty()) return;

    Player* player = ObjectAccessor::FindConnectedPlayer(current_player.guid);

    if (!player || player->isDead()) return;

    killed_by_death_link = true;
    player->KillSelf(false);
    int rand_index = std::rand() % DEATH_LINK_MESSAGES.size();
    std::string message = DEATH_LINK_MESSAGES.at(rand_index);
    ChatHandler(player->GetSession()).PSendSysMessage(message);

    Group* player_group = player->GetGroup();

    if(!player_group) return;

    if (player_group->IsCreated())
    {
        for (Group::MemberSlot slot : player_group->GetMemberSlots())
        {
            Player* group_mem = ObjectAccessor::FindConnectedPlayer(slot.guid);

            if (!group_mem || group_mem->isDead()) continue;

            group_mem->KillSelf();
        }
    }
}

bool ArchipelagoPlayerScript::CanEnterMap(uint32 map_id)
{
    switch (map_id)
    {
    case MAP_UTGARDE_KEEP:
        if (current_player.uk_unlock)
        {
            return true;
        }
        break;
    case MAP_THE_NEXUS:
        if (current_player.nex_unlock)
        {
            return true;
        }
        break;
    case MAP_AZJOL_NERUB:
        if (current_player.an_unlock)
        {
            return true;
        }
        break;
    case MAP_AHN_KAHET_THE_OLD_KINGDOM:
        if (current_player.ak_unlock)
        {
            return true;
        }
        break;
    case MAP_DRAK_THARON_KEEP:
        if (current_player.dt_unlock)
        {
            return true;
        }
        break;
    case MAP_VIOLET_HOLD:
        if (current_player.vh_unlock)
        {
            return true;
        }
        break;
    case MAP_GUNDRAK:
        if (current_player.gun_unlock)
        {
            return true;
        }
        break;
    case MAP_HALLS_OF_STONE:
        if (current_player.hos_unlock)
        {
            return true;
        }
        break;
    case MAP_THE_CULLING_OF_STRATHOLME:
        if (current_player.cos_unlock)
        {
            return true;
        }
        break;
    case MAP_THE_OCULUS:
        if (current_player.ocu_unlock)
        {
            return true;
        }
        break;
    case MAP_UTGARDE_PINNACLE:
        if (current_player.up_unlock)
        {
            return true;
        }
        break;
    case MAP_HALLS_OF_LIGHTNING:
        if (current_player.hol_unlock)
        {
            return true;
        }
        break;
    case MAP_THE_FORGE_OF_SOULS:
        if (current_player.fos_unlock)
        {
            return true;
        }
        break;
    case MAP_TRIAL_OF_THE_CHAMPION:
        if (current_player.totc_unlock)
        {
            return true;
        }
        break;
    case MAP_PIT_OF_SARON:
        if (current_player.pos_unlock)
        {
            return true;
        }
        break;
    case MAP_HALLS_OF_REFLECTION:
        if (current_player.hor_unlock)
        {
            return true;
        }
        break;
    default:
        return true;
    }

    return false;
}


void ArchipelagoWorldScript::OnStartup()
{
    if (!archipelagoConfigData.GetConfigValue<bool>(ArchipelagoConfig::ENABLED)) return;

    comm_thread = std::thread(&ArchipelagoWorldScript::StartCommClient, this);

    RegenSavedPlayers();
}

void ArchipelagoWorldScript::RegenSavedPlayers()
{
    ArchipelagoPlayerScript::GetInstance()->ResetSavedPlayers();
    QueryResult results = CharacterDatabase.Query("SELECT * FROM `Archipelago_Players`;");
    if (!results)
    {
        LOG_ERROR("module", "Archi DB table either not found or empty.");
        return;
    }
    do
    {
        Field* field = results->Fetch();
        ArchipelagoPlayerEntry new_player;

        new_player.guid = ObjectGuid::Create<HighGuid::Player>(field[0].Get<uint32>());
        new_player.uk_unlock = field[1].Get<bool>();
        new_player.nex_unlock = field[2].Get<bool>();
        new_player.an_unlock = field[3].Get<bool>();
        new_player.ak_unlock = field[4].Get<bool>();
        new_player.dt_unlock = field[5].Get<bool>();
        new_player.vh_unlock = field[6].Get<bool>();
        new_player.gun_unlock = field[7].Get<bool>();
        new_player.hos_unlock = field[8].Get<bool>();
        new_player.cos_unlock = field[9].Get<bool>();
        new_player.ocu_unlock = field[10].Get<bool>();
        new_player.up_unlock = field[11].Get<bool>();
        new_player.hol_unlock = field[12].Get<bool>();
        new_player.fos_unlock = field[13].Get<bool>();
        new_player.totc_unlock = field[14].Get<bool>();
        new_player.pos_unlock = field[15].Get<bool>();
        new_player.hor_unlock = field[16].Get<bool>();
        new_player.has_won = field[17].Get<bool>();

        ArchipelagoPlayerScript::GetInstance()->AddSavedPlayer(new_player);

    } while (results->NextRow());
        
}

void ArchipelagoWorldScript::OnShutdown()
{
    if (client)
    {
        boost::asio::post(io_context, [c=client.get()] { c->Close(); });
    }
    work_guard.reset();
    io_context.stop();
    if (comm_thread.joinable()) comm_thread.join();
    client.reset();
}

void ArchipelagoWorldScript::OnUpdate(uint32 diff)
{
    timer += diff;
    if (timer < 2000) return;
    timer = 0;

    if (ArchipelagoPlayerScript::GetInstance()->CurrentPlayerEmpty()) return;
    

    std::unique_lock<std::mutex> lock(w_mutex);
    if (w_queue.empty()) return;

    uint32 item_id = w_queue.front();
    w_queue.pop();

    if (item_id == DEATH_LINK_ID)
    {
        ArchipelagoPlayerScript::GetInstance()->DeathlinkPlayer();
        return;
    }
    
    if (item_id == VICTORY_ID)
    {
        ArchipelagoPlayerScript::GetInstance()->PlayerHasWon();
        return;
    }

    ArchipelagoPlayerScript::GetInstance()->UnlockMap(item_to_instance.at(item_id));

    ArchipelagoPlayerScript::GetInstance()->SaveCurrentPlayer();
}

void ArchipelagoWorldScript::StartCommClient()
{
    client = std::make_unique<ArchipelagoCommClient>(io_context);
    io_context.run();
}


class ArchipelagoCommandScript : public CommandScript
{
public:
    ArchipelagoCommandScript() : CommandScript("ArchipelagoCommandScript") { }

    Acore::ChatCommands::ChatCommandTable GetCommands() const override
    {
        static Acore::ChatCommands::ChatCommandTable ArchipelagoCommandTable =
        {
            {"", HandleArchipelagoCommand, SEC_PLAYER, Acore::ChatCommands::Console::No},
            {"start", HandleStartCommand, SEC_PLAYER, Acore::ChatCommands::Console::No},
            {"stop", HandleStopCommand, SEC_PLAYER, Acore::ChatCommands::Console::No}
        };

        static Acore::ChatCommands::ChatCommandTable CommandTable = 
        {
            {"archipelago", ArchipelagoCommandTable},
            {"archi", ArchipelagoCommandTable}
        };

        return CommandTable;
    }

    static bool HandleArchipelagoCommand(ChatHandler* handler, char const* args)
    {
        if (!archipelagoConfigData.GetConfigValue<bool>(ArchipelagoConfig::ENABLED))
        {
            handler->PSendSysMessage("This module is currently disabled in your configs.");
            return true;
        }
        handler->PSendSysMessage("Usage:\n.archi start OR .archipelago start - registers yourself as the current archi player\n.archi stop OR .archipelago stop - remove yourself as the current archi player");
        return true;
    }

    static bool HandleStopCommand(ChatHandler* handler, char const* args)
    {
        if (!archipelagoConfigData.GetConfigValue<bool>(ArchipelagoConfig::ENABLED))
        {
            handler->PSendSysMessage("This module is currently disabled in your configs.");
            return true;
        }

        ObjectGuid player_guid = handler->GetPlayer()->GetGUID();
        if (player_guid == ArchipelagoPlayerScript::GetInstance()->GetCurrentPlayerGuid())
        {
            ArchipelagoPlayerScript::GetInstance()->SetCurrentPlayer(nullptr);
            handler->PSendSysMessage("You are no longer the current Archipelago player.");
            return true;
        }

        handler->PSendSysMessage("You are not the current Archipelago player so you cannot use this command.");
        return true;
    }

    static bool HandleStartCommand(ChatHandler* handler, char const* args)
    {
        if (!archipelagoConfigData.GetConfigValue<bool>(ArchipelagoConfig::ENABLED))
        {
            handler->PSendSysMessage("This module is currently disabled in your configs.");
            return true;
        }

        Player* player = handler->GetSession()->GetPlayer();

        if (ArchipelagoPlayerScript::GetInstance()->CurrentPlayerEmpty())
        {
            if(ArchipelagoPlayerScript::GetInstance()->SetCurrentPlayer(player))
            {
                handler->PSendSysMessage("You are now ready to play Archipelago!");
                return true;
            }
        }

        handler->PSendSysMessage("There is already a player set for Archipelago.");
        return true;
    }
};


void AddArchipelagoScripts()
{
    new ArchipelagoPlayerScript();
    new ArchipelagoWorldScript();
    new ArchipelagoCommandScript();
}