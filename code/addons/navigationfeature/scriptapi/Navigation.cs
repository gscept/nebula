//------------------------------------------------------------------------------
//  Navigation.cs
//  The managed side of the navigation feature: moving an entity's NavAgent, and obstacles.
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
using Nebula;
using System.Runtime.InteropServices;
using Nebula.Game;

namespace NavigationFeature
{
    /// <summary>What a NavAgent is doing, NavigationFeature::MoveState.</summary>
    public enum MoveState
    {
        /// <summary>No target.</summary>
        Idle = 0,
        /// <summary>Walking to the target.</summary>
        Moving = 1,
        /// <summary>At the target.</summary>
        Arrived = 2,
        /// <summary>The target can't be reached, the agent stopped at the closest point it can reach.</summary>
        Unreachable = 3,
        /// <summary>There is no navmesh near the target, or the agent isn't on its navmesh.</summary>
        Failed = 4,
        /// <summary>There is a target, but no navmesh is loaded for the agent kind yet.</summary>
        NoNavMesh = 5,
    }

    /// <summary>How a path search ended, NavigationFeature::PathStatus.</summary>
    public enum PathStatus
    {
        /// <summary>The path reaches the end.</summary>
        Found = 0,
        /// <summary>The end can't be reached, the path ends at the point closest to it.</summary>
        Partial = 1,
        /// <summary>There is no navmesh surface near the start.</summary>
        NoStart = 2,
        /// <summary>There is no navmesh surface near the end.</summary>
        NoEnd = 3,
        /// <summary>The navmesh isn't loaded, or the search failed.</summary>
        Failed = 4,
    }

    /// <summary>
    /// Moves entities with a NavAgent component over the navmesh of their agent kind.
    /// </summary>
    public static class Navigation
    {
        /// <summary>Walk to a target. False if the entity has no NavAgent.</summary>
        public static bool SetMoveTarget(Entity entity, Vector3 target) => Native.SetMoveTarget(entity.Id, target);

        /// <summary>Stop where the agent is.</summary>
        public static void StopMoving(Entity entity) => Native.StopMoving(entity.Id);

        public static MoveState GetMoveState(Entity entity) => (MoveState)Native.GetMoveState(entity.Id);

        /// <summary>The velocity the crowd moves the agent with, zero when it isn't moving.</summary>
        public static Vector3 GetVelocity(Entity entity) => Native.GetVelocity(entity.Id);

        /// <summary>Change how fast the agent walks, in units per second.</summary>
        public static void SetMaxSpeed(Entity entity, float maxSpeed) => Native.SetMaxSpeed(entity.Id, maxSpeed);

        /// <summary>Puts the agent in an agent group, 1 to 8 (0 is none): it doesn't walk through doors closed to its group.</summary>
        public static void SetAgentGroup(Entity entity, int group) => Native.SetAgentGroup(entity.Id, group);

        /// <summary>
        /// Cuts a box out of the navmesh of an agent kind (baked with a tile cache), turned by yRotation radians
        /// around the up axis like an entity is (local x points along (cos, 0, -sin)). Agents see it from the next frame. Returns the obstacle, 0 if it can't.
        /// </summary>
        public static uint AddBoxObstacle(string agentKind, Vector3 center, Vector3 halfExtents, float yRotation)
            => Native.AddBoxObstacle(agentKind, center, halfExtents, yRotation);

        /// <summary>Cuts a vertical cylinder standing on a point out of the navmesh of an agent kind; 0 if it can't.</summary>
        public static uint AddCylinderObstacle(string agentKind, Vector3 bottom, float radius, float height)
            => Native.AddCylinderObstacle(agentKind, bottom, radius, height);

        /// <summary>The corners of a path on the navmesh of an agent kind, from start to end, and how the search ended.</summary>
        public static Vector3[] FindPath(string agentKind, Vector3 start, Vector3 end, out PathStatus status, int agentGroup = 0)
        {
            const int max = 256;
            var floats = new float[max * 3];
            int count = System.Math.Min(Native.FindPath(agentKind, start, end, floats, max, out int raw, agentGroup), max);
            status = (PathStatus)raw;
            var points = new Vector3[count];
            for (int i = 0; i < count; i++)
            {
                points[i] = new Vector3(floats[i * 3], floats[i * 3 + 1], floats[i * 3 + 2]);
            }
            return points;
        }

        /// <summary>Walks along the navmesh from start towards end. True, and where it stops, if an edge is in the way.</summary>
        public static bool Raycast(string agentKind, Vector3 start, Vector3 end, out Vector3 hit, int agentGroup = 0)
        {
            var floats = new float[3];
            bool blocked = Native.Raycast(agentKind, start, end, floats, agentGroup);
            hit = new Vector3(floats[0], floats[1], floats[2]);
            return blocked;
        }

