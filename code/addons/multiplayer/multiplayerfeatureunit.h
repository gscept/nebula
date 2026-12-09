#pragma once
//------------------------------------------------------------------------------
/**
    @class Multiplayer::MultiplayerFeatureUnit

    @copyright
    (C) 2025 Individual contributors, see AUTHORS file
*/
#include "game/featureunit.h"
#include "server/basemultiplayerserver.h"
#include "client/basemultiplayerclient.h"

//------------------------------------------------------------------------------
namespace Multiplayer
{

const double NEBULA_DEFAULT_TICK_RATE = 1.0/8.0;

class MultiplayerFeatureUnit : public Game::FeatureUnit
{
    __DeclareClass(MultiplayerFeatureUnit)
    __DeclareSingleton(MultiplayerFeatureUnit)

public:

    /// constructor
    MultiplayerFeatureUnit();
    /// destructor
    ~MultiplayerFeatureUnit();
    
    void OnAttach() override;
    void OnActivate() override;
    void OnDeactivate() override;
    void OnBeginFrame() override;
    void OnFrame() override;
    void OnEndFrame() override;
    
    virtual void OnRenderDebug();

    /// draw imgui network debug information for the active multiplayer feature
    static void DrawNetworkDebugInfo();
    
    /// returns true if this instance is the server.
    bool IsServer() const;
    /// Set the server that should be used (if any). You must set this before activating the feature unit.
    void SetServer(BaseMultiplayerServer* server);
    /// Set the client that should be used (if any). You must set this before activating the feature unit.
    void SetClient(BaseMultiplayerClient* client);

    /// start serving while the feature is active, the unit doesn't own the server; false if it can't listen
    bool StartServer(BaseMultiplayerServer* server);
    /// close the server started with StartServer
    void StopServer();
    /// start connecting while the feature is active, the unit doesn't own the client
    bool StartClient(BaseMultiplayerClient* client);
    /// close the client started with StartClient
    void StopClient();
    /// the server, if any
    BaseMultiplayerServer* GetServer() const;
    /// the client, if any
    BaseMultiplayerClient* GetClient() const;

private:
    BaseMultiplayerServer* server = nullptr;
    BaseMultiplayerClient* client = nullptr;
    bool active = false;
};

//--------------------------------------------------------------------------
/**
*/
inline BaseMultiplayerServer*
MultiplayerFeatureUnit::GetServer() const
{
    return this->server;
}

//--------------------------------------------------------------------------
/**
*/
inline BaseMultiplayerClient*
MultiplayerFeatureUnit::GetClient() const
{
    return this->client;
}

//--------------------------------------------------------------------------
/**
*/
inline bool
MultiplayerFeatureUnit::IsServer() const
{
    return this->server != nullptr;
}

//--------------------------------------------------------------------------
/**
*/
inline void
MultiplayerFeatureUnit::SetServer(BaseMultiplayerServer* server)
{
    this->server = server;
}

//--------------------------------------------------------------------------
/**
*/
inline void
MultiplayerFeatureUnit::SetClient(BaseMultiplayerClient* client)
{
    this->client = client;
}

} // namespace Multiplayer
//------------------------------------------------------------------------------
