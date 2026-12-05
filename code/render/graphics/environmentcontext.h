#pragma once
//------------------------------------------------------------------------------
/**
    @class Graphics::EnvironmentContext

    The environment context deals with anything related to the sky and atmosphere effects

    @copyright
    (C) 2018-2020 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "graphicscontext.h"
namespace Graphics
{

class EnvironmentContext : public GraphicsContext
{
    __DeclarePluginContext();
public:

    /// create context
    static void Create(const Graphics::GraphicsEntityId sun);
    /// update shader server tick params per frame
    static void OnBeforeFrame(const Graphics::FrameContext& ctx);
    /// render IMGUI
    static void RenderUI(const Graphics::FrameContext& ctx);

    /// Set new material for the skybox
    static void SetSkyboxMaterial(const Materials::MaterialId mat);

    /// set the fog color
    static void SetFogColor(const Math::vec4& fogColor);
    /// set the fog distances
    static void SetFogDistances(const float nearFog, const float farFog);
    /// set the bloom color filter
    static void SetBloomColor(const Math::vec4& bloomColor);
    /// current bloom color filter
    static Math::vec4 GetBloomColor();
    /// Set intensity of bloom effect
    static void SetBloomIntensity(const float intensity);
    /// current bloom intensity
    static float GetBloomIntensity();
    /// set the scale of the ambient light and reflections from the sky, there are none by default
    static void SetSkyLight(const Math::vec3& scale);
    /// current scale of the ambient light
    static Math::vec3 GetSkyLight();
    /// set the maximum allowed luminance by the eye adaptation
    static void SetMaxLuminance(const float maxLuminance);
    /// set the number of global environment mips
    static void SetNumEnvironmentMips(const int mips);
};

} // namespace Graphics
