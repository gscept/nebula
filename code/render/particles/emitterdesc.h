#pragma once
//------------------------------------------------------------------------------
/**
    @struct Particles::EmitterDesc

    How an emitter of a particle effect behaves, made from the emitter in the effect's file. Angles
    are in radians here, and every curve is sampled into a table: the spawn rate over the emitter's
    duration, and what changes over a particle's life, interleaved per sample, so a particle step
    reads one row.

    The over life channels multiply what a particle started with. A curve without keys leaves the
    value as it is, except the frame, which then runs through all frames over the particle's life,
    and the height, which then follows the width.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "math/vec2.h"
#include "math/vec3.h"
#include "math/vec4.h"
#include "util/array.h"
#include "util/fixedarray.h"
// the math types the effect file's object API packs are declared here, before the effect file
#include "nflatbuffer/nebula_flat.h"
#include "flat/render/particleresource.h"

namespace Particles
{

/// the curves sampled per particle age, in the order of a row of the over life table
enum OverLifeChannel
{
    OverLife_Red = 0,
    OverLife_Green,
    OverLife_Blue,
    OverLife_Alpha,
    OverLife_SizeX,
    OverLife_SizeY,
    OverLife_Velocity,
    OverLife_RotationRate,
    OverLife_Frame,

    NumOverLifeChannels
};

/// samples per curve
static const SizeT NumCurveSamples = 128;

/// a value picked between two for each particle
struct ValueRange
{
    float min = 0.0f;
    float max = 0.0f;
};

/// particles emitted at once
struct EmitterBurst
{
    float time = 0.0f;
    uint countMin = 0;
    uint countMax = 0;
};

struct EmitterDesc
{
    // timing
    float duration = 1.0f;
    float startDelay = 0.0f;
    float prewarm = 0.0f;
    bool looping = true;

    // spawn
    /// particles per second over the duration, NumCurveSamples values
    Util::FixedArray<float> spawnRate;
    Util::Array<EmitterBurst> bursts;
    /// the most particles alive at once
    SizeT capacity = 1;

    // shape
    Render::ParticleShape shape = Render::ParticleShape_Point;
    Math::vec3 shapeSize = Math::vec3(1.0f);
    bool surfaceOnly = false;

    // what a particle starts with
    ValueRange lifetime;
    Math::vec2 sizeMin = Math::vec2(0.1f);
    Math::vec2 sizeMax = Math::vec2(0.1f);
    bool uniformSize = true;
    ValueRange rotationStart;
    ValueRange rotationRate;
    ValueRange mass;
    Math::vec4 colorMin = Math::vec4(1.0f);
    Math::vec4 colorMax = Math::vec4(1.0f);

    // velocity
    Render::ParticleVelocityMode velocityMode = Render::ParticleVelocityMode_Cone;
    ValueRange speed;
    Math::vec3 velocityAxis = Math::vec3(0.0f, 1.0f, 0.0f);
    float coneAngle = 0.0f;
    ValueRange spread;
    Math::vec3 velocityMin = Math::vec3(0.0f);
    Math::vec3 velocityMax = Math::vec3(0.0f);
    float inheritVelocity = 0.0f;
    /// the spawn point's offset from the shape's center times this is added to the start velocity
    float shapeVelocity = 0.0f;

    // forces
    Math::vec3 gravity = Math::vec3(0.0f);
    Math::vec3 wind = Math::vec3(0.0f);
    float drag = 0.0f;
    float noiseStrength = 0.0f;
    float noiseFrequency = 1.0f;
    Math::vec3 vortexAxis = Math::vec3(0.0f, 1.0f, 0.0f);
    float vortexStrength = 0.0f;
    Math::vec3 attractor = Math::vec3(0.0f);
    float attractorStrength = 0.0f;

    // over life
    /// NumCurveSamples rows of NumOverLifeChannels values
    Util::FixedArray<float> overLife;
    Math::vec2 sizeBySpeed = Math::vec2(0.0f);
    Math::vec2 sizeBySpeedMax = Math::vec2(0.0f);

    // rendering
    Render::ParticleFacing facing = Render::ParticleFacing_Camera;
    Math::vec3 facingAxis = Math::vec3(0.0f, 1.0f, 0.0f);
    float stretch = 0.0f;
    bool viewAngleFade = false;
    /// meters in front of the scene over which a sprite fades in, 0 doesn't fade
    float depthFade = 0.25f;
    bool renderOldestFirst = true;
    uint subUVColumns = 1;
    uint subUVRows = 1;
    Render::ParticleSubUVMode subUVMode = Render::ParticleSubUVMode_OverLife;
    float subUVFramesPerSecond = 0.0f;
    /// cross fade from a sprite's frame to the next instead of switching
    bool subUVBlend = false;
    /// each particle raises the texture's alpha to a power in this range, 0 to 0 leaves it
    ValueRange alphaPower;
    /// a lit sprite's color times its texture is an albedo within 0 to 1, its material's emissive is not added
    bool litAlbedo = false;
};

/// the value of a curve at t, the default when it has no keys
float EvaluateCurve(const Render::ParticleCurveKey* keys, SizeT numKeys, float t, float defaultValue);
/// make the description of an emitter in an effect file
void EmitterDescSetup(EmitterDesc& desc, const Render::ParticleEmitter* emitter);
/// the over life values for a particle's age, 0..1, between the table's rows, NumOverLifeChannels of them into out
void EmitterDescOverLife(const EmitterDesc& desc, float relAge, float* out);
/// the spawn rate at a time of the duration, 0..1
float EmitterDescSpawnRate(const EmitterDesc& desc, float relTime);

} // namespace Particles
