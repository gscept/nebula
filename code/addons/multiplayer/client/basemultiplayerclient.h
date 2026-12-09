#pragma once
//------------------------------------------------------------------------------
/**
    @class Multiplayer::BaseMultiplayerClient

    @copyright
    (C) 2025 Individual contributors, see AUTHORS file
*/
#include "GameNetworkingSockets/steam/steamnetworkingtypes.h"
#include "timing/timer.h"

class ISteamNetworkingSockets;

//------------------------------------------------------------------------------
namespace Multiplayer
{

enum class ConnectionStatus
{
    Disconnected = 0,
    TryingToConnect = 1,
    Connected = 2
};

class BaseMultiplayerClient
{
public:
    /// constructor
    BaseMultiplayerClient();
    /// destructor
    virtual ~BaseMultiplayerClient();
    /// open the client
    virtual bool Open();
    /// close the client
    virtual void Close();
    /// return true if client is open
    bool IsOpen() const;
    ///
    /// send a message to the host, unreliable unless asked
    void Send(void* buf, int size, bool reliable = false);
    /// set the host's IPv4 address ("192.168.1.2") and port, before connecting; false if it doesn't parse
    bool SetHostAddress(const char* address, uint16_t port);

    bool TryConnect();

    void SetHostIp(uint32_t ip);

    virtual void OnIsConnecting();
    virtual void OnConnected();
    virtual void OnDisconnected();
    virtual void OnMessageReceived(SteamNetworkingMessage_t* msg);

    /// Gets the estimated current packet roundtrip time (client->server->client).
    Timing::Time GetCurrentPing() const;

    /// draw imgui network debug information
    void DrawNetworkDebugInfo();

    ConnectionStatus GetConnectionStatus() const;

    void SyncAll();

    void OnNetConnectionStatusChanged(SteamNetConnectionStatusChangedCallback_t* info);
    
    constexpr static SizeT MaxMessagesPerFrame = 1024;

protected:
    void PollIncomingMessages();
    void PollConnectionChanges();
    void PushPendingMessages();

    uint32_t hostIp;
    uint16_t hostPort = 61111;

    double ping;

    bool isOpen;
    
    Timing::Timer timeoutTimer;

    ConnectionStatus connectionStatus = ConnectionStatus::Disconnected;
    HSteamNetConnection connectionId = k_HSteamNetConnection_Invalid;
	ISteamNetworkingSockets* netInterface;
};

//------------------------------------------------------------------------------
/**
*/
inline bool
BaseMultiplayerClient::IsOpen() const
{
    return this->isOpen;
}

//--------------------------------------------------------------------------
/**
*/
inline Timing::Time
BaseMultiplayerClient::GetCurrentPing() const
{
    return this->ping;
}

//--------------------------------------------------------------------------
/**
*/
inline void
BaseMultiplayerClient::SetHostIp(uint32_t ip)
{
    this->hostIp = ip;
}

} // namespace Multiplayer
//------------------------------------------------------------------------------
