using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

using Nebula;
using Nebula.Game;

namespace PhysicsFeature
{
    /// <summary>
    /// The managed side of the physics feature.
    /// </summary>
    /// <remarks>
    /// <para>
    /// A body is named by the uint the PhysicsActor component holds, which is an id into the native
    /// actor pool. A script can hold an id across a rebuild and the entity it named can be gone by the
    /// time the call comes back, so the calls answer with an invalid value rather than asserting.
    /// </para>
    /// <para>
    /// PhysX only allows reads of a body before simulate() and writes after fetchResults(), which is
    /// what the physics frame event is. The managed phase runs inside that event, after the step, so a
    /// read here sees this step and a write is picked up by the next one. A property that wants this
    /// phase can just override OnPhysicsFrame
    /// </para>
    /// </remarks>
    public static class Physics
    {
        public const uint InvalidActorId = 0xFFFFFFFF;
        public const uint InvalidScene = 0xFFFFFFFF;

        // The scene the default world has, resolved on the first use. A script that works in one world
        // asks for the same scene every call, so this is cached
        private static uint defaultScene = InvalidScene;

        /// <summary>
        /// The physics scene the default world has.
        /// </summary>
        public static uint DefaultScene
        {
            get
            {
                if (defaultScene == InvalidScene)
                {
                    defaultScene = Native.GetSceneForWorld(World.DEFAULT_WORLD);
                }

                return defaultScene;
            }
        }

        // ------------------------------------------------------------------------------------------
        // Actor state
        // ------------------------------------------------------------------------------------------

        /// <summary>
        /// Whether the id is in the actor pool. A static, kinematic or dynamic actor is in it, and an
        /// entity that has a PhysicsActor component but has not been built yet is not.
        /// </summary>
        public static bool IsActorValid(uint actorId)
        {
            return Native.IsActorValid(actorId);
        }

        /// <summary>
        /// The mass the body has.
        /// </summary>
        /// <remarks>
        /// This is the mass PhysX resolved, which is not the same as the Rigidbody component's mass: the
        /// component defaults to 0 and the mass is then derived from the shape volumes and the material
        /// densities.
        /// </remarks>
        public static float GetMass(uint actorId)
        {
            return Native.GetMass(actorId);
        }

        /// <summary>
        /// The live body's angular damping. A grab raises it to smooth the servo's jitter and gives
        /// the authored value back when the prop is released
        /// </summary>
        public static float GetAngularDamping(uint actorId)
        {
            return Native.GetAngularDamping(actorId);
        }

        public static void SetAngularDamping(uint actorId, float damping)
        {
            Native.SetAngularDamping(actorId, damping);
        }

        /// <summary>
        /// Change a live body's mass, keeping the centre of mass and the inertia the shapes define.
        /// A grab caps it at what the player can carry; the release sets the original back
        /// </summary>
        public static void SetMass(uint actorId, float mass)
        {
            Native.SetMass(actorId, mass);
        }

        public static bool IsSleeping(uint actorId)
        {
            return Native.IsSleeping(actorId);
        }

        public static void WakeUp(uint actorId)
        {
            Native.WakeUp(actorId);
        }

        public static void Sleep(uint actorId)
        {
            Native.Sleep(actorId);
        }

        // ------------------------------------------------------------------------------------------
        // Velocity
        // ------------------------------------------------------------------------------------------

        public static Vector3 GetVelocity(uint actorId)
        {
            return Native.GetVelocity(actorId);
        }

        public static void SetVelocity(uint actorId, Vector3 velocity)
        {
            Native.SetVelocity(actorId, velocity);
        }

        public static Vector3 GetAngularVelocity(uint actorId)
        {
            return Native.GetAngularVelocity(actorId);
        }

        public static void SetAngularVelocity(uint actorId, Vector3 angularVelocity)
        {
            Native.SetAngularVelocity(actorId, angularVelocity);
        }

        /// <summary>
        /// Where the body's mass balances, in world space. The simulation turns forces about this
        /// point, not about the actor's origin, so a lever arm is measured from here
        /// </summary>
        public static Vector3 GetCenterOfMass(uint actorId)
        {
            return Native.GetCenterOfMass(actorId);
        }

