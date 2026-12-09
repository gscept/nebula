#pragma once
//------------------------------------------------------------------------------
/**
    The multiplayer addon's entry points for scripts (C#), see Net.cs

    One instance either hosts (a server clients connect to) or joins (a client of one host).
    Messages are the application's own bytes, sent in the standard protocol's MsgUser; entities
    the application marks with a network id get their position and orientation synced from the
    host to the clients.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/types.h"

#define NEBULA_NET_EXPORT extern "C" __attribute__((visibility("default")))

/// start hosting on a port; false if it can't listen
NEBULA_NET_EXPORT bool Net_Host(uint16_t port);
/// start connecting to a host ("192.168.1.2"); false if the address doesn't parse
NEBULA_NET_EXPORT bool Net_Join(const char* address, uint16_t port);
/// stop hosting or close the connection, forget the queued messages and entities
NEBULA_NET_EXPORT void Net_Leave();
/// 0 off, 1 hosting, 2 connecting, 3 connected
NEBULA_NET_EXPORT int Net_State();
/// the number of connected clients, when hosting
NEBULA_NET_EXPORT int Net_ClientCount();
/// the round trip to the host in seconds, when connected
NEBULA_NET_EXPORT double Net_Ping();
/// send bytes. Hosting: to a client, or to all when connection is 0. Joined: to the host
NEBULA_NET_EXPORT void Net_Send(uint32_t connection, const uint8_t* data, int size, bool reliable);
/// take the next received message: its size, or 0 when there is none, or -size when the buffer is too small (it stays queued)
NEBULA_NET_EXPORT int Net_Receive(uint8_t* buffer, int capacity, uint32_t* connection);
/// take the next connection event: 1 connected, 2 disconnected, 0 none. Joined, the connection is 0
NEBULA_NET_EXPORT int Net_PollEvent(uint32_t* connection);
/// give an entity a network id. Hosting: its position and orientation go to the clients. Joined: they come from the host
NEBULA_NET_EXPORT void Net_SetEntity(uint64_t entity, uint32_t networkId);
/// forget a network id, joined
NEBULA_NET_EXPORT void Net_ForgetEntity(uint32_t networkId);
/// how often the host sends positions, per second (default 8)
NEBULA_NET_EXPORT void Net_SetTickRate(float hz);
