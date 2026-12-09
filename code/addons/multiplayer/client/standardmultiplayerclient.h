#pragma once
//------------------------------------------------------------------------------
/**
    @class  Multiplayer::StandardMultiplayerClient

    @copyright
    (C) 2025 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "multiplayer/client/basemultiplayerclient.h"
#include "game/entity.h"


namespace Multiplayer
{

class StandardMultiplayerClient : public BaseMultiplayerClient
{
public:
    StandardMultiplayerClient() {};
    ~StandardMultiplayerClient() {};
    bool Open() override;
    void Close() override;

    void OnIsConnecting() override;
    void OnConnected() override;
    void OnDisconnected() override;
    void OnMessageReceived(SteamNetworkingMessage_t* msg) override;

    /// called for a message of the application's own protocol (MsgUser)
    virtual void OnUserMessage(const void* data, size_t size);
    /// let the position sync move an entity the application made for a network id
    void RegisterEntity(uint networkId, Game::Entity entity);
    /// forget an entity, it is gone
    void UnregisterEntity(uint networkId);
    /// forget all entities
    void ClearEntities();

protected:
    Util::HashTable<uint, Game::Entity> networkEntities;
};
    
} // namespace Multiplayer