        /// <summary>
        /// The velocity change at a world point from a unit impulse applied at that point along a
        /// unit direction: inverse mass plus the angular give-and-take of the lever arm. A servo
        /// that pulls on a point away from the centre of mass sizes its force against this
        /// </summary>
        public static float GetPointImpulseResponse(uint actorId, Vector3 point, Vector3 direction)
        {
            return Native.GetPointImpulseResponse(actorId, point, direction);
        }

        /// <summary>
        /// Places a dynamic body in the simulation. The feature polls the actor's pose back onto the
        /// entity every frame and only pushes entity transforms onto kinematic actors, so writing the
        /// entity's own transform does not move a dynamic body. This asks the actor directly. The body
        /// keeps its velocity; zero it with SetVelocity when that is not wanted.
        /// </summary>
        public static void SetActorTransform(uint actorId, Vector3 position, Quaternion orientation)
        {
            Native.SetActorTransform(actorId, position, orientation);
        }

        /// <summary>
        /// Turns a dynamic body without touching its position, for a caller that steers the body's
        /// facing every frame - a character turning to look where it looks. The position stays the
        /// simulation's.
        /// </summary>
        public static void SetActorRotation(uint actorId, Quaternion orientation)
        {
            Native.SetActorRotation(actorId, orientation);
        }

        // ------------------------------------------------------------------------------------------
        // Forces
        // ------------------------------------------------------------------------------------------

        /// <summary>
        /// Newtons. The force is accumulated by the body and integrated by the next step, so it is not the
        /// same quantity as an impulse.
        /// </summary>
        public static void AddForce(uint actorId, Vector3 force)
        {
            Native.AddForce(actorId, force);
        }

        /// <summary>
        /// Mass times the velocity change. A call here is what a step applies to the body immediately,
        /// which is the quantity a jump or a bounce is usually written in.
        /// </summary>
        public static void AddImpulse(uint actorId, Vector3 impulse)
        {
            Native.AddImpulse(actorId, impulse);
        }

        /// <summary>
        /// Impulse at a point in world space, which is what gives the body angular velocity as well.
        /// </summary>
        public static void AddImpulseAtPoint(uint actorId, Vector3 impulse, Vector3 point)
        {
            Native.AddImpulseAtPoint(actorId, impulse, point);
        }

        public static void AddTorque(uint actorId, Vector3 torque)
        {
            Native.AddTorque(actorId, torque);
        }

        /// <summary>
        /// The physics scene a game world has.
        /// </summary>
        public static uint GetSceneForWorld(uint worldId)
        {
            return Native.GetSceneForWorld(worldId);
        }

        // ------------------------------------------------------------------------------------------
        // Queries
        // ------------------------------------------------------------------------------------------

        /// <summary>
        /// A filter with the values the native struct starts with.
        /// </summary>
        /// <remarks>
        /// A C# struct cannot give its fields default values, so a new QueryFilter() has mask 0 and
        /// excludeActorId 0. Native starts with every group accepted and no actor excluded, which is not
        /// what a fresh struct gives, so build a filter with this rather than with new.
        /// </remarks>
        public static QueryFilter NewQueryFilter(uint group = 0, uint mask = 0xFFFFFFFF, uint excludeActorId = InvalidActorId)
        {
            QueryFilter filter = new QueryFilter();
            filter.group = group;
            filter.mask = mask;
            filter.excludeActorId = excludeActorId;
            return filter;
        }

        /// <summary>
        /// Closest hit along a ray, on the default scene with a filter that accepts everything.
        /// </summary>
        /// <remarks>
        /// The direction has to be normalized. A ground check needs a filter that excludes its own actor,
        /// because the ray starts inside the shape the caller owns.
        /// </remarks>
        public static bool Raycast(Vector3 origin, Vector3 direction, float maxDistance, ref RaycastHit hit)
        {
            QueryFilter filter = NewQueryFilter();
            return Raycast(DefaultScene, origin, direction, maxDistance, ref hit, ref filter);
        }

        public static bool Raycast(Vector3 origin, Vector3 direction, float maxDistance, ref RaycastHit hit, ref QueryFilter filter)
        {
            return Raycast(DefaultScene, origin, direction, maxDistance, ref hit, ref filter);
        }