        /// <summary>Gives the surface under an obstacle back.</summary>
        public static bool RemoveObstacle(string agentKind, uint obstacle) => Native.RemoveObstacle(agentKind, obstacle);

        /// <summary>
        /// A door on the navmesh of an agent kind (baked with a tile cache): the polygons of an area whose centre is in a
        /// box turned by yRotation radians around the up axis like an entity is. A closed door leaves them out of paths
        /// and agents walk around it, without rebuilding the navmesh, so it is cheap to open and close often. The area
        /// has to be marked over the box when the navmesh is baked. Takes effect from the next frame. Returns the door, 0 if it can't.
        /// </summary>
        /// <param name="closedToGroups">Bit g-1 for each agent group g the door is closed to, 0 closes it to every agent.</param>
        public static uint AddDoor(string agentKind, string area, Vector3 center, Vector3 halfExtents, float yRotation, bool open, uint closedToGroups = 0)
            => Native.AddDoor(agentKind, area, center, halfExtents, yRotation, open, closedToGroups);

        /// <summary>Opens or closes a door.</summary>
        public static bool SetDoorOpen(string agentKind, uint door, bool open) => Native.SetDoorOpen(agentKind, door, open);

        /// <summary>Removes a door, its polygons are open again.</summary>
        public static bool RemoveDoor(string agentKind, uint door) => Native.RemoveDoor(agentKind, door);

        private static class Native
        {
            [DllImport("__Internal", EntryPoint = "Nav_SetMoveTarget")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool SetMoveTarget(ulong entity, Vector3 target);

            [DllImport("__Internal", EntryPoint = "Nav_StopMoving")]
            public static extern void StopMoving(ulong entity);

            [DllImport("__Internal", EntryPoint = "Nav_GetMoveState")]
            public static extern int GetMoveState(ulong entity);

            [DllImport("__Internal", EntryPoint = "Nav_GetVelocity")]
            public static extern Vector3 GetVelocity(ulong entity);

            [DllImport("__Internal", EntryPoint = "Nav_SetMaxSpeed")]
            public static extern void SetMaxSpeed(ulong entity, float maxSpeed);

            [DllImport("__Internal", EntryPoint = "Nav_SetAgentGroup")]
            public static extern void SetAgentGroup(ulong entity, int group);

            [DllImport("__Internal", EntryPoint = "Nav_AddBoxObstacle")]
            public static extern uint AddBoxObstacle([MarshalAs(UnmanagedType.LPUTF8Str)] string agentKind, Vector3 center, Vector3 halfExtents, float yRotation);

            [DllImport("__Internal", EntryPoint = "Nav_AddCylinderObstacle")]
            public static extern uint AddCylinderObstacle([MarshalAs(UnmanagedType.LPUTF8Str)] string agentKind, Vector3 bottom, float radius, float height);

            [DllImport("__Internal", EntryPoint = "Nav_FindPath")]
            public static extern int FindPath([MarshalAs(UnmanagedType.LPUTF8Str)] string agentKind, Vector3 start, Vector3 end, [Out] float[] points, int maxPoints, out int status, int agentGroup);

            [DllImport("__Internal", EntryPoint = "Nav_Raycast")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool Raycast([MarshalAs(UnmanagedType.LPUTF8Str)] string agentKind, Vector3 start, Vector3 end, [Out] float[] hit, int agentGroup);

            [DllImport("__Internal", EntryPoint = "Nav_AddDoor")]
            public static extern uint AddDoor([MarshalAs(UnmanagedType.LPUTF8Str)] string agentKind, [MarshalAs(UnmanagedType.LPUTF8Str)] string area,
                Vector3 center, Vector3 halfExtents, float yRotation, [MarshalAs(UnmanagedType.U1)] bool open, uint closedToGroups);

            [DllImport("__Internal", EntryPoint = "Nav_SetDoorOpen")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool SetDoorOpen([MarshalAs(UnmanagedType.LPUTF8Str)] string agentKind, uint door, [MarshalAs(UnmanagedType.U1)] bool open);

            [DllImport("__Internal", EntryPoint = "Nav_RemoveDoor")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool RemoveDoor([MarshalAs(UnmanagedType.LPUTF8Str)] string agentKind, uint door);

            [DllImport("__Internal", EntryPoint = "Nav_RemoveObstacle")]
            [return: MarshalAs(UnmanagedType.U1)]
            public static extern bool RemoveObstacle([MarshalAs(UnmanagedType.LPUTF8Str)] string agentKind, uint obstacle);
        }
    }
}
