//------------------------------------------------------------------------------
//  @file emitterdesc.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "particles/emitterdesc.h"
#include "particles/particle.h"
#include "math/scalar.h"

namespace Particles
{

//------------------------------------------------------------------------------
/**
    Keys are in time order. Before the first key and after the last the curve keeps their value.
    A segment is shaped by the key it starts at: held, a straight line, or a cubic Hermite curve
    through the start key's out tangent and the end key's in tangent.
*/
float
EvaluateCurve(const Render::ParticleCurveKey* keys, SizeT numKeys, float t, float defaultValue)
{
    if (numKeys == 0)
    {
        return defaultValue;
    }
    if (t <= keys[0].time())
    {
        return keys[0].value();
    }
    if (t >= keys[numKeys - 1].time())
    {
        return keys[numKeys - 1].value();
    }

    IndexT i = 0;
    while (keys[i + 1].time() < t)
    {
        i++;
    }
    const Render::ParticleCurveKey& a = keys[i];
    const Render::ParticleCurveKey& b = keys[i + 1];
    const float span = b.time() - a.time();
    if (span <= N_TINY)
    {
        return b.value();
    }
    const float s = (t - a.time()) / span;
    switch (a.interp())
    {
        case Render::ParticleCurveInterp_Constant:
            return a.value();
        case Render::ParticleCurveInterp_Linear:
            return Math::lerp(a.value(), b.value(), s);
        case Render::ParticleCurveInterp_Cubic:
        {
            const float s2 = s * s;
            const float s3 = s2 * s;
            const float h00 = 2.0f * s3 - 3.0f * s2 + 1.0f;
            const float h10 = s3 - 2.0f * s2 + s;
            const float h01 = -2.0f * s3 + 3.0f * s2;
            const float h11 = s3 - s2;
            return h00 * a.value() + h10 * span * a.out_tangent() + h01 * b.value() + h11 * span * b.in_tangent();
        }
        default:
            n_error("EvaluateCurve: unknown interpolation %d", (int)a.interp());
            return defaultValue;
    }
}

//------------------------------------------------------------------------------
/**
*/
static void
SampleCurve(const Render::ParticleCurve* curve, float defaultValue, float* out, SizeT stride)
{
    const Render::ParticleCurveKey* keys = nullptr;
    SizeT numKeys = 0;
    if (curve != nullptr && curve->keys() != nullptr)
    {
        // the keys are structs, laid out one after the other
        keys = curve->keys()->size() > 0 ? curve->keys()->Get(0) : nullptr;
        numKeys = curve->keys()->size();
    }
    for (IndexT i = 0; i < NumCurveSamples; i++)
    {
        const float t = float(i) / float(NumCurveSamples - 1);
        out[i * stride] = EvaluateCurve(keys, numKeys, t, defaultValue);
    }
}

//------------------------------------------------------------------------------
/**
*/
static bool
HasKeys(const Render::ParticleCurve* curve)
{
    return curve != nullptr && curve->keys() != nullptr && curve->keys()->size() > 0;
}

//------------------------------------------------------------------------------
/**
*/
static ValueRange
Range(const Render::ParticleRange* range, float scale = 1.0f)
{
    ValueRange ret;
    if (range != nullptr)
    {
        ret.min = range->min() * scale;
        ret.max = range->max() * scale;
    }
    return ret;
}

//------------------------------------------------------------------------------
/**
*/
static Math::vec3
Vec3(const Flat::Vec3* v, const Math::vec3& defaultValue)
{
    return v != nullptr ? Math::vec3(v->x(), v->y(), v->z()) : defaultValue;
}

//------------------------------------------------------------------------------
/**
*/
static Math::vec3
Direction(const Flat::Vec3* v, const Math::vec3& defaultValue)
{
    Math::vec3 dir = Vec3(v, defaultValue);
    return Math::length(dir) > N_TINY ? Math::normalize(dir) : defaultValue;
}

//------------------------------------------------------------------------------
/**
*/
void
EmitterDescSetup(EmitterDesc& desc, const Render::ParticleEmitter* emitter)
{
    desc = EmitterDesc();

    desc.duration = Math::max(emitter->duration(), 0.001f);
    desc.startDelay = Math::max(emitter->start_delay(), 0.0f);
    desc.prewarm = Math::max(emitter->prewarm(), 0.0f);
    desc.looping = emitter->looping();

    desc.spawnRate.Resize(NumCurveSamples);
    SampleCurve(emitter->spawn_rate(), 0.0f, desc.spawnRate.Begin(), 1);
    float maxRate = 0.0f;
    for (IndexT i = 0; i < NumCurveSamples; i++)
    {
        desc.spawnRate[i] = Math::max(desc.spawnRate[i], 0.0f);
        maxRate = Math::max(maxRate, desc.spawnRate[i]);
    }
    SizeT maxBurst = 0;
    if (emitter->bursts() != nullptr)
    {
        for (const Render::ParticleBurst* burst : *emitter->bursts())
        {
            EmitterBurst b;
            b.time = burst->time();
            b.countMin = Math::min(burst->count_min(), burst->count_max());
            b.countMax = Math::max(burst->count_min(), burst->count_max());
            desc.bursts.Append(b);
            maxBurst += b.countMax;
        }
        desc.bursts.SortWithFunc([](const EmitterBurst& a, const EmitterBurst& b) { return a.time < b.time; });
    }

    desc.shape = emitter->shape();
    desc.shapeSize = Vec3(emitter->shape_size(), Math::vec3(1.0f));
    desc.surfaceOnly = emitter->surface_only();

    desc.lifetime = Range(emitter->lifetime());
    desc.lifetime.min = Math::max(desc.lifetime.min, 0.001f);
    desc.lifetime.max = Math::max(desc.lifetime.max, desc.lifetime.min);
    if (emitter->size() != nullptr)
    {
        desc.sizeMin = Math::vec2(emitter->size()->min().x(), emitter->size()->min().y());
        desc.sizeMax = Math::vec2(emitter->size()->max().x(), emitter->size()->max().y());
    }
    desc.uniformSize = emitter->uniform_size();
    desc.rotationStart = Range(emitter->rotation_start(), Math::deg2rad(1.0f));
    desc.rotationRate = Range(emitter->rotation_rate(), Math::deg2rad(1.0f));
    desc.mass = Range(emitter->mass());
    if (desc.mass.min <= 0.0f && desc.mass.max <= 0.0f)
    {
        desc.mass.min = desc.mass.max = 1.0f;
    }
    desc.mass.min = Math::max(desc.mass.min, 0.001f);
    desc.mass.max = Math::max(desc.mass.max, desc.mass.min);
    if (emitter->color() != nullptr)
    {
        const Flat::Vec4& lo = emitter->color()->min();
        const Flat::Vec4& hi = emitter->color()->max();
        desc.colorMin = Math::vec4(lo.x(), lo.y(), lo.z(), lo.w());
        desc.colorMax = Math::vec4(hi.x(), hi.y(), hi.z(), hi.w());
    }

    desc.velocityMode = emitter->velocity_mode();
    desc.speed = Range(emitter->speed());
    desc.velocityAxis = Direction(emitter->velocity_axis(), Math::vec3(0.0f, 1.0f, 0.0f));
    desc.coneAngle = Math::deg2rad(Math::clamp(emitter->cone_angle(), 0.0f, 180.0f));
    desc.spread = Range(emitter->spread(), Math::deg2rad(1.0f));
    desc.velocityMin = Vec3(emitter->velocity_min(), Math::vec3(0.0f));
    desc.velocityMax = Vec3(emitter->velocity_max(), Math::vec3(0.0f));
    desc.inheritVelocity = emitter->inherit_velocity();
    desc.shapeVelocity = emitter->shape_velocity();

    desc.gravity = Vec3(emitter->gravity(), Math::vec3(0.0f));
    desc.wind = Vec3(emitter->wind(), Math::vec3(0.0f));
    desc.drag = Math::max(emitter->drag(), 0.0f);
    desc.noiseStrength = emitter->noise_strength();
    desc.noiseFrequency = emitter->noise_frequency();
    desc.vortexAxis = Direction(emitter->vortex_axis(), Math::vec3(0.0f, 1.0f, 0.0f));
    desc.vortexStrength = emitter->vortex_strength();
    desc.attractor = Vec3(emitter->attractor(), Math::vec3(0.0f));
    desc.attractorStrength = emitter->attractor_strength();

    desc.overLife.Resize(NumCurveSamples * NumOverLifeChannels);
    float* rows = desc.overLife.Begin();
    SampleCurve(emitter->red_over_life(), 1.0f, rows + OverLife_Red, NumOverLifeChannels);
    SampleCurve(emitter->green_over_life(), 1.0f, rows + OverLife_Green, NumOverLifeChannels);
    SampleCurve(emitter->blue_over_life(), 1.0f, rows + OverLife_Blue, NumOverLifeChannels);
    SampleCurve(emitter->alpha_over_life(), 1.0f, rows + OverLife_Alpha, NumOverLifeChannels);
    SampleCurve(emitter->size_x_over_life(), 1.0f, rows + OverLife_SizeX, NumOverLifeChannels);
    SampleCurve(HasKeys(emitter->size_y_over_life()) ? emitter->size_y_over_life() : emitter->size_x_over_life(), 1.0f, rows + OverLife_SizeY, NumOverLifeChannels);
    SampleCurve(emitter->velocity_over_life(), 1.0f, rows + OverLife_Velocity, NumOverLifeChannels);
    SampleCurve(emitter->rotation_rate_over_life(), 1.0f, rows + OverLife_RotationRate, NumOverLifeChannels);
    SampleCurve(emitter->subuv_frame_over_life(), 0.0f, rows + OverLife_Frame, NumOverLifeChannels);
    if (!HasKeys(emitter->subuv_frame_over_life()))
    {
        for (IndexT i = 0; i < NumCurveSamples; i++)
        {
            rows[i * NumOverLifeChannels + OverLife_Frame] = float(i) / float(NumCurveSamples - 1);
        }
    }
    if (emitter->size_by_speed() != nullptr)
    {
        desc.sizeBySpeed = Math::vec2(emitter->size_by_speed()->x(), emitter->size_by_speed()->y());
    }
    if (emitter->size_by_speed_max() != nullptr)
    {
        desc.sizeBySpeedMax = Math::vec2(emitter->size_by_speed_max()->x(), emitter->size_by_speed_max()->y());
    }

    desc.facing = emitter->facing();
    desc.facingAxis = Direction(emitter->facing_axis(), Math::vec3(0.0f, 1.0f, 0.0f));
    desc.stretch = Math::max(emitter->stretch(), 0.0f);
    desc.viewAngleFade = emitter->view_angle_fade();
    desc.depthFade = Math::max(emitter->depth_fade(), 0.0f);
    desc.renderOldestFirst = emitter->render_oldest_first();
    desc.subUVColumns = Math::max(emitter->subuv_columns(), 1u);
    desc.subUVRows = Math::max(emitter->subuv_rows(), 1u);
    desc.subUVMode = emitter->subuv_mode();
    desc.subUVFramesPerSecond = emitter->subuv_fps();
    desc.subUVBlend = emitter->subuv_blend();
    desc.alphaPower = Range(emitter->alpha_power());
    desc.alphaPower.min = Math::max(desc.alphaPower.min, 0.0f);
    desc.alphaPower.max = Math::max(desc.alphaPower.max, desc.alphaPower.min);
    desc.litAlbedo = emitter->lit_albedo();

    // as many as the highest rate keeps alive with the longest lifetime, and the bursts on top
    SizeT capacity = 1 + SizeT(Math::ceil(maxRate * desc.lifetime.max)) + maxBurst;
    if (emitter->max_particles() > 0)
    {
        capacity = Math::min(capacity, SizeT(emitter->max_particles()));
    }
    desc.capacity = Math::clamp(capacity, SizeT(1), SizeT(MaxNumRenderedParticles));
}

//------------------------------------------------------------------------------
/**
*/
void
EmitterDescOverLife(const EmitterDesc& desc, float relAge, float* out)
{
    // a value between rows is blended from both, so curves don't step from row to row
    const float pos = Math::clamp(relAge, 0.0f, 1.0f) * float(NumCurveSamples - 1);
    const IndexT row = Math::min(IndexT(pos), IndexT(NumCurveSamples - 2));
    const float blend = pos - float(row);
    const float* first = desc.overLife.Begin() + row * NumOverLifeChannels;
    const float* second = first + NumOverLifeChannels;
    for (IndexT i = 0; i < NumOverLifeChannels; i++)
    {
        out[i] = Math::lerp(first[i], second[i], blend);
    }
}

//------------------------------------------------------------------------------
/**
*/
float
EmitterDescSpawnRate(const EmitterDesc& desc, float relTime)
{
    const IndexT row = IndexT(Math::clamp(relTime, 0.0f, 1.0f) * float(NumCurveSamples - 1));
    return desc.spawnRate[row];
}

} // namespace Particles