        public static bool Raycast(uint scene, Vector3 origin, Vector3 direction, float maxDistance, ref RaycastHit hit, ref QueryFilter filter)
        {
            return Native.Raycast(scene, origin, direction, maxDistance, ref hit, ref filter);
        }

        /// <summary>
        /// Closest hit along a segment, on the default scene with a filter that accepts everything.
        /// </summary>
        /// <remarks>
        /// The segment is the direction and the distance, so a caller that has two points does not have to
        /// normalize them first.
        /// </remarks>
        public static bool SegmentCast(Vector3 from, Vector3 to, ref RaycastHit hit)
        {
            QueryFilter filter = NewQueryFilter();
            return SegmentCast(DefaultScene, from, to, ref hit, ref filter);
        }

        public static bool SegmentCast(Vector3 from, Vector3 to, ref RaycastHit hit, ref QueryFilter filter)
        {
            return SegmentCast(DefaultScene, from, to, ref hit, ref filter);
        }

        public static bool SegmentCast(uint scene, Vector3 from, Vector3 to, ref RaycastHit hit, ref QueryFilter filter)
        {
            return Native.SegmentCast(scene, from, to, ref hit, ref filter);
        }

        // ------------------------------------------------------------------------------------------
        // Shape casts
        // ------------------------------------------------------------------------------------------

        /// <summary>
        /// Closest hit along a swept sphere, on the default scene with a filter that accepts everything.
        /// </summary>
        /// <remarks>
        /// Distance is how far the shape travelled, measured from its center rather than from its surface,
        /// so a radius 1 sphere whose center is 5 from a surface reports 4. The hit point is the contact
        /// point, which is a different number. A shape that already overlaps geometry at the start reports
        /// distance 0, and its normal is the reverse of the cast direction rather than a surface normal.
        /// A box cast is a few thousandths short, because PhysX uses an edge tolerance for a box against a
        /// box.
        /// </remarks>
        public static bool SphereCast(Vector3 center, float radius, Vector3 direction, float maxDistance, ref ShapeCastHit hit)
        {
            QueryFilter filter = NewQueryFilter();
            return SphereCast(DefaultScene, center, radius, direction, maxDistance, ref hit, ref filter);
        }

        public static bool SphereCast(Vector3 center, float radius, Vector3 direction, float maxDistance, ref ShapeCastHit hit, ref QueryFilter filter)
        {
            return SphereCast(DefaultScene, center, radius, direction, maxDistance, ref hit, ref filter);
        }

        public static bool SphereCast(uint scene, Vector3 center, float radius, Vector3 direction, float maxDistance, ref ShapeCastHit hit, ref QueryFilter filter)
        {
            return Native.SphereCast(scene, center, radius, direction, maxDistance, ref hit, ref filter);
        }

        /// <summary>
        /// First hit found along a swept sphere, which is not necessarily the closest.
        /// </summary>
        /// <remarks>
        /// This is the fast path for a caller that only needs to know that something is in the way, such as
        /// a line of sight check. Use SphereCast when the caller needs the closest hit or the distance.
        /// </remarks>
        public static bool SphereCastAny(Vector3 center, float radius, Vector3 direction, float maxDistance, ref ShapeCastHit hit)
        {
            QueryFilter filter = NewQueryFilter();
            return SphereCastAny(DefaultScene, center, radius, direction, maxDistance, ref hit, ref filter);
        }

        public static bool SphereCastAny(Vector3 center, float radius, Vector3 direction, float maxDistance, ref ShapeCastHit hit, ref QueryFilter filter)
        {
            return SphereCastAny(DefaultScene, center, radius, direction, maxDistance, ref hit, ref filter);
        }

        public static bool SphereCastAny(uint scene, Vector3 center, float radius, Vector3 direction, float maxDistance, ref ShapeCastHit hit, ref QueryFilter filter)
        {
            return Native.SphereCastAny(scene, center, radius, direction, maxDistance, ref hit, ref filter);
        }

