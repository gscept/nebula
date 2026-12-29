//------------------------------------------------------------------------------
//  environmentcontext.cc
//  (C) 2018-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "environmentcontext.h"
#include "graphicsserver.h"
#include "lighting/lightcontext.h"
#include "graphics/cameracontext.h"
#include "models/modelcontext.h"
#include "coregraphics/meshresource.h"
#include "visibility/visibilitycontext.h"
#include "resources/resourceserver.h"
#include "core/cvar.h"
#include "io/path.h"

#include "graphics/globalconstants.h"

#include "imgui.h"


namespace Graphics
{

struct
{
    Graphics::GraphicsEntityId skyBoxEntity;
    Graphics::GraphicsEntityId sunEntity;
    Math::vec4 bloomColor;
    float bloomIntensity;
    float maxEyeLuminance;
    float exposure;
    bool filmicToneMapping;
    bool toneMapping;
    EnvironmentContext::Outline outline;
    EnvironmentContext::DistanceFog fog;
    int numGlobalEnvironmentMips;
    float saturation;
    float fadeValue;

    float skyTurbidity;
    Math::vec3 skyLight;
    CoreGraphics::TextureId skyTexture = CoreGraphics::InvalidTextureId;

    CoreGraphics::TextureId defaultEnvironmentMap;
    CoreGraphics::TextureId defaultIrradianceMap;

