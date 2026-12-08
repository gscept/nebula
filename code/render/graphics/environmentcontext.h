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
    /// the maximum allowed luminance by the eye adaptation
    static float GetMaxLuminance();
    /// set a fixed exposure, what the scene's light is multiplied with before tone mapping. 0 adapts to the scene
    static void SetExposure(const float exposure);
    /// the fixed exposure, 0 when the eye adapts
    static float GetExposure();
    /// tone map with a filmic curve per channel, which burns bright colours to white, rather than compressing the luminance
    static void SetFilmicToneMapping(const bool filmic);
    /// whether the tone mapping is filmic
    static bool GetFilmicToneMapping();
    /// set the number of global environment mips
    static void SetNumEnvironmentMips(const int mips);
};

} // namespace Graphics