        /// <summary>
        /// Closest hit along a swept box, on the default scene with a filter that accepts everything.
        /// </summary>
        /// <remarks>
        /// The orientation is the orientation of the box at the start of the cast, and the box does not
        /// rotate while it is swept. Distance is measured from the center of the box, so a box with half
        /// extents of 1 whose center is 5 from a surface reports 4. See the remarks on SphereCast for what
        /// a hit that started inside geometry answers with.
        /// </remarks>
        public static bool BoxCast(Vector3 center, Quaternion orientation, Vector3 halfExtents, Vector3 direction, float maxDistance, ref ShapeCastHit hit)
        {
            QueryFilter filter = NewQueryFilter();
            return BoxCast(DefaultScene, center, orientation, halfExtents, direction, maxDistance, ref hit, ref filter);
        }

        public static bool BoxCast(Vector3 center, Quaternion orientation, Vector3 halfExtents, Vector3 direction, float maxDistance, ref ShapeCastHit hit, ref QueryFilter filter)
        {
            return BoxCast(DefaultScene, center, orientation, halfExtents, direction, maxDistance, ref hit, ref filter);
        }

        public static bool BoxCast(uint scene, Vector3 center, Quaternion orientation, Vector3 halfExtents, Vector3 direction, float maxDistance, ref ShapeCastHit hit, ref QueryFilter filter)
        {
            return Native.BoxCast(scene, center, orientation, halfExtents, direction, maxDistance, ref hit, ref filter);
        }

        /// <summary>
        /// First hit found along a swept box, which is not necessarily the closest.
        /// </summary>
        /// <remarks>
        /// See the remarks on SphereCastAny.
        /// </remarks>
        public static bool BoxCastAny(Vector3 center, Quaternion orientation, Vector3 halfExtents, Vector3 direction, float maxDistance, ref ShapeCastHit hit)
        {
            QueryFilter filter = NewQueryFilter();
            return BoxCastAny(DefaultScene, center, orientation, halfExtents, direction, maxDistance, ref hit, ref filter);
        }

        public static bool BoxCastAny(Vector3 center, Quaternion orientation, Vector3 halfExtents, Vector3 direction, float maxDistance, ref ShapeCastHit hit, ref QueryFilter filter)
        {
            return BoxCastAny(DefaultScene, center, orientation, halfExtents, direction, maxDistance, ref hit, ref filter);
        }

        public static bool BoxCastAny(uint scene, Vector3 center, Quaternion orientation, Vector3 halfExtents, Vector3 direction, float maxDistance, ref ShapeCastHit hit, ref QueryFilter filter)
        {
            return Native.BoxCastAny(scene, center, orientation, halfExtents, direction, maxDistance, ref hit, ref filter);
        }

        /// <summary>
        /// Shapes that overlap a sphere, written to the buffer the caller owns. Returns the number written.
        /// </summary>
        /// <remarks>
        /// <para>
        /// The hits are not sorted, and one query answers with at most 256. When there were more hits than
        /// the buffer can hold, an arbitrary subset is written, so a caller that needs all of them has to
        /// give a buffer that is at least that big.
        /// </para>
        /// <para>
        /// A trigger shape is reported here like any other shape, because a scene query does not use the
        /// simulation filter. A volume that only accepts one group is not found from a query of another one.
        /// </para>
        /// </remarks>
        public static uint OverlapSphere(Vector3 center, float radius, OverlapHit[] buffer, ref QueryFilter filter)
        {
            return OverlapSphere(DefaultScene, center, radius, buffer, ref filter);
        }

        public static uint OverlapSphere(uint scene, Vector3 center, float radius, OverlapHit[] buffer, ref QueryFilter filter)
        {
            if (buffer == null || buffer.Length == 0)
                return 0;

            return Native.OverlapSphere(scene, center, radius, buffer, (uint)buffer.Length, ref filter);
        }

        /// <summary>
        /// Shapes that overlap a box, written to the buffer the caller owns. Returns the number written.
        /// </summary>
        /// <remarks>
        /// See the remarks on OverlapSphere.
        /// </remarks>
        public static uint OverlapBox(Vector3 center, Quaternion orientation, Vector3 halfExtents, OverlapHit[] buffer, ref QueryFilter filter)
        {
            return OverlapBox(DefaultScene, center, orientation, halfExtents, buffer, ref filter);
        }

        public static uint OverlapBox(uint scene, Vector3 center, Quaternion orientation, Vector3 halfExtents, OverlapHit[] buffer, ref QueryFilter filter)
        {
            if (buffer == null || buffer.Length == 0)
                return 0;

            return Native.OverlapBox(scene, center, orientation, halfExtents, buffer, (uint)buffer.Length, ref filter);
        }

