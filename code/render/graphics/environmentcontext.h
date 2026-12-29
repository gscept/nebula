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
    /// set a panorama to show as the sky, scaled by the sky light. The texture has to stay loaded. An invalid one shows the atmosphere
    static void SetSkyTexture(const CoreGraphics::TextureId texture);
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
    /// set whether bright light is tone mapped into the display's range. Without, the exposed colour is clipped at 1,
    /// as a renderer without a tone mapper (Unity's URP with it off) shows it
    static void SetToneMapping(const bool toneMapping);
    /// whether the light is tone mapped
    static bool GetToneMapping();

    /// an outline where the depth steps, drawn into the light before the exposure
    struct Outline
    {
        /// rgb, and in alpha how much of an edge pixel it covers. Alpha 0 draws no outline
        Math::vec4 color = Math::vec4(0.0f);
        /// how far, in pixels, depth steps are looked for
        float width = 1.5f;
        /// the step in inverse depth (1/m) to a neighbour where an edge starts
        float depthStart = 0.0003f;
        /// the step in inverse depth (1/m) where the edge is full
        float depthFull = 0.0024f;
    };
    /// set the outline
    static void SetOutline(const Outline& outline);
    /// the outline
    static const Outline& GetOutline();

    /// a distance fog, blended into the light by view depth before the exposure, like a forward shader's fog.
    /// Simpler than the volumetric height fog: one color, no light of its own
    enum class FogMode
    {
        None = 0,
        Linear = 1,         ///< from start, none, to end, full
        Exponential = 2,    ///< exp(-density * depth)
        Exponential2 = 3,   ///< exp(-(density * depth)^2)
    };
    struct DistanceFog
    {
        FogMode mode = FogMode::None;
        /// rgb, linear
        Math::vec4 color = Math::vec4(0.5f, 0.5f, 1.0f, 0.0f);
        float start = 200.0f;
        float end = 1000.0f;
        float density = 0.01f;
    };
    /// set the distance fog
    static void SetDistanceFog(const DistanceFog& fog);
    /// the distance fog
    static const DistanceFog& GetDistanceFog();
    /// set the number of global environment mips
    static void SetNumEnvironmentMips(const int mips);
};

} // namespace Graphics
