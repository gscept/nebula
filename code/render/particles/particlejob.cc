//------------------------------------------------------------------------------
//  particlejob.cc
//  (C) 2010 Radon Labs GmbH
//  (C) 2013-2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "jobs/jobs.h"
#include "math/scalar.h"
#include "math/vec2.h"
#include "math/vec4.h"
#include "particles/particle.h"
#include "particles/emitterdesc.h"

namespace Particles
{
using namespace Math;

//------------------------------------------------------------------------------
/**
    A value between -1 and 1 for a point of the integer lattice
*/
__forceinline float
LatticeValue(int x, int y, int z)
{
    uint h = uint(x) * 73856093u ^ uint(y) * 19349663u ^ uint(z) * 83492791u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return float(h & 0xFFFFFF) * (2.0f / float(0xFFFFFF)) - 1.0f;
}

//------------------------------------------------------------------------------
/**
    Smooth value noise, the lattice values blended with a smoothstep
*/
float
ValueNoise(float x, float y, float z)
{
    const float fx = floorf(x), fy = floorf(y), fz = floorf(z);
    const int ix = int(fx), iy = int(fy), iz = int(fz);
    float tx = x - fx, ty = y - fy, tz = z - fz;
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    tz = tz * tz * (3.0f - 2.0f * tz);
    const float x00 = Math::lerp(LatticeValue(ix, iy, iz), LatticeValue(ix + 1, iy, iz), tx);
    const float x10 = Math::lerp(LatticeValue(ix, iy + 1, iz), LatticeValue(ix + 1, iy + 1, iz), tx);
    const float x01 = Math::lerp(LatticeValue(ix, iy, iz + 1), LatticeValue(ix + 1, iy, iz + 1), tx);
    const float x11 = Math::lerp(LatticeValue(ix, iy + 1, iz + 1), LatticeValue(ix + 1, iy + 1, iz + 1), tx);
    return Math::lerp(Math::lerp(x00, x10, ty), Math::lerp(x01, x11, ty), tz);
}

//------------------------------------------------------------------------------
/**
    The texture coordinates of a frame of the sprite sheet
*/
__forceinline vec4
FrameCoordinates(const EmitterDesc& desc, float frame)
{
    const uint numFrames = desc.subUVColumns * desc.subUVRows;
    if (numFrames <= 1)
    {
        return vec4(0.0f, 0.0f, 1.0f, 1.0f);
    }
    int index = int(floorf(frame)) % int(numFrames);
    if (index < 0)
    {
        index += numFrames;
    }
    const float column = float(index % desc.subUVColumns);
    const float row = float(index / desc.subUVColumns);
    const float du = 1.0f / float(desc.subUVColumns);
    const float dv = 1.0f / float(desc.subUVRows);
    return vec4(column * du, row * dv, (column + 1.0f) * du, (row + 1.0f) * dv);
}

//------------------------------------------------------------------------------
/**
    The two frames a sprite cross fades between and how far it is from the first to the second.
    The shader makes the texture coordinates from the frame indices. Frames per second go round
    from the last frame to the first, a frame over life stays at the last.
*/
__forceinline vec4
BlendedFrames(const EmitterDesc& desc, float frame)
{
    const int numFrames = int(desc.subUVColumns * desc.subUVRows);
    const float first = floorf(frame);
    int index = int(first) % numFrames;
    if (index < 0)
    {
        index += numFrames;
    }
    int next = index + 1;
    if (next >= numFrames)
    {
        next = desc.subUVMode == Render::ParticleSubUVMode_FramesPerSecond ? 0 : index;
    }
    return vec4(float(index), float(next), frame - first, 0.0f);
}

//------------------------------------------------------------------------------
/**
    Move a particle on by a time step. A particle that reaches the end of its life is left dead,
    with its age, so the step after this one leaves it out too.
*/
void
ParticleStep(const ParticleJobUniformData* uniforms, const float stepTime, const Particle& in, Particle& out, ParticleJobSliceOutputData* sliceOutput)
{
    const EmitterDesc& desc = *uniforms->desc;
    Particle p = in;
    p.age += stepTime;
    p.relAge += stepTime * p.oneDivLifeTime;
    if (p.relAge >= 1.0f)
    {
        out = p;
        return;
    }
    ++sliceOutput->numLivingParticles;

    float row[NumOverLifeChannels];
    EmitterDescOverLife(desc, p.relAge, row);

    // gravity and drag towards the wind move every particle alike, the other forces are divided by its mass
    vec4 acceleration = vec4(desc.gravity, 0.0f);
    acceleration += (vec4(desc.wind, 0.0f) - p.velocity) * desc.drag;
    vec4 force(0.0f);
    if (desc.noiseStrength != 0.0f)
    {
        const float f = desc.noiseFrequency;
        const float t = uniforms->time * 0.5f;
        const float x = p.position.x * f, y = p.position.y * f, z = p.position.z * f;
        force += vec4(
            ValueNoise(x + t, y, z),
            ValueNoise(x + 31.7f, y + t, z),
            ValueNoise(x, y + 57.3f, z + t),
            0.0f) * desc.noiseStrength;
    }
    if (desc.vortexStrength != 0.0f)
    {
        const vec4 offset = p.position - uniforms->vortexCenter;
        force += vec4(cross(xyz(uniforms->vortexAxis), xyz(offset)), 0.0f) * desc.vortexStrength;
    }
    if (desc.attractorStrength != 0.0f)
    {
        const vec4 toAttractor = uniforms->attractor - p.position;
        const float distance = length3(toAttractor);
        if (distance > 0.0001f)
        {
            force += toAttractor * (desc.attractorStrength / distance);
        }
    }
    acceleration += force * (1.0f / p.mass);
    acceleration.w = 0.0f;

    p.velocity += acceleration * stepTime;
    p.velocity.w = 0.0f;
    const vec4 movement = p.velocity * row[OverLife_Velocity];
    p.position += movement * stepTime;

    if (desc.facing == Render::ParticleFacing_Velocity)
    {
        // the sprite runs from behind the particle to it, a short way when it is not stretched
        const float speed = length3(movement);
        if (desc.stretch > 0.0f)
        {
            p.stretchPosition = p.position - movement * desc.stretch;
        }
        else if (speed > N_TINY)
        {
            p.stretchPosition = p.position - movement * (0.001f / speed);
        }
        else
        {
            p.stretchPosition = p.position - vec4(0.0f, 0.001f, 0.0f, 0.0f);
        }
    }
    else
    {
        p.stretchPosition = p.position;
    }

    p.rotation += p.rotationRate * row[OverLife_RotationRate] * stepTime;
    p.color = vec4(
        p.startColor.x * row[OverLife_Red],
        p.startColor.y * row[OverLife_Green],
        p.startColor.z * row[OverLife_Blue],
        // the alpha may go past 1, the shaders clamp it once the texture's alpha has scaled it
        Math::max(p.startColor.w * row[OverLife_Alpha], 0.0f));

    p.sizeX = p.startSizeX * row[OverLife_SizeX];
    p.sizeY = p.startSizeY * row[OverLife_SizeY];
    if (desc.sizeBySpeed.x > 0.0f || desc.sizeBySpeed.y > 0.0f)
    {
        const float speed = length3(p.velocity);
        float scaleX = 1.0f + speed * desc.sizeBySpeed.x;
        float scaleY = 1.0f + speed * desc.sizeBySpeed.y;
        if (desc.sizeBySpeedMax.x > 0.0f)
        {
            scaleX = Math::min(scaleX, desc.sizeBySpeedMax.x);
        }
        if (desc.sizeBySpeedMax.y > 0.0f)
        {
            scaleY = Math::min(scaleY, desc.sizeBySpeedMax.y);
        }
        p.sizeX *= scaleX;
        p.sizeY *= scaleY;
    }

    float frame = p.startFrame;
    if (desc.subUVMode == Render::ParticleSubUVMode_OverLife)
    {
        frame = Math::min(row[OverLife_Frame], 0.9999f) * float(desc.subUVColumns * desc.subUVRows);
    }
    else if (desc.subUVMode == Render::ParticleSubUVMode_FramesPerSecond)
    {
        frame = p.startFrame + p.age * desc.subUVFramesPerSecond;
    }
    if (desc.subUVBlend && desc.subUVMode != Render::ParticleSubUVMode_Random && desc.subUVColumns * desc.subUVRows > 1)
    {
        p.uvMinMax = BlendedFrames(desc, frame);
    }
    else
    {
        p.uvMinMax = FrameCoordinates(desc, frame);
    }

    const float extent = Math::max(p.sizeX, p.sizeY);
    sliceOutput->bbox.extend(Math::bbox(p.position, Math::vector(extent)));
    if (desc.facing == Render::ParticleFacing_Velocity)
    {
        sliceOutput->bbox.extend(Math::bbox(p.stretchPosition, Math::vector(extent)));
    }
    out = p;
}

//------------------------------------------------------------------------------
/**
    Step every particle and gather the ones left to draw
*/
void
JobStep(const ParticleJobUniformData* uniforms, const float stepTime, unsigned int numParticles,
             const Particle* particles_input, Particle* particles_output, Particle* livingParticles,
             ParticleJobSliceOutputData* sliceOutput)
{
    unsigned int inputIndex;
    unsigned int renderIndex = 0;
    sliceOutput->bbox.begin_extend();
    for (inputIndex = 0; inputIndex < numParticles; inputIndex++)
    {
        const Particle& in = particles_input[inputIndex];
        Particle& out = particles_output[inputIndex];
        ParticleStep(uniforms, stepTime, in, out, sliceOutput);

        if (out.relAge < 1.0f && out.color.w > 0.001f)
        {
            livingParticles[renderIndex++] = out;
            sliceOutput->numParticlesToRender++;
        }
    }
    sliceOutput->bbox.end_extend();
}

} // namespace Particles