        /// <summary>
        /// A property that wants the trigger events of the entity it is on.
        /// </summary>
        /// <remarks>
        /// The events are read from the scene's buffer, which the step fills, so a property gets them from
        /// the managed physics phase. The entity the handler is called on is the one the volume belongs to,
        /// and the event names the entity that entered or left.
        /// </remarks>
        public interface ITriggerHandler
        {
            void OnTriggerEnter(in TriggerEvent evt);
            void OnTriggerExit(in TriggerEvent evt);
        }

        /// <summary>
        /// Read the trigger events the last step reported and call the handlers of the entity the volume
        /// belongs to. Returns the number read.
        /// </summary>
        /// <remarks>
        /// <para>
        /// This has to be called from the managed physics phase, because the buffer is the one the step
        /// filled and the next step resets it.
        /// </para>
        /// <para>
        /// An entity with no managed mirror is skipped, which is the case for an entity that only exists on
        /// the native side.
        /// </para>
        /// <para>
        /// Nothing is allocated here: the events are read from the array the caller owns, and a handler is
        /// called with a reference into it. A handler that keeps an event has to copy the fields it wants,
        /// because the buffer is reused on the next call.
        /// </para>
        /// </remarks>
        public static uint PollTriggerEvents(World world, TriggerEvent[] buffer)
        {
            if (world == null || buffer == null || buffer.Length == 0)
                return 0;

            uint scene = Native.GetSceneForWorld(world.Id);
            uint count = Native.ReadTriggerEvents(scene, buffer, (uint)buffer.Length);

            for (int i = 0; i < count; i++)
            {
                ref TriggerEvent evt = ref buffer[i];

                Entity entity = world.GetEntity(evt.entity.id);
                if (entity == null)
                    continue;

                IReadOnlyList<Property> properties = entity.Properties;
                for (int p = 0; p < properties.Count; p++)
                {
                    if (properties[p] is ITriggerHandler handler)
                    {
                        if (evt.status == TriggerStatus.Enter)
                            handler.OnTriggerEnter(in evt);
                        else if (evt.status == TriggerStatus.Exit)
                            handler.OnTriggerExit(in evt);
                    }
                }
            }

            return count;
        }

        // ------------------------------------------------------------------------------------------
        // Characters
        // ------------------------------------------------------------------------------------------

        public const uint InvalidCharacterId = 0xFFFFFFFF;

        /// <summary>
        /// Whether the id is in the controller pool. An entity with a Character component that has not
        /// been built yet is not, because the component is filled by the feature on the physics frame.
        /// </summary>
        public static bool IsCharacterValid(uint characterId)
        {
            return Native.IsCharacterValid(characterId);
        }

        /// <summary>
        /// The lowest point of the character's collider in world space, which is what the entity's
        /// Position component holds.
        /// </summary>
        public static Vector3 GetCharacterFootPosition(uint characterId)
        {
            return Native.GetCharacterFootPosition(characterId);
        }

        /// <summary>
        /// The center of the character's collider in world space.
        /// </summary>
        public static Vector3 GetCharacterCenterPosition(uint characterId)
        {
            return Native.GetCharacterCenterPosition(characterId);
        }

        /// <summary>
        /// The collision bits the move answered with. Bit 0 is sides, bit 1 up and bit 2 down, and the
        /// down bit is what a grounded check reads.
        /// </summary>
        /// <remarks>
        /// A character controller is moved by a displacement, not by a velocity, and the move happens
        /// outside the step. The character's actor is in the actor pool, but its velocity is not what the
        /// controller moved by, so a character is read through its component rather than through the
        /// velocity calls.
        /// </remarks>
        public static uint MoveCharacter(uint characterId, Vector3 displacement, float minDist, float timeSinceLastMove)
        {
            return Native.MoveCharacter(characterId, displacement, minDist, timeSinceLastMove);
        }

        /// <summary>
        /// Move the character to a foot position without checking for collisions. This is a teleport, so
        /// a character placed inside geometry stays there until the next move.
        /// </summary>
        public static void SetCharacterPosition(uint characterId, Vector3 footPosition)
        {
            Native.SetCharacterPosition(characterId, footPosition);
        }