    Core::CVar* r_show_env_params;
} envState;

__ImplementPluginContext(EnvironmentContext);

//------------------------------------------------------------------------------
/**
*/
void 
EnvironmentContext::Create(const Graphics::GraphicsEntityId sun)
{
    Graphics::GraphicsServer::Instance()->RegisterGraphicsContext(&__bundle, &__state);
    envState.sunEntity = sun;

    envState.skyBoxEntity = Graphics::CreateEntity();
    Graphics::RegisterEntity<Models::ModelContext, Visibility::ObservableContext>(envState.skyBoxEntity);

    // Create skybox material
    const Materials::MaterialId skyboxMaterial = Materials::CreateMaterial(&MaterialTemplatesGPULang::base::__Skybox.entry, "Skybox");

    // Create default skybox
    const CoreGraphics::MeshResourceId boxMesh = Resources::CreateResource("system:box:msh"_path, "environment", nullptr, nullptr, { .immediate = true, .stream = false });
    Models::ModelContext::Setup(envState.skyBoxEntity, Math::mat4(), skyboxMaterial, CoreGraphics::MeshResourceGetMesh(boxMesh, 0), 0, Graphics::ALL_STAGE_MASK);
    Models::ModelContext::SetAlwaysVisible(envState.skyBoxEntity);
    Visibility::ObservableContext::Setup(envState.skyBoxEntity, Visibility::VisibilityEntityType::Model);

    envState.bloomColor = Math::vec4(1.0f);
    envState.bloomIntensity = 0.65f;
    envState.maxEyeLuminance = 2.5f;
    envState.exposure = 0.0f;
    envState.filmicToneMapping = false;
    envState.toneMapping = true;
    envState.fog = EnvironmentContext::DistanceFog();
    envState.numGlobalEnvironmentMips = 10;
    envState.saturation = 1.0f;
    envState.fadeValue = 1.0f;
    envState.skyTurbidity = 2.0f;
    envState.skyLight = Math::vec3(0.0f);

    // Get rid of these, we have a procedural sky so irradiance can be precomputed as a SH, and the reflection can be reduced each frame
    envState.defaultEnvironmentMap = Resources::CreateResource("systex:sky_refl.dds"_atm, "system"_atm,
        [](const Resources::ResourceId id)
        {
            envState.defaultEnvironmentMap = id;
        }, nullptr, { .stream = false });

    envState.defaultIrradianceMap = Resources::CreateResource("systex:sky_irr.dds"_atm, "system"_atm,
        [](const Resources::ResourceId id)
        {
            envState.defaultIrradianceMap = id;
        }, nullptr, { .stream = false });

    envState.r_show_env_params = Core::CVarCreate(Core::CVar_Int, "r_show_env_params", "0", "Show/hide environment parameters debug ui");
}

//------------------------------------------------------------------------------
/**
*/
Math::vec4
CalculateZenithLuminanceYxy(float t, float thetaS)
{
    float chi = (4.0 / 9.0 - t / 120.0) * (PI - 2.0 * thetaS);
    float Yz = (4.0453 * t - 4.9710) * Math::tan(chi) - 0.2155 * t + 2.4192;

    float theta2 = thetaS * thetaS;
    float theta3 = theta2 * thetaS;
    float T = t;
    float T2 = t * t;

    float xz =
        (0.00165 * theta3 - 0.00375 * theta2 + 0.00209 * thetaS + 0.0) * T2 +
        (-0.02903 * theta3 + 0.06377 * theta2 - 0.03202 * thetaS + 0.00394) * T +
        (0.11693 * theta3 - 0.21196 * theta2 + 0.06052 * thetaS + 0.25886);

    float yz =
        (0.00275 * theta3 - 0.00610 * theta2 + 0.00317 * thetaS + 0.0) * T2 +
        (-0.04214 * theta3 + 0.08970 * theta2 - 0.04153 * thetaS + 0.00516) * T +
        (0.15346 * theta3 - 0.26756 * theta2 + 0.06670 * thetaS + 0.26688);

    return Math::vec4(Yz, xz, yz, 0);
}

//------------------------------------------------------------------------------
/**
*/
void 
CalculatePerezDistribution(float t, Math::vec4& A, Math::vec4& B, Math::vec4& C, Math::vec4& D, Math::vec4& E)
{
    A = Math::vec4(0.1787f * t - 1.4630f, -0.0193f * t - 0.2592f, -0.0167f * t - 0.2608f, 0);
    B = Math::vec4(-0.3554f * t + 0.4275f, -0.0665f * t + 0.0008f, -0.0950f * t + 0.0092f, 0);
    C = Math::vec4(-0.0227f * t + 5.3251f, -0.0004f * t + 0.2125f, -0.0079f * t + 0.2102f, 0);
    D = Math::vec4(0.1206f * t - 2.5771f, -0.0641f * t - 0.8989f, -0.0441f * t - 1.6537f, 0);
    E = Math::vec4(-0.0670f * t + 0.3703f, -0.0033f * t + 0.0452f, -0.0109f * t + 0.0529f, 0);
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::OnBeforeFrame(const Graphics::FrameContext& ctx)
{
    Shared::PerTickParams::STRUCT tickParams = Graphics::GetTickParams();
    Math::mat4 transform = Lighting::LightContext::GetTransform(envState.sunEntity);
    Math::vec4 sunDir = -transform.z_axis();

    tickParams.RayleighFactor = 1.0f;
    tickParams.RayleighZenithLength = 615;
    tickParams.RefractiveIndex = 1.000317f;
    tickParams.DepolarizationFactor = 0.067f;
    tickParams.Molecules = 2.542e25;
    tickParams.MieV = 4.012f;
    tickParams.MieCoefficient = 0.00335f;
    tickParams.MieDirectionalG = 0.787f;
    tickParams.MieZenithLength = 500;
    tickParams.Turbidity = 1.25f;
    tickParams.SunIntensityFactor = 1111;
    tickParams.SunIntensityFalloff = 0.98f;
    tickParams.MieKCoefficient[0] = 0.686f;
    tickParams.MieKCoefficient[1] = 0.678f;
    tickParams.MieKCoefficient[2] = 0.666f;
    tickParams.PrimaryColors[0] = 6.8e-7;
    tickParams.PrimaryColors[1] = 5.5e-7;
    tickParams.PrimaryColors[2] = 4.5e-7;
    tickParams.SunDiscSize = 0.00758f;
    tickParams.TonemapWeight = 9.0f;
    tickParams.Lum = 1.0f;
    envState.skyLight.store(tickParams.SkyLight);
    tickParams.SkyTexture = Shared::NO_SKY_TEXTURE;
    if (envState.skyTexture != CoreGraphics::InvalidTextureId)
    {
        CoreGraphics::TextureIdLock _0(envState.skyTexture);
        tickParams.SkyTexture = CoreGraphics::TextureGetBindlessHandle(envState.skyTexture);
    }

    Math::mat4 cameraTransform = Graphics::CameraContext::GetView(Graphics::CameraContext::GetLODCameras()[0]);
    Math::mat4 temp;
    temp.position() = cameraTransform.position();
    temp.position().w = 1.0f;
    Models::ModelContext::SetTransform(envState.skyBoxEntity, temp);
    
    // update perez distribution coefficients to the shared constants
    Math::vec4 A, B, C, D, E, Z;
    CalculatePerezDistribution(envState.skyTurbidity, A, B, C, D, E);
    A.store(tickParams.A);
    B.store(tickParams.B);
    C.store(tickParams.C);
    D.store(tickParams.D);
    E.store(tickParams.E);

    float thetaS = Math::acos(Math::clamp(Math::dot3(sunDir, Math::vec4(0, 1, 0, 0)), -1.0f, 1.0f));
    Z = CalculateZenithLuminanceYxy(envState.skyTurbidity, thetaS);
    Z.store(tickParams.Z);

    // write parameters related to atmosphere
    envState.fog.color.store(tickParams.FogColor);
    envState.outline.color.store(tickParams.OutlineColor);
    tickParams.OutlineParams[0] = envState.outline.width;
    tickParams.OutlineParams[1] = envState.outline.depthStart;
    tickParams.OutlineParams[2] = Math::max(envState.outline.depthFull, envState.outline.depthStart + 1e-6f);
    tickParams.OutlineParams[3] = 0.0f;
    tickParams.FogDistances[0] = envState.fog.start;
    tickParams.FogDistances[1] = envState.fog.end;
    tickParams.FogDistances[2] = (float)envState.fog.mode;
    tickParams.FogDistances[3] = envState.fog.density;

    // bloom parameters
    envState.bloomColor.store3(tickParams.BloomColor);
    tickParams.BloomIntensity = envState.bloomIntensity;

    // eye adaptation parameters
    tickParams.MaxLuminance = envState.maxEyeLuminance;
    tickParams.ToneMapping = !envState.toneMapping ? 2 : (envState.filmicToneMapping ? 1 : 0);

    // global resource parameters
    CoreGraphics::TextureIdLock _1(envState.defaultEnvironmentMap);
    CoreGraphics::TextureIdLock _2(envState.defaultIrradianceMap);
    tickParams.EnvironmentMap = CoreGraphics::TextureGetBindlessHandle(envState.defaultEnvironmentMap);
    tickParams.IrradianceMap = CoreGraphics::TextureGetBindlessHandle(envState.defaultIrradianceMap);
    tickParams.NumEnvMips = envState.numGlobalEnvironmentMips;

    Math::vec4 balance(1.0f);
    balance.store(tickParams.Balance);
    tickParams.Saturation = envState.saturation;
    tickParams.FadeValue = envState.fadeValue;

    Graphics::UpdateTickParams(tickParams);
}

//------------------------------------------------------------------------------
/**
*/
void 
EnvironmentContext::RenderUI(const Graphics::FrameContext& ctx)
{
    int showUI = Core::CVarReadInt(envState.r_show_env_params);
    if (showUI)
    {
        float col[4];
        envState.fog.color.storeu(col);
        int fogMode = (int)envState.fog.mode;
        Shared::PerTickParams::STRUCT tickParams = Graphics::GetTickParams();
        if (ImGui::Begin("Environment Params"))
        {
            ImGui::SetWindowSize(ImVec2(240, 400), ImGuiCond_Once);
            ImGui::SliderFloat("Bloom Intensity", &envState.bloomIntensity, 0, 1.0f);
            ImGui::SliderFloat("Sky Turbidity", &envState.skyTurbidity, 2.0f, 15.0f);
            ImGui::Combo("Fog", &fogMode, "None\0Linear\0Exponential\0Exponential Squared\0");
            ImGui::InputFloat("Fog Start", &envState.fog.start, 0, 10000.0f);
            ImGui::InputFloat("Fog End", &envState.fog.end, 0, 10000.0f);
            ImGui::InputFloat("Fog Density", &envState.fog.density, 0.001f, 0.01f, "%.4f");
            ImGui::ColorEdit3("Fog Color", col);
            ImGui::SliderFloat("Max Luminance", &envState.maxEyeLuminance, 0, 100.0f);
            ImGui::SliderFloat("Exposure", &envState.exposure, 0, 10.0f);
            ImGui::SetItemTooltip("A fixed exposure, 0 adapts to the scene");
            ImGui::Checkbox("Tone Mapping", &envState.toneMapping);
            ImGui::SetItemTooltip("Off clips the exposed colour at 1");
            ImGui::Checkbox("Filmic Tone Mapping", &envState.filmicToneMapping);
            ImGui::SliderFloat("Color Saturation", &envState.saturation, 0, 1.0f);
            ImGui::SliderFloat("Fade Value", &envState.fadeValue, 0, 1.0f);
        }
        envState.fog.color.loadu(col);
        envState.fog.mode = (EnvironmentContext::FogMode)fogMode;
        Graphics::UpdateTickParams(tickParams);

        ImGui::End();
    }
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::SetSkyboxMaterial(const Materials::MaterialId mat)
{
    Models::ModelContext::ChangeMaterial(envState.skyBoxEntity, mat);
}

//------------------------------------------------------------------------------
/**
*/
void 
EnvironmentContext::SetFogColor(const Math::vec4& fogColor)
{
    envState.fog.color = fogColor;
}

//------------------------------------------------------------------------------
/**
*/
void 
EnvironmentContext::SetFogDistances(const float nearFog, const float farFog)
{
    envState.fog.start = nearFog;
    envState.fog.end = farFog;
}

//------------------------------------------------------------------------------
/**
*/
void 
EnvironmentContext::SetBloomColor(const Math::vec4& bloomColor)
{
    envState.bloomColor = bloomColor;
}

//------------------------------------------------------------------------------
/**
*/
void 
EnvironmentContext::SetBloomIntensity(const float intensity)
{
    envState.bloomIntensity = intensity;
}

//------------------------------------------------------------------------------
/**
*/
Math::vec4
EnvironmentContext::GetBloomColor()
{
    return envState.bloomColor;
}

//------------------------------------------------------------------------------
/**
*/
float
EnvironmentContext::GetBloomIntensity()
{
    return envState.bloomIntensity;
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::SetSkyLight(const Math::vec3& scale)
{
    envState.skyLight = scale;
}

//------------------------------------------------------------------------------
/**
*/
Math::vec3
EnvironmentContext::GetSkyLight()
{
    return envState.skyLight;
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::SetSkyTexture(const CoreGraphics::TextureId texture)
{
    envState.skyTexture = texture;
}

//------------------------------------------------------------------------------
/**
*/
void 
EnvironmentContext::SetMaxLuminance(const float maxLuminance)
{
    envState.maxEyeLuminance = maxLuminance;
}

//------------------------------------------------------------------------------
/**
*/
float
EnvironmentContext::GetMaxLuminance()
{
    return envState.maxEyeLuminance;
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::SetExposure(const float exposure)
{
    n_assert(exposure >= 0.0f);
    envState.exposure = exposure;
}

//------------------------------------------------------------------------------
/**
*/
float
EnvironmentContext::GetExposure()
{
    return envState.exposure;
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::SetFilmicToneMapping(const bool filmic)
{
    envState.filmicToneMapping = filmic;
}

//------------------------------------------------------------------------------
/**
*/
bool
EnvironmentContext::GetFilmicToneMapping()
{
    return envState.filmicToneMapping;
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::SetToneMapping(const bool toneMapping)
{
    envState.toneMapping = toneMapping;
}

//------------------------------------------------------------------------------
/**
*/
bool
EnvironmentContext::GetToneMapping()
{
    return envState.toneMapping;
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::SetOutline(const Outline& outline)
{
    envState.outline = outline;
}

//------------------------------------------------------------------------------
/**
*/
const EnvironmentContext::Outline&
EnvironmentContext::GetOutline()
{
    return envState.outline;
}

//------------------------------------------------------------------------------
/**
*/
void
EnvironmentContext::SetDistanceFog(const DistanceFog& fog)
{
    envState.fog = fog;
}

//------------------------------------------------------------------------------
/**
*/
const EnvironmentContext::DistanceFog&
EnvironmentContext::GetDistanceFog()
{
    return envState.fog;
}

//------------------------------------------------------------------------------
/**
*/
void 
EnvironmentContext::SetNumEnvironmentMips(const int mips)
{
    envState.numGlobalEnvironmentMips = mips;
}

} // namespace Graphics
