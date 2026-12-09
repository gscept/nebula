//------------------------------------------------------------------------------
//  netapi.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "netapi.h"
#include "multiplayer/multiplayerfeatureunit.h"
#include "multiplayer/server/standardmultiplayerserver.h"
#include "multiplayer/server/clientconnection.h"
#include "multiplayer/client/standardmultiplayerclient.h"
#include "multiplayer/components/multiplayer.h"
#include "basegamefeature/managers/timemanager.h"
#include "basegamefeature/components/basegamefeature.h"
#include "game/api.h"
#include "game/world.h"
#include "nflatbuffer/nebula_flat.h"
#include "nflatbuffer/flatbufferinterface.h"
#include "flat/addons/multiplayer/standardprotocol.h"
#include "steam/steamnetworkingtypes.h"

namespace
{

namespace StandardProtocol = Multiplayer::StandardProtocol;

struct Message
{
    uint32_t connection;
    Util::Blob data;
};

struct Event
{
    int type;
    uint32_t connection;
};

Util::Array<Message> messages;
IndexT nextMessage = 0;
Util::Array<Event> events;
IndexT nextEvent = 0;

//------------------------------------------------------------------------------
/**
*/
void
QueueUserMessage(uint32_t connection, const void* data, size_t size)
{
    StandardProtocol::Message const* message = StandardProtocol::GetMessage(data);
    if (message->data_type() != StandardProtocol::MessageData_User)
    {
        return;
    }
    StandardProtocol::MsgUser const* user = message->data_as_User();
    if (user->data() == nullptr || user->data()->size() == 0)
    {
        return;
    }
    messages.Append({ connection, Util::Blob(user->data()->data(), user->data()->size()) });
}

//------------------------------------------------------------------------------
/**
    A host for scripts: queues the clients' MsgUser bytes and connection changes
*/
class ScriptServer : public Multiplayer::StandardMultiplayerServer
{
public:
    void
    OnClientConnected(Multiplayer::ClientConnection* connection) override
    {
        // not the standard server's: the scripts create the clients' entities with their own messages
        events.Append({ 1, connection->GetConnectionId() });
    }
    void
    OnClientDisconnected(Multiplayer::ClientConnection* connection) override
    {
        events.Append({ 2, connection->GetConnectionId() });
    }
    void
    OnMessageReceived(Multiplayer::ClientConnection* connection, Timing::Time recvTime, byte* data, size_t size) override
    {
        QueueUserMessage(connection->GetConnectionId(), data, size);
    }
};

//------------------------------------------------------------------------------
/**
    A client for scripts: queues the host's MsgUser bytes and connection changes
*/
class ScriptClient : public Multiplayer::StandardMultiplayerClient
{
public:
    void
    OnConnected() override
    {
        events.Append({ 1, 0 });
    }
    void
    OnDisconnected() override
    {
        // only a connection that was made ends, a failed attempt just tries again
        if (this->connectionStatus == Multiplayer::ConnectionStatus::Connected)
        {
            events.Append({ 2, 0 });
        }
    }
    void
    OnUserMessage(const void* data, size_t size) override
    {
        messages.Append({ 0, Util::Blob(data, size) });
    }
    using StandardMultiplayerClient::RegisterEntity;
    using StandardMultiplayerClient::UnregisterEntity;
    using StandardMultiplayerClient::ClearEntities;
};

ScriptServer* server = nullptr;
ScriptClient* client = nullptr;
flatbuffers::FlatBufferBuilder builder(1024);
float tickRate = 8.0f;

//------------------------------------------------------------------------------
/**
*/
void
ClearQueues()
{
    messages.Clear();
    nextMessage = 0;
    events.Clear();
    nextEvent = 0;
}

//------------------------------------------------------------------------------
/**
*/
uint8_t*
Wrap(const uint8_t* data, int size, int& outSize)
{
    builder.Clear();
    auto bytes = builder.CreateVector(data, size);
    auto user = StandardProtocol::CreateMsgUser(builder, bytes);
    auto message = StandardProtocol::CreateMessage(builder, StandardProtocol::MessageData_User, user.Union());
    builder.Finish(message);
    outSize = builder.GetSize();
    return builder.GetBufferPointer();
}

} // namespace