        /// <summary>
        /// Resize the character. The position is adjusted so it does not pop into the air.
        /// </summary>
        public static void SetCharacterHeight(uint characterId, float newHeight)
        {
            Native.SetCharacterHeight(characterId, newHeight);
        }

        public const uint CharacterCollisionSides = 1 << 0;
        public const uint CharacterCollisionUp = 1 << 1;
        public const uint CharacterCollisionDown = 1 << 2;

        // ------------------------------------------------------------------------------------------
        // Joints
        // ------------------------------------------------------------------------------------------

        public const uint InvalidJointId = 0xFFFFFFFF;

        /// <summary>
        /// Whether the id is in the joint pool. The jointId field of a joint component is filled by the
        /// feature on the physics frame, and a joint which broke or was released is not in the pool.
        /// </summary>
        public static bool IsJointValid(uint jointId)
        {
            return Native.IsJointValid(jointId);
        }

        /// <summary>
        /// The angle of a hinge in degrees, or the angle around the X axis of a D6 joint. The angle is 0 where
        /// the bodies were when the joint was built.
        /// </summary>
        /// <remarks>
        /// A distance joint has no angle and an id which names no joint answers with 0.
        /// </remarks>
        public static float GetJointAngle(uint jointId)
        {
            return Native.GetJointAngle(jointId);
        }

        /// <summary>
        /// Tell the physics feature that a physics component of the entity was written.
        /// </summary>
        /// <remarks>
        /// <para>
        /// A component written with Entity.SetComponent is only stored. The feature builds bodies, colliders,
        /// characters and joints from their components when it is told that they changed, and this is how a
        /// script tells it. Adding and removing a component needs no call.
        /// </para>
        /// <para>
        /// A joint which broke has its broken field set and is not built again until a script clears the field
        /// and calls this.
        /// </para>
        /// </remarks>
        public static void MarkChanged<T>(Entity entity) where T : struct, NativeComponent
        {
            Native.MarkComponentChanged(entity.Id, ComponentManager.Instance.GetComponentId<T>());
        }

