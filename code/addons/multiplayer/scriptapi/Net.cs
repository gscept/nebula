//------------------------------------------------------------------------------
//  Net.cs
//  The multiplayer addon for scripts, see scriptapi/netapi.h
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
using System;
using System.Runtime.InteropServices;
using Nebula.Game;

namespace Multiplayer
{
    public enum NetState
    {
        Off = 0,
        Hosting = 1,
        Connecting = 2,
        Connected = 3,
    }

    public enum NetEvent
    {
        None = 0,
        Connected = 1,
        Disconnected = 2,
    }

    /// <summary>
    /// One instance hosts or joins. Messages are the application's own bytes; entities given a network id get
    /// their position and orientation from the host
    /// </summary>
    public static unsafe class Net
    {
        public const ushort DefaultPort = 61111;

        [DllImport("__Internal", EntryPoint = "Net_Host")]
        [return: MarshalAs(UnmanagedType.I1)]
        private static extern bool NetHost(ushort port);
        [DllImport("__Internal", EntryPoint = "Net_Join")]
        [return: MarshalAs(UnmanagedType.I1)]
        private static extern bool NetJoin([MarshalAs(UnmanagedType.LPUTF8Str)] string address, ushort port);
        [DllImport("__Internal", EntryPoint = "Net_Leave")]
        private static extern void NetLeave();
        [DllImport("__Internal", EntryPoint = "Net_State")]
        private static extern int NetState();
        [DllImport("__Internal", EntryPoint = "Net_ClientCount")]
        private static extern int NetClientCount();
        [DllImport("__Internal", EntryPoint = "Net_Ping")]
        private static extern double NetPing();
        [DllImport("__Internal", EntryPoint = "Net_Send")]
        private static extern void NetSend(uint connection, byte* data, int size, [MarshalAs(UnmanagedType.I1)] bool reliable);
        [DllImport("__Internal", EntryPoint = "Net_Receive")]
        private static extern int NetReceive(byte* buffer, int capacity, out uint connection);
        [DllImport("__Internal", EntryPoint = "Net_PollEvent")]
        private static extern int NetPollEvent(out uint connection);
        [DllImport("__Internal", EntryPoint = "Net_SetEntity")]
        private static extern void NetSetEntity(ulong entity, uint networkId);
        [DllImport("__Internal", EntryPoint = "Net_ForgetEntity")]
        private static extern void NetForgetEntity(uint networkId);
        [DllImport("__Internal", EntryPoint = "Net_SetTickRate")]
        private static extern void NetSetTickRate(float hz);

        private static byte[] receiveBuffer = new byte[64 * 1024];

        /// <summary>Start hosting; false if the port can't be listened on</summary>
        public static bool Host(ushort port = DefaultPort) => NetHost(port);
        /// <summary>Start connecting to a host's IPv4 address; false if it doesn't parse</summary>
        public static bool Join(string address, ushort port = DefaultPort) => NetJoin(address, port);
        /// <summary>Stop hosting or close the connection</summary>
        public static void Leave() => NetLeave();
        public static NetState State => (NetState)NetState();
        public static int ClientCount => NetClientCount();
        /// <summary>Round trip to the host, in seconds</summary>
        public static double Ping => NetPing();

        /// <summary>Hosting: to one client, or all when connection is 0. Joined: to the host</summary>
        public static void Send(uint connection, ReadOnlySpan<byte> data, bool reliable = true)
        {
            fixed (byte* ptr = data)
            {
                NetSend(connection, ptr, data.Length, reliable);
            }
        }

        /// <summary>The next received message, or false when there is none. The span is valid until the next call</summary>
        public static bool Receive(out ReadOnlySpan<byte> data, out uint connection)
        {
            while (true)
            {
                int size;
                fixed (byte* ptr = receiveBuffer)
                {
                    size = NetReceive(ptr, receiveBuffer.Length, out connection);
                }
                if (size >= 0)
                {
                    data = new ReadOnlySpan<byte>(receiveBuffer, 0, size);
                    return size > 0;
                }
                receiveBuffer = new byte[-size * 2];
            }
        }

        /// <summary>The next connection change; joined, the connection is 0</summary>
        public static NetEvent PollEvent(out uint connection) => (NetEvent)NetPollEvent(out connection);

        /// <summary>Hosting: the entity's position and orientation go to the clients. Joined: they come from the host</summary>
        public static void SetEntity(Entity entity, uint networkId) => NetSetEntity(entity.Id, networkId);
        public static void ForgetEntity(uint networkId) => NetForgetEntity(networkId);
        /// <summary>How often the host sends positions, per second</summary>
        public static void SetTickRate(float hz) => NetSetTickRate(hz);
    }
}
