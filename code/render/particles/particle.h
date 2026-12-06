#pragma once
//------------------------------------------------------------------------------
/**
    @class Particles::Particle

    The state of one particle, and what the particle step job is given.

    A particle keeps what it started with, its color, size and rotation rate, and what it is now,
    the start multiplied by the emitter's over life curves at its age. Positions and velocities are
    in world space.

    !! NOTE: this header is also included from job particlejob.cc, so only
    !! job-compliant headers can be included here

    @copyright
    (C) 2008 Radon Labs GmbH
    (C) 2013-2026 Individual contributors, see AUTHORS file
*/
#include "math/vec4.h"
#include "math/mat4.h"
#include "math/bbox.h"
#include "threading/interlocked.h"
#include "threading/event.h"

//------------------------------------------------------------------------------
namespace Particles
{
    static const SizeT MaxNumRenderedParticles = 65535;

    struct EmitterDesc;

    struct Particle
    {
        Math::vec4 position;
        /// where a velocity facing sprite starts, behind the position
        Math::vec4 stretchPosition;
        Math::vec4 velocity;
        /// the sprite sheet frame: u and v of the top left, then of the bottom right
        Math::vec4 uvMinMax;
        Math::vec4 color;
        Math::vec4 startColor;
        float startSizeX;
        float startSizeY;
        float sizeX;
        float sizeY;
        /// radians
        float rotation;
        /// radians per second
        float rotationRate;
        float mass;
        float oneDivLifeTime;
        /// between 0 and 1, the particle is dead when it reaches 1
        float relAge;
        /// seconds
        float age;
        /// the frame a random or timed sprite sheet starts at
        float startFrame;
        /// differs per particle, for the vertex shader
        float particleId;
    };

    /// what a particle step needs of its emitter, in world space
    struct ParticleJobUniformData
    {
        const EmitterDesc* desc = nullptr;
        /// the attractor point and the vortex's axis and center
        Math::vec4 attractor;
        Math::vec4 vortexAxis;
        Math::vec4 vortexCenter;
        /// seconds since the effect started, moves the noise
        float time = 0.0f;
    };

    /// what a step leaves for drawing
    struct ParticleJobSliceOutputData
    {
        Math::bbox bbox;
        unsigned int numLivingParticles;
        unsigned int numParticlesToRender;
    };

} // namespace Particles
//------------------------------------------------------------------------------