        private static class Native
        {
            [DllImport("__Internal", EntryPoint = "Physics_IsActorValid")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool IsActorValid(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_GetMass")]
            public static extern float GetMass(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_GetAngularDamping")]
            public static extern float GetAngularDamping(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_SetAngularDamping")]
            public static extern void SetAngularDamping(uint actorId, float damping);

            [DllImport("__Internal", EntryPoint = "Physics_SetMass")]
            public static extern void SetMass(uint actorId, float mass);

            [DllImport("__Internal", EntryPoint = "Physics_IsSleeping")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool IsSleeping(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_WakeUp")]
            public static extern void WakeUp(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_Sleep")]
            public static extern void Sleep(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_GetVelocity")]
            public static extern Vector3 GetVelocity(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_SetVelocity")]
            public static extern void SetVelocity(uint actorId, Vector3 velocity);

            [DllImport("__Internal", EntryPoint = "Physics_GetAngularVelocity")]
            public static extern Vector3 GetAngularVelocity(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_SetAngularVelocity")]
            public static extern void SetAngularVelocity(uint actorId, Vector3 angularVelocity);

            [DllImport("__Internal", EntryPoint = "Physics_GetCenterOfMass")]
            public static extern Vector3 GetCenterOfMass(uint actorId);

            [DllImport("__Internal", EntryPoint = "Physics_GetPointImpulseResponse")]
            public static extern float GetPointImpulseResponse(uint actorId, Vector3 point, Vector3 direction);

            [DllImport("__Internal", EntryPoint = "Physics_SetActorTransform")]
            public static extern void SetActorTransform(uint actorId, Vector3 position, Quaternion orientation);

            [DllImport("__Internal", EntryPoint = "Physics_SetActorRotation")]
            public static extern void SetActorRotation(uint actorId, Quaternion orientation);

            [DllImport("__Internal", EntryPoint = "Physics_AddForce")]
            public static extern void AddForce(uint actorId, Vector3 force);

            [DllImport("__Internal", EntryPoint = "Physics_AddImpulse")]
            public static extern void AddImpulse(uint actorId, Vector3 impulse);

            [DllImport("__Internal", EntryPoint = "Physics_AddImpulseAtPoint")]
            public static extern void AddImpulseAtPoint(uint actorId, Vector3 impulse, Vector3 point);

            [DllImport("__Internal", EntryPoint = "Physics_AddTorque")]
            public static extern void AddTorque(uint actorId, Vector3 torque);

            [DllImport("__Internal", EntryPoint = "Physics_GetSceneForWorld")]
            public static extern uint GetSceneForWorld(uint worldId);

            [DllImport("__Internal", EntryPoint = "Physics_Raycast")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool Raycast(uint scene, Vector3 origin, Vector3 direction, float maxDistance, ref RaycastHit outHit, ref QueryFilter filter);

            [DllImport("__Internal", EntryPoint = "Physics_SegmentCast")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool SegmentCast(uint scene, Vector3 from, Vector3 to, ref RaycastHit outHit, ref QueryFilter filter);

            [DllImport("__Internal", EntryPoint = "Physics_SphereCast")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool SphereCast(uint scene, Vector3 center, float radius, Vector3 direction, float maxDistance, ref ShapeCastHit outHit, ref QueryFilter filter);

            [DllImport("__Internal", EntryPoint = "Physics_SphereCastAny")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool SphereCastAny(uint scene, Vector3 center, float radius, Vector3 direction, float maxDistance, ref ShapeCastHit outHit, ref QueryFilter filter);

            [DllImport("__Internal", EntryPoint = "Physics_BoxCast")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool BoxCast(uint scene, Vector3 center, Quaternion orientation, Vector3 halfExtents, Vector3 direction, float maxDistance, ref ShapeCastHit outHit, ref QueryFilter filter);

            [DllImport("__Internal", EntryPoint = "Physics_BoxCastAny")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool BoxCastAny(uint scene, Vector3 center, Quaternion orientation, Vector3 halfExtents, Vector3 direction, float maxDistance, ref ShapeCastHit outHit, ref QueryFilter filter);

            [DllImport("__Internal", EntryPoint = "Physics_OverlapSphere")]
            public static extern uint OverlapSphere(uint scene, Vector3 center, float radius, [Out] OverlapHit[] outBuffer, uint maxCount, ref QueryFilter filter);

            [DllImport("__Internal", EntryPoint = "Physics_OverlapBox")]
            public static extern uint OverlapBox(uint scene, Vector3 center, Quaternion orientation, Vector3 halfExtents, [Out] OverlapHit[] outBuffer, uint maxCount, ref QueryFilter filter);

            [DllImport("__Internal", EntryPoint = "Physics_ReadTriggerEvents")]
            public static extern uint ReadTriggerEvents(uint scene, [Out] TriggerEvent[] outBuffer, uint maxCount);

            [DllImport("__Internal", EntryPoint = "Physics_IsCharacterValid")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool IsCharacterValid(uint characterId);

            [DllImport("__Internal", EntryPoint = "Physics_GetCharacterFootPosition")]
            public static extern Vector3 GetCharacterFootPosition(uint characterId);

            [DllImport("__Internal", EntryPoint = "Physics_GetCharacterCenterPosition")]
            public static extern Vector3 GetCharacterCenterPosition(uint characterId);

            [DllImport("__Internal", EntryPoint = "Physics_MoveCharacter")]
            public static extern uint MoveCharacter(uint characterId, Vector3 displacement, float minDist, float timeSinceLastMove);

            [DllImport("__Internal", EntryPoint = "Physics_SetCharacterPosition")]
            public static extern void SetCharacterPosition(uint characterId, Vector3 footPosition);

            [DllImport("__Internal", EntryPoint = "Physics_SetCharacterHeight")]
            public static extern void SetCharacterHeight(uint characterId, float newHeight);

            [DllImport("__Internal", EntryPoint = "Physics_IsJointValid")]
            [return: MarshalAs(UnmanagedType.I1)]
            public static extern bool IsJointValid(uint jointId);

            [DllImport("__Internal", EntryPoint = "Physics_GetJointAngle")]
            public static extern float GetJointAngle(uint jointId);

            [DllImport("__Internal", EntryPoint = "Physics_MarkComponentChanged")]
            public static extern void MarkComponentChanged(ulong entity, uint componentId);
        }
    }
}
