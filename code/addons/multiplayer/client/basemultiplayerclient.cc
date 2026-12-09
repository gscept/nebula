//------------------------------------------------------------------------------
//  basemultiplayerclient.cc
//  (C) 2025 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "basemultiplayerclient.h"
#include "basegamefeature/managers/timemanager.h"
#include "components/multiplayer.h"
#include "core/debug.h"
#include "GameNetworkingSockets/steam/steamnetworkingsockets.h"
#include "GameNetworkingSockets/steam/isteamnetworkingutils.h"
#include "game/api.h"
#include "game/world.h"
#include "imgui.h"
#include "multiplayer/client/clientprocessors.h"
#include "nflatbuffer/nebula_flat.h"
#include "nflatbuffer/flatbufferinterface.h"
#include "flat/addons/multiplayer/standardprotocol.h"
#include "multiplayer/multiplayerfeatureunit.h"
#include "net/socket/ipaddress.h"
#include "steam/steamnetworkingtypes.h"
#include "components/multiplayer.h"

namespace Multiplayer
{

using namespace Util;

//--------------------------------------------------------------------------
/**
*/
// HACK: should probably be a singleton
static BaseMultiplayerClient* callbackInstance = nullptr;
static void
SteamNetConnectionStatusChangedCallback(SteamNetConnectionStatusChangedCallback_t* info)
{
    callbackInstance->OnNetConnectionStatusChanged(info);
}

//------------------------------------------------------------------------------
/**
*/
BaseMultiplayerClient::BaseMultiplayerClient()
    : hostIp(N_IP_ADDR(127, 0, 0, 1)),
    isOpen(false)
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
BaseMultiplayerClient::~BaseMultiplayerClient()
{
    n_assert(!this->IsOpen());
}

//------------------------------------------------------------------------------
/**
*/
bool
BaseMultiplayerClient::Open()
{
    n_assert(!this->isOpen);
    this->netInterface = SteamNetworkingSockets();
    if (this->netInterface == nullptr)
    {
        n_error("Failed to initialize SteamNetworkingSockets!\n");
        return false;
    }
    this->isOpen = true;

    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::Close()
{
    n_assert(this->isOpen);

    const char* reason = nullptr;
#if NEBULA_DEBUG
    reason = "Client closed the connection willingly.";
#endif

    n_printf("Closing!\n");
    if (this->connectionId != k_HSteamNetConnection_Invalid)
    {
        this->netInterface->CloseConnection(this->connectionId, 0, reason, true);
    }
    this->connectionId = k_HSteamNetConnection_Invalid;
    this->connectionStatus = ConnectionStatus::Disconnected;
    this->isOpen = false;
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::Send(void* buf, int size, bool reliable)
{
    ISteamNetworkingMessage** netMsgs = new ISteamNetworkingMessage*[1];
    netMsgs[0] = SteamNetworkingUtils()->AllocateMessage(size);
        
    // TODO: Can we construct this inplace in the steamnetworkingmessage?
    Memory::Copy(buf, netMsgs[0]->m_pData, size);

    netMsgs[0]->m_conn = this->connectionId;
    netMsgs[0]->m_nFlags = reliable ? k_nSteamNetworkingSend_Reliable : k_nSteamNetworkingSend_Unreliable;
    
    int64* outMessageNumberOrResult = nullptr;
    this->netInterface->SendMessages(1, netMsgs, outMessageNumberOrResult);
    delete[] netMsgs;
}

//--------------------------------------------------------------------------
/**
*/
bool
BaseMultiplayerClient::SetHostAddress(const char* address, uint16_t port)
{
    SteamNetworkingIPAddr addr;
    addr.Clear();
    if (!addr.ParseString(address) || !addr.IsIPv4())
    {
        return false;
    }
    this->hostIp = addr.GetIPv4();
    this->hostPort = port;
    return true;
}

//--------------------------------------------------------------------------
/**
*/
bool
BaseMultiplayerClient::TryConnect()
{
    if (this->connectionStatus != ConnectionStatus::Disconnected)
    {
        // Already trying to connect, or already connected.
        return true;
    }

    const double TIMEOUT_INTERVAL = 1.0;
    if (this->timeoutTimer.Running() && this->timeoutTimer.GetTime() < TIMEOUT_INTERVAL)
    {
        return false;
    }
    
    SteamNetworkingIPAddr serverAddr;
    serverAddr.Clear();
    // TODO: Implement support for casting ip to uint32_t address and uint16_t port
    //Net::IpAddress ipAddress = Net::IpAddress();
    serverAddr.SetIPv4(this->hostIp, this->hostPort);

    // Start connecting
    char address[SteamNetworkingIPAddr::k_cchMaxString];
    serverAddr.ToString(address, sizeof(address), true);
    n_printf("Trying to connect to server at %s...\n", address);
    
    SteamNetworkingConfigValue_t opt;
    opt.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, (void*)SteamNetConnectionStatusChangedCallback);

    this->connectionId = this->netInterface->ConnectByIPAddress(serverAddr, 1, &opt);
    
    if (this->connectionId == k_HSteamNetConnection_Invalid)
    {
        n_printf("Failed to connect by IP. (Invalid ip address or port?)\n");
        this->timeoutTimer.Reset();
        if (!this->timeoutTimer.Running())
        {
            this->timeoutTimer.Start();
        }
        return false;
    }

    this->connectionStatus = ConnectionStatus::TryingToConnect;
    return true;
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::OnIsConnecting()
{
    // Override in subclass
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::OnConnected()
{
    // Override in subclass
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::OnDisconnected()
{
    // Override in subclass
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::OnMessageReceived(SteamNetworkingMessage_t* msg)
{
    // Override in subclass
}

//--------------------------------------------------------------------------
/**
*/
ConnectionStatus
BaseMultiplayerClient::GetConnectionStatus() const
{
    return this->connectionStatus;
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::OnNetConnectionStatusChanged(SteamNetConnectionStatusChangedCallback_t* info)
{
    // What's the state of the connection?
    switch ( info->m_info.m_eState )
    {
        case k_ESteamNetworkingConnectionState_None:
            // NOTE: We will get callbacks here when we destroy connections. We can ignore these for now.
            break;

        case k_ESteamNetworkingConnectionState_ClosedByPeer:
        case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
        {
            // Print an appropriate message
            if ( info->m_eOldState == k_ESteamNetworkingConnectionState_Connecting )
            {
                // Note: we could distinguish between a timeout, a rejected connection,
                // or some other transport problem.
                n_printf("%s\n", info->m_info.m_szEndDebug);
            }
            else if (info->m_info.m_eState == k_ESteamNetworkingConnectionState_ProblemDetectedLocally)
            {
                n_printf("Lost connection with server (%s)\n", info->m_info.m_szEndDebug);
            }
            else
            {
                // NOTE: We could check the reason code for a normal disconnection
                n_printf("Disconnected by host (%s)", info->m_info.m_szEndDebug);
            }

            this->OnDisconnected();

            // Clean up the connection.  This is important!
            // The connection is "closed" in the network sense, but
            // it has not been destroyed.  We must close it on our end, too
            // to finish up.  The reason information do not matter in this case,
            // and we cannot linger because it's already closed on the other end,
            // so we just pass 0's.
            this->netInterface->CloseConnection(info->m_hConn, 0, nullptr, false);
            if (this->connectionId == info->m_hConn)
            {
                this->connectionId = k_HSteamNetConnection_Invalid;
                this->connectionStatus = ConnectionStatus::Disconnected;
                this->timeoutTimer.Reset();
                if (!this->timeoutTimer.Running())
                {
                    this->timeoutTimer.Start();
                }
            }
            break;
        }

        case k_ESteamNetworkingConnectionState_Connecting:
            // We will get this callback when we start connecting.
            this->connectionStatus = ConnectionStatus::TryingToConnect;
            this->connectionId = info->m_hConn;
            this->OnIsConnecting();
            break;

        case k_ESteamNetworkingConnectionState_Connected:
            this->connectionStatus = ConnectionStatus::Connected;
            this->OnConnected();
            n_printf("Connected to server successfully!\n");
            break;

        default:
            break;
    }
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::SyncAll()
{
    this->PollConnectionChanges();

    if (this->connectionStatus != ConnectionStatus::Connected)
        return;

    SteamNetConnectionRealTimeStatus_t status;
    EResult res = this->netInterface->GetConnectionRealTimeStatus(this->connectionId, &status, 0, nullptr);
    if (res == k_EResultNoConnection)
    {
        this->ping = 0.0;
    }
    else
    {
        this->ping = (double)status.m_nPing / 1000.0;
    }

    this->PollIncomingMessages();
    this->PushPendingMessages();
}

//------------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::DrawNetworkDebugInfo()
{
    ImGui::Text("Client");
    ImGui::Text("Status: %i", (int)this->connectionStatus);
    if (this->connectionStatus != ConnectionStatus::Connected || this->connectionId == k_HSteamNetConnection_Invalid)
        return;

    SteamNetConnectionRealTimeStatus_t status;
    EResult res = this->netInterface->GetConnectionRealTimeStatus(this->connectionId, &status, 0, nullptr);
    if (res != k_EResultOK)
    {
        ImGui::Text("Connection status unavailable: %i", (int)res);
        return;
    }

    ImGui::Text("Ping: %i ms", status.m_nPing);
    ImGui::Text("Out: %.1f KB/s (%.1f pkt/s)", status.m_flOutBytesPerSec / 1024.0f, status.m_flOutPacketsPerSec);
    ImGui::Text("In:  %.1f KB/s (%.1f pkt/s)", status.m_flInBytesPerSec / 1024.0f, status.m_flInPacketsPerSec);
    ImGui::Text("Send capacity: %.1f KB/s", (float)status.m_nSendRateBytesPerSecond / 1024.0f);
    ImGui::Text("Pending: reliable=%i B unreliable=%i B", status.m_cbPendingReliable, status.m_cbPendingUnreliable);
    ImGui::Text("Unacked reliable: %i B", status.m_cbSentUnackedReliable);
    ImGui::Text("Queue time: %.2f ms", (double)status.m_usecQueueTime / 1000.0);
    ImGui::Text("Quality: local=%.2f remote=%.2f", status.m_flConnectionQualityLocal, status.m_flConnectionQualityRemote);
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::PollIncomingMessages()
{
    ISteamNetworkingMessage* incomingMsg[MaxMessagesPerFrame];
    int numMsgs = this->netInterface->ReceiveMessagesOnConnection(this->connectionId, incomingMsg, MaxMessagesPerFrame);
    if (numMsgs == 0)
    {
        return;
    }
    if (numMsgs < 0)
    {
        n_error("Error checking for messages");
    }

    n_assert(numMsgs <= MaxMessagesPerFrame);
    for (int i = 0; i < numMsgs; i++)
    {
        n_assert(incomingMsg[i] != nullptr);
        void* data = incomingMsg[i]->m_pData;
        int bytes = incomingMsg[i]->m_cbSize;
        double recvTime = incomingMsg[i]->m_usecTimeReceived;
        if (data != nullptr && bytes > 0)
        {
            this->OnMessageReceived(incomingMsg[i]);
            incomingMsg[i]->Release();
            incomingMsg[i] = nullptr;
        }
    }
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::PollConnectionChanges()
{
    callbackInstance = this;
    this->netInterface->RunCallbacks();
}

//--------------------------------------------------------------------------
/**
*/
void
BaseMultiplayerClient::PushPendingMessages()
{
    //SteamNetworkingMessage_t* netMsgs[4] = { nullptr, nullptr, nullptr, nullptr };
//
    /// TODO: do not make a new builder every time
    //flatbuffers::FlatBufferBuilder builder(1024);
    //flatbuffers::Offset<Protocol::MsgTest> msgTest;
    //flatbuffers::Offset<Protocol::Message> message;
    //
    //for (int i = 0; i < 4; i++)
    //{
    //    builder.Reset();
    //    static float f = 0.0f;
    //    f += 0.01f;
    //    msgTest = Protocol::CreateMsgTest(builder, f);
    //    message = Protocol::CreateMessage(builder, Protocol::Data_Test, msgTest.Union());
//
    //    builder.Finish(message);
    //    
    //    uint8_t* buf = builder.GetBufferPointer();
    //    int size = builder.GetSize();
    //    
    //    netMsgs[i] = SteamNetworkingUtils()->AllocateMessage(size);
    //    
    //    // TODO: Can we construct this inplace in the steamnetworkingmessage?
    //    Memory::Copy(buf, netMsgs[i]->m_pData, size);
    //    
    //    netMsgs[i]->m_conn = this->connectionId;
    //    netMsgs[i]->m_nFlags = 0;
    //}
    //
    //int64* outMessageNumberOrResult = nullptr;
    //this->netInterface->SendMessages(4, netMsgs, outMessageNumberOrResult);
}

} // namespace Multiplayer
