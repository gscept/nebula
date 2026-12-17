//------------------------------------------------------------------------------
//  @file editorcamera.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "core/cvar.h"
#include "neweditor/viewtools/editorcamera.h"
#include "math/mat4.h"
#include <cmath>

namespace Editor
{

static Core::CVar* ed_camera_gain = Core::CVarCreate(Core::CVarType::CVar_Float, "ed_camera_gain", "10.0",
    "Proportional gain of the editor camera position feedback loop");

// The drags arrive as window pixels, so these are what one pixel of drag is worth. The pan is worth
// more at a
// longer orbit distance, which is what keeps a drag the same size on the screen whatever the view
// is zoomed to
static const float LookSensitivity = 0.0024f;    // radians per pixel
static const float OrbitSensitivity = 0.0024f;   // radians per pixel
static const float PanSensitivity = 0.01f;       // units per pixel, at the orbit distance

//------------------------------------------------------------------------------
/**
    The input is applied to the camera state here, so that whoever gathers the input does not have
    to know how the camera is built. This is also where the directions of the drags are decided, and
    they are not the same for every gesture, because a gesture is named by what it moves: A look
    drag turns the view the way the cursor goes, so the camera turns up when the cursor goes up. An
    orbit drag moves the camera the way the cursor goes, which turns the view the other way: the
    camera comes over the top when the cursor goes up. A pan drag moves the world the way the cursor
    goes, which moves the camera the other way again. The window reports the cursor with y down,
    which is the other half of why the signs come out as they do here.

    A drag answers on the frame it is made on, because it is direct manipulation. The keys and the
    wheel put the point the camera wants to be at somewhere and let the loop come to it over the
    frames after, which is what gives those parts the inertia the drags do not have.
*/
void
Editor::EditorCamera::Update(const EditorCameraInput& input, float dt)
{
    // The pivot has to be taken before the angles move, because an orbit is the one gesture that
    // keeps it
    const Math::vec3 pivot = this->Pivot();

    this->rotx += -input.look.y * LookSensitivity + input.orbit.y * OrbitSensitivity;
    this->roty += -input.look.x * LookSensitivity + input.orbit.x * OrbitSensitivity;
    this->rotx = Math::clamp(this->rotx, Math::deg2rad(-89.0f), Math::deg2rad(89.0f));

    Math::mat4 matPitch = Math::rotationx(this->rotx);
    Math::mat4 matYaw = Math::rotationy(this->roty);
    Math::mat4 rotate = Math::rotationz(this->rotz) * matYaw * matPitch;

    Math::vec3 forward(rotate.m[2][0], rotate.m[2][1], rotate.m[2][2]);
    Math::vec3 up(rotate.m[1][0], rotate.m[1][1], rotate.m[1][2]);
    Math::vec3 strafe(rotate.m[0][0], rotate.m[0][1], rotate.m[0][2]);

    // A drag is direct manipulation: it moves the camera on the frame it is made on, rather than
    // putting the
    // point it wants to be at somewhere for the loop to come to over the frames after. A look turns
    // in place
    // and moves nothing, an orbit swings the point it wants to be at back to the same pivot at the
    // new angle,
    // and a pan slides it across the plane the camera looks through
    Math::vec3 drag = Math::vec3(0);

    if (input.orbit.x != 0.0f || input.orbit.y != 0.0f)
        drag += (pivot + forward * this->distance) - this->targetPosition;

    const float panVelocity = PanSensitivity;
    drag += (up * input.pan.y - strafe * input.pan.x) * panVelocity;

    this->targetPosition += drag;
    this->position += drag;

    // The wheel changes the distance to the pivot and pulls the camera along the look line by the
    // same amount,
    // so a wheel turn is a nudge towards what the camera looks at rather than a jump. The distance
    // is what an
    // orbit swings around, so it is the part that cannot go through zero
    this->distance = Math::max(this->distance - input.zoom, MinPivotDistance);
    this->targetPosition -= forward * input.zoom;

    // A dolly drag is direct manipulation like the other drags, and it moves only as far as the
    // distance changed, so the pivot it closes in on stays in front of the camera
    if (input.dolly != 0.0f)
    {
        const float before = this->distance;
        this->distance = Math::max(this->distance - input.dolly, MinPivotDistance);
        const Math::vec3 dolly = -forward * (before - this->distance);
        this->targetPosition += dolly;
        this->position += dolly;
    }

    // The keys move the point the camera wants to be at, along the basis it looks with
    this->targetPosition += (input.moveDir.z * forward + input.moveDir.x * strafe) * dt;

    const float gain = Core::CVarReadFloat(ed_camera_gain);
    const float factor = Math::clamp(gain * dt, 0.0f, 1.0f);
    this->position += (this->targetPosition - this->position) * factor;

    Math::mat4 translate = Math::translation(this->position);
    this->view = Math::inverse(translate * rotate);

    this->forward = forward;
}

//------------------------------------------------------------------------------
/**
    The forward axis Update builds from a pitch and a yaw
*/
static Math::vec3
ForwardOf(float rotx, float roty)
{
    const Math::mat4 rotate = Math::rotationy(roty) * Math::rotationx(rotx);
    return Math::vec3(rotate.m[2][0], rotate.m[2][1], rotate.m[2][2]);
}

//------------------------------------------------------------------------------
/**
    The pitch and the yaw are searched rather than worked out, so this agrees with Update whatever
    the rotation functions' conventions are. The pitch stops short of straight up and down, the way
    the drags do, so a top view looks down at 89 degrees
*/
void
Editor::EditorCamera::LookFrom(const Math::vec3& direction)
{
    const Math::vec3 pivot = this->Pivot();
    const Math::vec3 want = Math::normalize(direction);

    float bestX = this->rotx, bestY = this->roty, bestDot = -2.0f;
    const float pitches[3] = { 0.0f, Math::deg2rad(89.0f), Math::deg2rad(-89.0f) };
    for (float pitch : pitches)
    {
        for (int quarter = 0; quarter < 4; quarter++)
        {
            const float yaw = Math::deg2rad(90.0f * quarter);
            const float d = Math::dot(ForwardOf(pitch, yaw), want);
            if (d > bestDot)
            {
                bestDot = d;
                bestX = pitch;
                bestY = yaw;
            }
        }
    }

    this->rotx = bestX;
    this->roty = bestY;
    this->rotz = 0;
    this->forward = ForwardOf(bestX, bestY);
    this->position = this->targetPosition = pivot + this->forward * this->distance;

    const Math::mat4 rotate = Math::rotationy(this->roty) * Math::rotationx(this->rotx);
    this->view = Math::inverse(Math::translation(this->position) * rotate);
}

//------------------------------------------------------------------------------
/**
    The pitch and the yaw are found among the sign choices of the two angles the forward axis
    gives, for the same reason as in LookFrom. The pitch is clamped the way the drags clamp it
*/
void
Editor::EditorCamera::LookAt(const Math::vec3& from, const Math::vec3& at)
{
    const Math::vec3 offset = from - at;
    const float d = Math::length(offset);
    n_assert(d > 0.0f);
    const Math::vec3 want = offset * (1.0f / d);

    const float pitch = Math::clamp(Math::asin(Math::clamp(want.y, -1.0f, 1.0f)), Math::deg2rad(-89.0f), Math::deg2rad(89.0f));
    float bestX = this->rotx, bestY = this->roty, bestDot = -2.0f;
    for (int i = 0; i < 8; i++)
    {
        const float x = (i & 1) ? -pitch : pitch;
        const float y = std::atan2((i & 2) ? -want.x : want.x, (i & 4) ? -want.z : want.z);
        const float dot = Math::dot(ForwardOf(x, y), want);
        if (dot > bestDot)
        {
            bestDot = dot;
            bestX = x;
            bestY = y;
        }
    }

    this->rotx = bestX;
    this->roty = bestY;
    this->rotz = 0;
    this->forward = ForwardOf(bestX, bestY);
    this->distance = d;
    this->position = this->targetPosition = from;

    const Math::mat4 rotate = Math::rotationy(this->roty) * Math::rotationx(this->rotx);
    this->view = Math::inverse(Math::translation(this->position) * rotate);
}

//------------------------------------------------------------------------------
/**
    The camera turned to an away axis and an up axis, as the three angles Update builds its basis
    from. The pitch and the yaw are found the way LookAt finds them, among the sign choices the
    forward axis gives, so this agrees with Update whatever the rotation functions' conventions
    are, and the pitch clamps the way the drags do. The roll is then measured in that clamped
    basis: Update's rotate puts the strafe and the up rows at cos and -sin of the roll from the
    no-roll rows, so the roll is the turn from the base up to the asked-for one, in the plane the
    two span
*/
static void
AnglesOfBasis(const Math::vec3& away, const Math::vec3& up, float& rotx, float& roty, float& rotz)
{
    const Math::vec3 want = Math::normalize(away);

    const float pitch = Math::clamp(Math::asin(Math::clamp(want.y, -1.0f, 1.0f)), Math::deg2rad(-89.0f), Math::deg2rad(89.0f));
    float bestX = rotx, bestY = roty, bestDot = -2.0f;
    for (int i = 0; i < 8; i++)
    {
        const float x = (i & 1) ? -pitch : pitch;
        const float y = std::atan2((i & 2) ? -want.x : want.x, (i & 4) ? -want.z : want.z);
        const float dot = Math::dot(ForwardOf(x, y), want);
        if (dot > bestDot)
        {
            bestDot = dot;
            bestX = x;
            bestY = y;
        }
    }

    // The rows the pitch and the yaw produce, as Update extracts them
    const Math::mat4 mat = Math::rotationy(bestY) * Math::rotationx(bestX);
    const Math::vec3 baseStrafe(mat.m[0][0], mat.m[0][1], mat.m[0][2]);
    const Math::vec3 baseUp(mat.m[1][0], mat.m[1][1], mat.m[1][2]);
    const Math::vec3 forward(mat.m[2][0], mat.m[2][1], mat.m[2][2]);

    // The up the roll has to reach, squared against the look line. An up along the line cannot be
    // reached at all, and then the upright basis is as good as any
    Math::vec3 wantUp = Math::normalize(up);
    wantUp -= forward * Math::dot(wantUp, forward);
    if (Math::lengthsq(wantUp) < 0.0001f)
        wantUp = baseUp;
    else
        wantUp = Math::normalize(wantUp);

    rotx = bestX;
    roty = bestY;
    rotz = std::atan2(-Math::dot(wantUp, baseStrafe), Math::dot(wantUp, baseUp));
}

//------------------------------------------------------------------------------
/**
    The camera keeps its basis and its pivot offset, so moving the position moves the whole view
*/
void
Editor::EditorCamera::SetPosition(const Math::vec3& pos)
{
    const Math::vec3 delta = pos - this->position;
    this->position = pos;
    this->targetPosition += delta;

    const Math::mat4 rotate = Math::rotationz(this->rotz) * Math::rotationy(this->roty) * Math::rotationx(this->rotx);
    this->view = Math::inverse(Math::translation(this->position) * rotate);
}

//------------------------------------------------------------------------------
/**
    The position does not move, so the distance becomes the one to the point and the point the
    pivot. Where the pitch clamp bends the look line away from the point, the point stays and the
    camera does, and the target is set on the camera so the feedback loop has nothing to drag it by
*/
void
Editor::EditorCamera::TurnTo(const Math::vec3& at, const Math::vec3& up)
{
    // the camera's z axis points away from what it looks at
    const Math::vec3 offset = this->position - at;
    const float d = Math::length(offset);
    n_assert(d > 0.0f);

    AnglesOfBasis(offset * (1.0f / d), up, this->rotx, this->roty, this->rotz);

    this->forward = ForwardOf(this->rotx, this->roty);
    this->distance = Math::max(d, MinPivotDistance);
    this->targetPosition = this->position;

    const Math::mat4 rotate = Math::rotationz(this->rotz) * Math::rotationy(this->roty) * Math::rotationx(this->rotx);
    this->view = Math::inverse(Math::translation(this->position) * rotate);
}

//------------------------------------------------------------------------------
/**
    A turn along a direction keeps the distance, so the pivot becomes the point that distance along
    the new look line
*/
void
Editor::EditorCamera::TurnAlong(const Math::vec3& direction, const Math::vec3& up)
{
    n_assert(Math::lengthsq(direction) > 0.0f);
    const Math::vec3 want = Math::normalize(direction);

    AnglesOfBasis(-want, up, this->rotx, this->roty, this->rotz);

    this->forward = ForwardOf(this->rotx, this->roty);
    this->targetPosition = this->position + this->forward * this->distance;

    const Math::mat4 rotate = Math::rotationz(this->rotz) * Math::rotationy(this->roty) * Math::rotationx(this->rotx);
    this->view = Math::inverse(Math::translation(this->position) * rotate);
}

} // namespace Editor