//------------------------------------------------------------------------------
/**
*/
bool
Net_Host(uint16_t port)
{
    Net_Leave();
    server = new ScriptServer();
    server->SetPort(port);
    server->SetTickInterval(1.0 / tickRate);
    if (!Multiplayer::MultiplayerFeatureUnit::Instance()->StartServer(server))
    {
        delete server;
        server = nullptr;
        return false;
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
bool
Net_Join(const char* address, uint16_t port)
{
    Net_Leave();
    client = new ScriptClient();
    if (!client->SetHostAddress(address, port))
    {
        delete client;
        client = nullptr;
        return false;
    }
    if (!Multiplayer::MultiplayerFeatureUnit::Instance()->StartClient(client))
    {
        delete client;
        client = nullptr;
        return false;
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
Net_Leave()
{
    Multiplayer::MultiplayerFeatureUnit* unit = Multiplayer::MultiplayerFeatureUnit::Instance();
    if (server != nullptr)
    {
        unit->StopServer();
        delete server;
        server = nullptr;
    }
    if (client != nullptr)
    {
        unit->StopClient();
        delete client;
        client = nullptr;
    }
    ClearQueues();
}

//------------------------------------------------------------------------------
/**
*/
int
Net_State()
{
    if (server != nullptr)
    {
        return 1;
    }
    if (client != nullptr)
    {
        return client->GetConnectionStatus() == Multiplayer::ConnectionStatus::Connected ? 3 : 2;
    }
    return 0;
}

//------------------------------------------------------------------------------
/**
*/
int
Net_ClientCount()
{
    return server != nullptr ? server->GetNumClients() : 0;
}

//------------------------------------------------------------------------------
/**
*/
double
Net_Ping()
{
    return client != nullptr ? client->GetCurrentPing() : 0.0;
}

//------------------------------------------------------------------------------
/**
*/
void
Net_Send(uint32_t connection, const uint8_t* data, int size, bool reliable)
{
    int wrappedSize = 0;
    if (server != nullptr)
    {
        uint8_t* wrapped = Wrap(data, size, wrappedSize);
        if (connection == 0)
        {
            if (server->GetNumClients() > 0)
            {
                server->Broadcast(wrapped, wrappedSize, reliable);
            }
        }
        else
        {
            server->SendTo(connection, wrapped, wrappedSize, reliable);
        }
    }
    else if (client != nullptr && client->GetConnectionStatus() == Multiplayer::ConnectionStatus::Connected)
    {
        uint8_t* wrapped = Wrap(data, size, wrappedSize);
        client->Send(wrapped, wrappedSize, reliable);
    }
}

//------------------------------------------------------------------------------
/**
*/
int
Net_Receive(uint8_t* buffer, int capacity, uint32_t* connection)
{
    if (nextMessage >= messages.Size())
    {
        if (!messages.IsEmpty())
        {
            messages.Clear();
            nextMessage = 0;
        }
        return 0;
    }
    Message const& message = messages[nextMessage];
    int size = (int)message.data.Size();
    if (size > capacity)
    {
        return -size;
    }
    Memory::Copy(message.data.GetPtr(), buffer, size);
    *connection = message.connection;
    nextMessage++;
    return size;
}

//------------------------------------------------------------------------------
/**
*/
int
Net_PollEvent(uint32_t* connection)
{
    if (nextEvent >= events.Size())
    {
        if (!events.IsEmpty())
        {
            events.Clear();
            nextEvent = 0;
        }
        return 0;
    }
    Event const& event = events[nextEvent++];
    *connection = event.connection;
    return event.type;
}

//------------------------------------------------------------------------------
/**
*/
void
Net_SetEntity(uint64_t id, uint32_t networkId)
{
    Game::World* world = Game::GetWorld(WORLD_DEFAULT);
    Game::Entity entity = Game::Entity::FromId(id);
    if (!world->IsValid(entity))
    {
        return;
    }
    Multiplayer::NetworkId netId;
    netId.identifier = networkId;
    world->AddComponent<Multiplayer::NetworkId>(entity, netId);
    // the component's fields have no defaults
    Multiplayer::NetworkTransform transform;
    transform.tickNumber = 0;
    // the client's interpolation starts where the entity was made
    Game::TimeSource const* const timeSource = Game::Time::GetTimeSource(TIMESOURCE_GAMEPLAY);
    Math::vec3 pos = world->GetComponent<Game::Position>(entity);
    transform.positionExtrapolator.Reset(timeSource->time, timeSource->time, pos);
    transform.positionExtrapolator.lastPacketPos = pos;
    world->AddComponent<Multiplayer::NetworkTransform>(entity, transform);
    if (client != nullptr)
    {
        client->RegisterEntity(networkId, entity);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
Net_ForgetEntity(uint32_t networkId)
{
    if (client != nullptr)
    {
        client->UnregisterEntity(networkId);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
Net_SetTickRate(float hz)
{
    tickRate = Math::max(1.0f, hz);
    if (server != nullptr)
    {
        server->SetTickInterval(1.0 / tickRate);
    }
}
