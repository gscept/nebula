//------------------------------------------------------------------------------
//  @file particlewidgets.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "graphicsfeature/editor/assets/particlewidgets.h"

#if WITH_NEBULA_EDITOR
#include "particles/emitterdesc.h"
#include "imgui.h"
#include <algorithm>

namespace GraphicsFeature
{

/// the height of a curve's canvas
static const float CurveCanvasHeight = 110.0f;
/// how near the mouse has to be to a key to take it, in pixels
static const float KeyPickRadius = 6.0f;

//------------------------------------------------------------------------------
/**
*/
bool
ParticleRangeField(const char* label, Render::ParticleRange& range, float speed, float min, float max, const char* format)
{
    float low = range.min();
    float high = range.max();
    const bool changed = ImGui::DragFloatRange2(label, &low, &high, speed, min, max, format, format, ImGuiSliderFlags_AlwaysClamp);
    if (changed)
    {
        range.mutate_min(low);
        range.mutate_max(high);
    }
    return changed;
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleSizeField(const char* label, Render::ParticleRange2& range, bool uniform)
{
    float width[2] = { range.min().x(), range.max().x() };
    float height[2] = { range.min().y(), range.max().y() };
    ImGui::PushID(label);
    bool changed = ImGui::DragFloatRange2("width", &width[0], &width[1], 0.01f, 0.0f, 1000.0f, "%.3f", "%.3f", ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::DragFloatRange2("height", &height[0], &height[1], 0.01f, 0.0f, 1000.0f, "%.3f", "%.3f", ImGuiSliderFlags_AlwaysClamp);
    if (uniform)
    {
        ImGui::SetItemTooltip("Picked with the same random value as the width, so a wide sprite is also a tall one");
    }
    ImGui::PopID();
    if (changed)
    {
        range.mutable_min().mutate_x(width[0]);
        range.mutable_max().mutate_x(width[1]);
        range.mutable_min().mutate_y(height[0]);
        range.mutable_max().mutate_y(height[1]);
    }
    return changed;
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleColorField(const char* label, Render::ParticleColorRange& range)
{
    float low[4] = { range.min().x(), range.min().y(), range.min().z(), range.min().w() };
    float high[4] = { range.max().x(), range.max().y(), range.max().z(), range.max().w() };
    ImGui::PushID(label);
    bool changed = ImGui::ColorEdit4("from", low, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
    changed |= ImGui::ColorEdit4("to", high, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
    ImGui::PopID();
    if (changed)
    {
        range = Render::ParticleColorRange(Flat::Vec4(low[0], low[1], low[2], low[3]), Flat::Vec4(high[0], high[1], high[2], high[3]));
    }
    return changed;
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleVec3Field(const char* label, Math::vec3& value, float speed)
{
    float v[3] = { value.x, value.y, value.z };
    const bool changed = ImGui::DragFloat3(label, v, speed);
    if (changed)
    {
        value = Math::vec3(v[0], v[1], v[2]);
    }
    return changed;
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleVec2Field(const char* label, Math::vec2& value, float speed)
{
    float v[2] = { value.x, value.y };
    const bool changed = ImGui::DragFloat2(label, v, speed);
    if (changed)
    {
        value = Math::vec2(v[0], v[1]);
    }
    return changed;
}

//------------------------------------------------------------------------------
/**
    The canvas spans the keys and the default, with some room above and below
*/
static void
FitCurveView(const std::vector<Render::ParticleCurveKey>& keys, float defaultValue, ParticleCurveView& view)
{
    float low = defaultValue;
    float high = defaultValue;
    for (const Render::ParticleCurveKey& key : keys)
    {
        low = Math::min(low, key.value());
        high = Math::max(high, key.value());
    }
    low = Math::min(low, 0.0f);
    if (high - low < 0.001f)
    {
        high = low + 1.0f;
    }
    const float margin = (high - low) * 0.1f;
    view.low = low - margin;
    view.high = high + margin;
    view.fitted = true;
}

//------------------------------------------------------------------------------
/**
*/
bool
ParticleCurveField(const char* label, std::unique_ptr<Render::ParticleCurveT>& curve, float defaultValue, ParticleCurveView& view)
{
    bool changed = false;
    static const std::vector<Render::ParticleCurveKey> noKeys;
    const std::vector<Render::ParticleCurveKey>& keys = curve != nullptr ? curve->keys : noKeys;
    if (!view.fitted)
    {
        FitCurveView(keys, defaultValue, view);
    }
    if (view.selected >= (IndexT)keys.size())
    {
        view.selected = InvalidIndex;
    }

    ImGui::PushID(label);
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    if (ImGui::SmallButton("fit"))
    {
        FitCurveView(keys, defaultValue, view);
    }
    ImGui::SetItemTooltip("Fit the view to the curve");
    if (keys.empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("no keys, %.2f", defaultValue);
    }

    const float width = Math::max(ImGui::GetContentRegionAvail().x, 64.0f);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size(width, CurveCanvasHeight);
    ImGui::InvisibleButton("canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    const float span = Math::max(view.high - view.low, 0.0001f);
    auto toScreen = [&](float t, float v)
    {
        return ImVec2(origin.x + t * size.x, origin.y + (1.0f - (v - view.low) / span) * size.y);
    };
    auto toCurve = [&](const ImVec2& p, float& t, float& v)
    {
        t = Math::clamp((p.x - origin.x) / size.x, 0.0f, 1.0f);
        v = view.low + (1.0f - (p.y - origin.y) / size.y) * span;
    };

    // the background, the quarters of the time and the zero line
    drawList->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), ImGui::GetColorU32(ImGuiCol_FrameBg));
    for (int i = 1; i < 4; i++)
    {
        const float x = origin.x + size.x * float(i) * 0.25f;
        drawList->AddLine(ImVec2(x, origin.y), ImVec2(x, origin.y + size.y), ImGui::GetColorU32(ImGuiCol_Border));
    }
    if (view.low < 0.0f && view.high > 0.0f)
    {
        const float y = toScreen(0.0f, 0.0f).y;
        drawList->AddLine(ImVec2(origin.x, y), ImVec2(origin.x + size.x, y), ImGui::GetColorU32(ImGuiCol_Border), 1.5f);
    }
    drawList->AddText(ImVec2(origin.x + 3.0f, origin.y + 1.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled), Util::String::Sprintf("%.2f", view.high).AsCharPtr());
    drawList->AddText(ImVec2(origin.x + 3.0f, origin.y + size.y - ImGui::GetTextLineHeight() - 1.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled), Util::String::Sprintf("%.2f", view.low).AsCharPtr());

    // the curve as the runtime samples it
    drawList->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
    if (keys.empty())
    {
        const float y = toScreen(0.0f, defaultValue).y;
        for (float x = 0.0f; x < size.x; x += 8.0f)
        {
            drawList->AddLine(ImVec2(origin.x + x, y), ImVec2(origin.x + Math::min(x + 4.0f, size.x), y), ImGui::GetColorU32(ImGuiCol_PlotLines), 1.5f);
        }
    }
    else
    {
        static const int NumSegments = 96;
        ImVec2 previous = toScreen(0.0f, Particles::EvaluateCurve(keys.data(), (SizeT)keys.size(), 0.0f, defaultValue));
        for (int i = 1; i <= NumSegments; i++)
        {
            const float t = float(i) / float(NumSegments);
            const ImVec2 point = toScreen(t, Particles::EvaluateCurve(keys.data(), (SizeT)keys.size(), t, defaultValue));
            drawList->AddLine(previous, point, ImGui::GetColorU32(ImGuiCol_PlotLines), 2.0f);
            previous = point;
        }
    }

    // the key under the mouse
    IndexT hoveredKey = InvalidIndex;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    for (IndexT i = 0; i < (IndexT)keys.size(); i++)
    {
        const ImVec2 point = toScreen(keys[i].time(), keys[i].value());
        const float dx = point.x - mouse.x;
        const float dy = point.y - mouse.y;
        if (dx * dx + dy * dy <= KeyPickRadius * KeyPickRadius)
        {
            hoveredKey = i;
        }
        const bool selected = i == view.selected;
        drawList->AddCircleFilled(point, selected ? 5.0f : 4.0f, ImGui::GetColorU32(selected ? ImGuiCol_PlotLinesHovered : ImGuiCol_Text));
    }
    drawList->PopClipRect();
    drawList->AddRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), ImGui::GetColorU32(ImGuiCol_Border));

    // a key is taken where it is clicked and moved while it is dragged, between its neighbours
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        view.dragging = hoveredKey;
        if (hoveredKey != InvalidIndex)
        {
            view.selected = hoveredKey;
        }
    }
    if (!active)
    {
        view.dragging = InvalidIndex;
    }
    if (active && view.dragging != InvalidIndex && view.dragging < (IndexT)keys.size() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
    {
        float t, v;
        toCurve(mouse, t, v);
        const IndexT k = view.dragging;
        const float lowTime = k > 0 ? keys[k - 1].time() : 0.0f;
        const float highTime = k + 1 < (IndexT)keys.size() ? keys[k + 1].time() : 1.0f;
        curve->keys[k].mutate_time(Math::clamp(t, lowTime, highTime));
        curve->keys[k].mutate_value(v);
        changed = true;
    }

    // a double click on the canvas adds a key there
    if (hovered && hoveredKey == InvalidIndex && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        float t, v;
        toCurve(mouse, t, v);
        if (curve == nullptr)
        {
            curve = std::make_unique<Render::ParticleCurveT>();
        }
        auto at = std::find_if(curve->keys.begin(), curve->keys.end(), [t](const Render::ParticleCurveKey& key) { return key.time() > t; });
        at = curve->keys.insert(at, Render::ParticleCurveKey(t, v, 0.0f, 0.0f, Render::ParticleCurveInterp_Linear));
        view.selected = (IndexT)(at - curve->keys.begin());
        view.dragging = InvalidIndex;
        changed = true;
    }

    // a right click on a key picks how the curve goes on from it
    if (hovered && hoveredKey != InvalidIndex && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        view.selected = hoveredKey;
        ImGui::OpenPopup("key");
    }
    if (ImGui::BeginPopup("key"))
    {
        if (curve != nullptr && view.selected != InvalidIndex && view.selected < (IndexT)curve->keys.size())
        {
            Render::ParticleCurveKey& key = curve->keys[view.selected];
            static const char* const Names[] = { "Constant", "Linear", "Cubic" };
            for (int i = 0; i < 3; i++)
            {
                if (ImGui::MenuItem(Names[i], nullptr, key.interp() == (Render::ParticleCurveInterp)i))
                {
                    key.mutate_interp((Render::ParticleCurveInterp)i);
                    changed = true;
                }
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Flat tangents"))
            {
                key.mutate_in_tangent(0.0f);
                key.mutate_out_tangent(0.0f);
                changed = true;
            }
            if (ImGui::MenuItem("Delete"))
            {
                curve->keys.erase(curve->keys.begin() + view.selected);
                view.selected = InvalidIndex;
                changed = true;
            }
        }
        ImGui::EndPopup();
    }

    // the numbers of the key picked
    if (curve != nullptr && view.selected != InvalidIndex && view.selected < (IndexT)curve->keys.size())
    {
        Render::ParticleCurveKey& key = curve->keys[view.selected];
        const IndexT k = view.selected;
        const float lowTime = k > 0 ? curve->keys[k - 1].time() : 0.0f;
        const float highTime = k + 1 < (IndexT)curve->keys.size() ? curve->keys[k + 1].time() : 1.0f;
        float values[4] = { key.time(), key.value(), key.in_tangent(), key.out_tangent() };
        const float itemWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 3.0f) * 0.25f;
        ImGui::PushItemWidth(itemWidth);
        bool edited = ImGui::DragFloat("##time", &values[0], 0.005f, lowTime, highTime, "t %.3f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine();
        edited |= ImGui::DragFloat("##value", &values[1], 0.01f, 0.0f, 0.0f, "v %.3f");
        // the tangents shape a cubic segment, the one from this key and the one into it
        const bool cubicIn = k > 0 && curve->keys[k - 1].interp() == Render::ParticleCurveInterp_Cubic;
        const bool cubicOut = key.interp() == Render::ParticleCurveInterp_Cubic;
        ImGui::SameLine();
        ImGui::BeginDisabled(!cubicIn);
        edited |= ImGui::DragFloat("##in", &values[2], 0.01f, 0.0f, 0.0f, "in %.2f");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!cubicOut);
        edited |= ImGui::DragFloat("##out", &values[3], 0.01f, 0.0f, 0.0f, "out %.2f");
        ImGui::EndDisabled();
        ImGui::PopItemWidth();
        if (edited)
        {
            key.mutate_time(values[0]);
            key.mutate_value(values[1]);
            key.mutate_in_tangent(values[2]);
            key.mutate_out_tangent(values[3]);
            changed = true;
        }
    }
    else
    {
        ImGui::TextDisabled("Double click to add a key, right click a key for its shape");
    }

    ImGui::PopID();
    return changed;
}

//------------------------------------------------------------------------------
/**
    The bar is the color the curves make over life, on a checker so the alpha shows
*/
bool
ParticleColorCurvesField(
    const char* label,
    std::unique_ptr<Render::ParticleCurveT>& red,
    std::unique_ptr<Render::ParticleCurveT>& green,
    std::unique_ptr<Render::ParticleCurveT>& blue,
    std::unique_ptr<Render::ParticleCurveT>& alpha,
    ParticleCurveView views[4])
{
    bool changed = false;
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);

    std::unique_ptr<Render::ParticleCurveT>* curves[4] = { &red, &green, &blue, &alpha };
    const float width = Math::max(ImGui::GetContentRegionAvail().x, 64.0f);
    const float height = ImGui::GetFrameHeight();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, height));
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float cell = height * 0.5f;
    for (float x = 0.0f; x < width; x += cell)
    {
        for (int row = 0; row < 2; row++)
        {
            const bool dark = (int(x / cell) + row) % 2 == 0;
            drawList->AddRectFilled(ImVec2(origin.x + x, origin.y + row * cell), ImVec2(origin.x + Math::min(x + cell, width), origin.y + (row + 1) * cell), dark ? IM_COL32(90, 90, 90, 255) : IM_COL32(160, 160, 160, 255));
        }
    }
    static const int NumSteps = 64;
    for (int i = 0; i < NumSteps; i++)
    {
        const float t = (float(i) + 0.5f) / float(NumSteps);
        float c[4];
        for (int channel = 0; channel < 4; channel++)
        {
            const Render::ParticleCurveT* curve = curves[channel]->get();
            c[channel] = curve != nullptr ? Particles::EvaluateCurve(curve->keys.data(), (SizeT)curve->keys.size(), t, 1.0f) : 1.0f;
        }
        const ImU32 color = ImGui::GetColorU32(ImVec4(Math::saturate(c[0]), Math::saturate(c[1]), Math::saturate(c[2]), Math::saturate(c[3])));
        drawList->AddRectFilled(ImVec2(origin.x + width * float(i) / NumSteps, origin.y), ImVec2(origin.x + width * float(i + 1) / NumSteps, origin.y + height), color);
    }
    ImGui::SetItemTooltip("What the curves multiply the start color with over a particle's life");

    if (ImGui::BeginTabBar("channels"))
    {
        static const char* const Names[] = { "red", "green", "blue", "alpha" };
        for (int channel = 0; channel < 4; channel++)
        {
            if (ImGui::BeginTabItem(Names[channel]))
            {
                changed |= ParticleCurveField(Names[channel], *curves[channel], 1.0f, views[channel]);
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }
    ImGui::PopID();
    return changed;
}

} // namespace GraphicsFeature
#endif // WITH_NEBULA_EDITOR
