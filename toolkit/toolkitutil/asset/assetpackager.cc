//------------------------------------------------------------------------------
//  assetpackager.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "assetpackager.h"
#include "io/ioserver.h"
#include "io/xmlwriter.h"
#include "toolkitutil/converters/binaryxmlconverter.h"
#include "toolkitutil/model/binarymodelwriter.h"

#include "nflatbuffer/flatbufferinterface.h"
#include "nflatbuffer/nebula_flat.h"
#include "flat/audio.h"
#include "flat/mesh.h"
#include "flat/model.h"
#include "flat/material.h"
#include "flat/skeleton.h"
#include "flat/particle.h"
#include "flat/anim.h"
#include "coreanimation/naxfileformatstructs.h"
#include "coreanimation/curvetype.h"
#include "flat/texture.h"
#include "flat/physics/actor.h"

#include "model/meshutil/meshbuildersaver.h"
#include "model/skeletonutil/skeletonbuildersaver.h"
#include "model/animutil/animbuildersaver.h"
#include "texutil/textureconverter.h"

#include "toolkitutil/text.h"
#include "toolkitutil/logger.h"
#include "system/process.h"

namespace ToolkitUtil
{

//------------------------------------------------------------------------------
/**
    Node names have to be unique within a model
*/
Util::Array<Util::String>
GetSkinNodeNames(const ToolkitUtil::SceneResourceT* model)
{
    Util::Array<Util::String> names;
    for (const auto& skinFragment : model->skins)
    {
        Util::String name = skinFragment->shape != nullptr && skinFragment->shape->transform != nullptr ? skinFragment->shape->transform->name : Util::String();
        if (name.IsEmpty())
            name = "character";
        if (names.FindIndex(name) != InvalidIndex)
        {
            IndexT number = 1;
            while (names.FindIndex(Util::Format("%s_%d", name.AsCharPtr(), number)) != InvalidIndex)
                number++;
            name = Util::Format("%s_%d", name.AsCharPtr(), number);
        }
        names.Append(name);
    }
    return names;
}

//------------------------------------------------------------------------------
/**
*/
bool
PackageModel(
    const ToolkitUtil::SceneResourceT* model,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    auto writeTransform = [](Ptr<BinaryModelWriter>& writer, const std::unique_ptr<ToolkitUtil::TransformNodeInfoT>& transform)
    {
        writer->BeginTag("Transform Position", 'POSI');
        writer->WriteVec4(Math::vec4(transform->translation, 1));
        writer->EndTag();

        writer->BeginTag("Transform Rotation", 'ROTN');
        writer->WriteVec4(transform->rotation.vec);
        writer->EndTag();

        writer->BeginTag("Transform Scale", 'SCAL');
        writer->WriteVec4(Math::vec4(transform->scale, 1));
        writer->EndTag();
    };

    auto writeShape = [](Ptr<BinaryModelWriter>& writer, const std::unique_ptr<ToolkitUtil::ShapeNodeT>& shape)
    {
        writer->BeginTag("Mesh Resource", 'MESH');
        writer->WriteString(shape->mesh_resource);
        writer->EndTag();

        writer->BeginTag("Mesh Index", 'MSHI');
        writer->WriteInt(shape->mesh_index);
        writer->EndTag();

        // write primitive group index
        writer->BeginTag("Primitive Group Index", 'PGRI');
        writer->WriteInt(shape->prim_group);
        writer->EndTag();

        // write material
        writer->BeginTag("Material", 'MATE');
        writer->WriteString(shape->material);
        writer->EndTag();
    };

    IO::URI output = Util::String::Sprintf("%s/%s.n3", destinationFolder.LocalPath().AsCharPtr(), fileName.AsCharPtr());
    Ptr<IO::Stream> modelStream = IO::CreateStream(output);
    modelStream->SetAccessMode(IO::Stream::WriteAccess);
    if (modelStream->Open())
    {
        // create binary writer
        Ptr<BinaryModelWriter> writer = BinaryModelWriter::Create();
        writer->SetPlatform(platform);
        writer->SetStream(modelStream);

        writer->Open();

        // begin model
        writer->BeginModel("Model", 'MODL', model->name);

        // write number of masks
        writer->BeginTag("JointMasks", 'JOMS');
        writer->WriteInt((uint)model->joint_masks.size());

        // write joint mask
        for (const auto& jointMask : model->joint_masks)
        {
            writer->WriteString(jointMask->name);
            writer->WriteInt((uint)jointMask->weights.size());
            for (const auto weight : jointMask->weights)
            {
                writer->WriteFloat(weight);
            }
        }

        writer->EndTag();

        writer->BeginTag("Takes", 'TAKE');
        writer->WriteInt((uint)model->takes.size());

        // write take info
        for (const auto& take : model->takes)
        {
            writer->WriteInt((uint)take->clips.size());

            for (const auto& clip : take->clips)
            {
                writer->WriteString(clip->name);
                writer->WriteFloat(clip->start);
                writer->WriteFloat(clip->end);
                writer->WriteInt(clip->pre_infinity);
                writer->WriteInt(clip->post_infinity);

                // write events
                writer->WriteInt((uint)clip->events.size());

                for (const auto& event : clip->events)
                {
                    writer->WriteString(event->name);
                    writer->WriteFloat(event->time);
                }
            }
        }
        writer->EndTag();

        writer->BeginModelNode("TransformNode", 'TRFN', "root");

            // Each skin fragment is a node of its own, a node draws one primitive group with one material and joint palette
            const Util::Array<Util::String> skinNodeNames = GetSkinNodeNames(model);
            for (size_t skinIndex = 0; skinIndex < model->skins.size(); skinIndex++)
            {
                const auto& skinFragment = model->skins[skinIndex];
                const Util::String& nodeName = skinNodeNames[(IndexT)skinIndex];
                writer->BeginModelNode("CharacterSkinNode", 'CHSN', nodeName);
                writer->BeginTag("Number of skin fragments", 'NSKF');
                writer->WriteInt(1);
                writer->EndTag();

                // write the used skin fragment
                writer->BeginTag("Used skin fragments", 'SFRG');
                writer->WriteInt(skinFragment->shape->prim_group);

                // write the used joints for the fragment
                writer->WriteInt((uint)skinFragment->joints.size());

                IndexT j;
                for (j = 0; j < skinFragment->joints.size(); j++)
                {
                    writer->WriteInt(skinFragment->joints[j]);
                }
                writer->EndTag();

                writeTransform(writer, skinFragment->shape->transform);
                writeShape(writer, skinFragment->shape);

                // end skin node
                writer->EndModelNode();
            }

            // Write shapes
            for (const auto& shape : model->shapes)
            {
                // then create actual model with shape node
                writer->BeginModelNode("ShapeNode", 'SPND', shape->transform->name);

                writeTransform(writer, shape->transform);
                writeShape(writer, shape);

                if (shape->use_lod)
                {
                    writer->BeginTag("LODMinDistance", 'SMID');
                    writer->WriteFloat(shape->lod_min);
                    writer->EndTag();

                    writer->BeginTag("LODMaxDistance", 'SMAD');
                    writer->WriteFloat(shape->lod_max);
                    writer->EndTag();
                }

                writer->EndModelNode();
            }

        // End root node
        writer->EndModelNode(); 

        // end name
        writer->EndModel();

        writer->Close();

        modelStream->Close();

        logger->Print("%s\n", Util::Format("Packaged model: %s", Text(output.LocalPath()).Color(TextColor::Green).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());

        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
    The name of a clip is stored in a fixed size buffer in the nax file
*/
static const SizeT MaxClipNameLength = sizeof(CoreAnimation::Nax3Clip::name) - 1;

//------------------------------------------------------------------------------
/**
*/
static bool
FindClip(const ToolkitUtil::AnimResourceT* anim, const Util::String& name, IndexT& outAnimation, IndexT& outClip)
{
    for (size_t a = 0; a < anim->animations.size(); a++)
    {
        const auto& clips = anim->animations[a]->clips;
        for (size_t c = 0; c < clips.size(); c++)
        {
            if (clips[c]->name == name)
            {
                outAnimation = (IndexT)a;
                outClip = (IndexT)c;
                return true;
            }
        }
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
bool
ValidateClipSection(const ToolkitUtil::AnimResourceT* anim, const ToolkitUtil::AnimClipSectionT& section, Util::String& outError)
{
    IndexT animIndex, clipIndex;
    if (section.name.IsEmpty())
        outError = "it has no name";
    else if (section.name.Length() > MaxClipNameLength)
        outError.Format("its name is longer than %d characters", MaxClipNameLength);
    else if (anim == nullptr || !FindClip(anim, section.clip, animIndex, clipIndex))
        outError.Format("there's no clip '%s' to cut it from", section.clip.AsCharPtr());
    else if (FindClip(anim, section.name, animIndex, clipIndex))
        outError.Format("there's a clip named '%s' already", section.name.AsCharPtr());
    else if (section.start >= section.end)
        outError = "it doesn't end after it starts";
    else
    {
        FindClip(anim, section.clip, animIndex, clipIndex);
        const uint duration = anim->animations[animIndex]->clips[clipIndex]->duration;
        if (section.end > duration)
            outError.Format("it ends after the clip, which is %.3f s long", duration / 1000.0f);
        else
            return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
    Sample a curve like the runtime does, linearly between the keys around the time, holding the first and last key
    outside of them
*/
static void
SampleCurve(const ToolkitUtil::AnimInstanceT& anim, const ToolkitUtil::AnimCurve& curve, const uint time, float* outValue)
{
    const uint stride = curve.type() == CoreAnimation::CurveType::Rotation ? 4 : 3;
    const uint* times = anim.key_times.data() + curve.first_time_offset();
    const float* keys = anim.keys.data() + curve.first_key_offset();
    const uint numKeys = curve.num_keys();

    uint key = 0;
    while (key + 1 < numKeys && times[key + 1] <= time)
        key++;
    if (key + 1 >= numKeys || time <= times[key])
    {
        Memory::Copy(keys + key * stride, outValue, stride * sizeof(float));
        return;
    }

    const float weight = float(time - times[key]) / float(times[key + 1] - times[key]);
    const float* key0 = keys + key * stride;
    const float* key1 = keys + (key + 1) * stride;
    if (stride == 4)
    {
        Math::quat q0, q1;
        q0.loadu(key0);
        q1.loadu(key1);
        Math::slerp(q0, q1, weight).storeu(outValue);
    }
    else
    {
        for (uint i = 0; i < stride; i++)
            outValue[i] = key0[i] + (key1[i] - key0[i]) * weight;
    }
}

//------------------------------------------------------------------------------
/**
    The keys of a section of a curve, with keys added where the section starts and ends unless there are keys there,
    and the times moved so it starts at 0
*/
static ToolkitUtil::AnimCurve
CutCurve(const ToolkitUtil::AnimInstanceT& anim, const ToolkitUtil::AnimCurve& curve, const uint start, const uint end, std::vector<float>& keys, std::vector<uint>& times)
{
    const uint stride = curve.type() == CoreAnimation::CurveType::Rotation ? 4 : 3;
    const uint firstKey = (uint)keys.size();
    const uint firstTime = (uint)times.size();
    float value[4];

    if (curve.num_keys() == 0)
    {
        // an inactive curve, the runtime uses the idle pose
        return ToolkitUtil::AnimCurve(0, 0, 0, curve.type(), curve.pre_infinity(), curve.post_infinity());
    }
    else if (curve.num_keys() == 1)
    {
        SampleCurve(anim, curve, start, value);
        keys.insert(keys.end(), value, value + stride);
        times.push_back(0);
    }
    else
    {
        SampleCurve(anim, curve, start, value);
        keys.insert(keys.end(), value, value + stride);
        times.push_back(0);
        for (uint i = 0; i < curve.num_keys(); i++)
        {
            const uint time = anim.key_times[curve.first_time_offset() + i];
            if (time > start && time < end)
            {
                const float* key = anim.keys.data() + curve.first_key_offset() + i * stride;
                keys.insert(keys.end(), key, key + stride);
                times.push_back(time - start);
            }
        }
        SampleCurve(anim, curve, end, value);
        keys.insert(keys.end(), value, value + stride);
        times.push_back(end - start);
    }
    return ToolkitUtil::AnimCurve(firstKey, firstTime, (uint)times.size() - firstTime, curve.type(), curve.pre_infinity(), curve.post_infinity());
}

//------------------------------------------------------------------------------
/**
    The nax file has no curve or event offsets per clip, a clip's curves and events follow the ones of the clip before it.
    The velocity curves come after the curves of all clips, so the curves of the sections go in before them
*/
void
CutClipSections(ToolkitUtil::AnimResourceT* anim, const std::vector<std::unique_ptr<ToolkitUtil::AnimClipSectionT>>& sections, ToolkitUtil::Logger* logger)
{
    if (anim == nullptr)
        return;

    // validate them all first, cutting adds clips the next ones are checked against
    std::vector<const ToolkitUtil::AnimClipSectionT*> valid;
    for (const auto& section : sections)
    {
        Util::String error;
        bool unique = true;
        for (const ToolkitUtil::AnimClipSectionT* other : valid)
            unique &= other->name != section->name;
        if (!unique)
            error.Format("there's another section named '%s'", section->name.AsCharPtr());
        if (unique && ValidateClipSection(anim, *section, error))
            valid.push_back(section.get());
        else
            logger->Warning("Clip section '%s' is skipped, %s\n", section->name.AsCharPtr(), error.AsCharPtr());
    }

    for (const ToolkitUtil::AnimClipSectionT* section : valid)
    {
        IndexT animIndex, clipIndex;
        FindClip(anim, section->clip, animIndex, clipIndex);
        ToolkitUtil::AnimInstanceT& instance = *anim->animations[animIndex];
        const ToolkitUtil::AnimClipT source = *instance.clips[clipIndex];

        // where the curves and events of a clip added after the others go
        uint curveEnd = 0, eventEnd = 0;
        for (const auto& clip : instance.clips)
        {
            curveEnd += clip->num_curves;
            eventEnd += clip->num_events;
        }

        std::vector<float> keys;
        std::vector<uint> times;
        std::vector<ToolkitUtil::AnimCurve> curves;
        const size_t keyBase = instance.keys.size(), timeBase = instance.key_times.size();
        for (uint i = 0; i < source.num_curves; i++)
        {
            ToolkitUtil::AnimCurve curve = CutCurve(instance, instance.curves[source.first_curve_offset + i], section->start, section->end, keys, times);
            if (curve.num_keys() > 0)
                curve = ToolkitUtil::AnimCurve(curve.first_key_offset() + (uint)keyBase, curve.first_time_offset() + (uint)timeBase, curve.num_keys(), curve.type(), curve.pre_infinity(), curve.post_infinity());
            curves.push_back(curve);
        }
        instance.keys.insert(instance.keys.end(), keys.begin(), keys.end());
        instance.key_times.insert(instance.key_times.end(), times.begin(), times.end());
        instance.curves.insert(instance.curves.begin() + curveEnd, curves.begin(), curves.end());

        // the events in the section, at their time in it
        uint numEvents = 0;
        for (uint i = 0; i < source.num_events; i++)
        {
            const ToolkitUtil::AnimEventT& event = *instance.events[source.first_event_offset + i];
            if (event.time >= section->start && event.time <= section->end)
            {
                auto copy = std::make_unique<ToolkitUtil::AnimEventT>(event);
                copy->time = event.time - section->start;
                instance.events.insert(instance.events.begin() + eventEnd + numEvents, std::move(copy));
                numEvents++;
            }
        }

        auto clip = std::make_unique<ToolkitUtil::AnimClipT>();
        clip->name = section->name;
        clip->first_curve_offset = curveEnd;
        clip->num_curves = source.num_curves;
        clip->first_event_offset = eventEnd;
        clip->num_events = numEvents;
        clip->first_velocity_curve_offset = 0;
        clip->num_velocity_curves = 0;
        clip->duration = section->end - section->start;
        instance.clips.push_back(std::move(clip));

        logger->Print("Cut clip '%s' from '%s' (%.3f s - %.3f s)\n", section->name.AsCharPtr(), section->clip.AsCharPtr(), section->start / 1000.0f, section->end / 1000.0f);
    }
}

//------------------------------------------------------------------------------
/**
    The event names and categories are stored in fixed size buffers in the nax file, and the time as a 16 bit number
*/
static const SizeT MaxEventNameLength = sizeof(CoreAnimation::Nax3AnimEvent::name) - 1;
static const SizeT MaxEventCategoryLength = sizeof(CoreAnimation::Nax3AnimEvent::category) - 1;
static const uint MaxEventTime = 0xFFFF;

//------------------------------------------------------------------------------
/**
*/
bool
ValidateClipEvent(const ToolkitUtil::AnimResourceT* anim, const std::vector<std::unique_ptr<ToolkitUtil::AnimClipSectionT>>& sections, const ToolkitUtil::AnimClipEventT& event, Util::String& outError)
{
    // the clip is one of the animation, or one a section is cut into
    IndexT animIndex, clipIndex;
    uint duration = 0;
    bool found = anim != nullptr && FindClip(anim, event.clip, animIndex, clipIndex);
    if (found)
        duration = anim->animations[animIndex]->clips[clipIndex]->duration;
    for (size_t i = 0; i < sections.size() && !found; i++)
    {
        if (sections[i]->name == event.clip)
        {
            found = true;
            duration = sections[i]->end > sections[i]->start ? sections[i]->end - sections[i]->start : 0;
        }
    }

    if (event.name.IsEmpty())
        outError = "it has no name";
    else if (event.name.Length() > MaxEventNameLength)
        outError.Format("its name is longer than %d characters", MaxEventNameLength);
    else if (event.category.Length() > MaxEventCategoryLength)
        outError.Format("its category is longer than %d characters", MaxEventCategoryLength);
    else if (!found)
        outError.Format("there's no clip or section '%s'", event.clip.AsCharPtr());
    else if (event.time > duration)
        outError.Format("it's after the end of the clip, which is %.3f s long", duration / 1000.0f);
    else if (event.time > MaxEventTime)
        outError.Format("it's after %.3f s, events can't be later in a clip", MaxEventTime / 1000.0f);
    else
        return true;
    return false;
}

//------------------------------------------------------------------------------
/**
    The events of a clip follow the ones of the clip before it, in the order of their time
*/
static void
AddClipEvent(ToolkitUtil::AnimResourceT* anim, const ToolkitUtil::AnimClipEventT& event)
{
    IndexT animIndex, clipIndex;
    if (!FindClip(anim, event.clip, animIndex, clipIndex))
        return;
    ToolkitUtil::AnimInstanceT& instance = *anim->animations[animIndex];

    uint offset = 0;
    for (IndexT i = 0; i < clipIndex; i++)
        offset += instance.clips[i]->num_events;
    ToolkitUtil::AnimClipT& clip = *instance.clips[clipIndex];
    uint insert = offset;
    while (insert < offset + clip.num_events && instance.events[insert]->time <= event.time)
        insert++;

    auto added = std::make_unique<ToolkitUtil::AnimEventT>();
    added->name = event.name;
    added->category = event.category;
    added->time = event.time;
    instance.events.insert(instance.events.begin() + insert, std::move(added));
    clip.num_events++;

    // the offsets of the clips after it move
    uint running = 0;
    for (auto& other : instance.clips)
    {
        other->first_event_offset = running;
        running += other->num_events;
    }
}

//------------------------------------------------------------------------------
/**
*/
void
BuildClips(ToolkitUtil::AnimResourceT* anim, const std::vector<std::unique_ptr<ToolkitUtil::AnimClipSectionT>>& sections, const std::vector<std::unique_ptr<ToolkitUtil::AnimClipEventT>>& events, ToolkitUtil::Logger* logger)
{
    if (anim == nullptr)
        return;

    // the events of the clips first, so the sections cut from them get them too
    std::vector<const ToolkitUtil::AnimClipEventT*> sectionEvents;
    for (const auto& event : events)
    {
        Util::String error;
        if (!ValidateClipEvent(anim, sections, *event, error))
        {
            logger->Warning("Event '%s' of '%s' is skipped, %s\n", event->name.AsCharPtr(), event->clip.AsCharPtr(), error.AsCharPtr());
            continue;
        }
        IndexT animIndex, clipIndex;
        if (FindClip(anim, event->clip, animIndex, clipIndex))
            AddClipEvent(anim, *event);
        else
            sectionEvents.push_back(event.get());
    }

    CutClipSections(anim, sections, logger);

    for (const ToolkitUtil::AnimClipEventT* event : sectionEvents)
    {
        IndexT animIndex, clipIndex;
        if (FindClip(anim, event->clip, animIndex, clipIndex))
            AddClipEvent(anim, *event);
        else
            logger->Warning("Event '%s' is skipped, the section '%s' wasn't cut\n", event->name.AsCharPtr(), event->clip.AsCharPtr());
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
ValidateJointMask(const ToolkitUtil::SkeletonResourceT* skeleton, const std::vector<std::unique_ptr<ToolkitUtil::JointMaskAssetT>>& masks, IndexT index, Util::String& outError)
{
    const ToolkitUtil::JointMaskAssetT& mask = *masks[index];
    if (skeleton == nullptr || skeleton->skeletons.empty())
    {
        outError = "the model has no skeleton";
        return false;
    }
    if (mask.name.IsEmpty())
    {
        outError = "it has no name";
        return false;
    }
    for (IndexT i = 0; i < index; i++)
    {
        if (masks[i]->name == mask.name)
        {
            outError = "a mask before it has the name";
            return false;
        }
    }
    return true;
}

//------------------------------------------------------------------------------
/**
*/
void
BuildJointMasks(ToolkitUtil::SceneResourceT* scene, const ToolkitUtil::SkeletonResourceT* skeleton, const std::vector<std::unique_ptr<ToolkitUtil::JointMaskAssetT>>& masks, ToolkitUtil::Logger* logger)
{
    if (scene == nullptr)
        return;

    // the character plays the first skeleton, the weights are in the order of its joints
    scene->joint_masks.clear();
    for (IndexT i = 0; i < (IndexT)masks.size(); i++)
    {
        const ToolkitUtil::JointMaskAssetT& mask = *masks[i];
        Util::String error;
        if (!ValidateJointMask(skeleton, masks, i, error))
        {
            logger->Warning("Joint mask '%s' is skipped, %s\n", mask.name.AsCharPtr(), error.AsCharPtr());
            continue;
        }

        const auto& joints = skeleton->skeletons[0]->joints;
        auto info = std::make_unique<ToolkitUtil::JointMaskInfoT>();
        info->name = mask.name;
        info->weights.assign(joints.size(), 0.0f);
        for (const auto& weight : mask.joints)
        {
            size_t joint = 0;
            while (joint < joints.size() && joints[joint]->name != weight->joint)
                joint++;
            if (joint == joints.size())
                logger->Warning("Joint mask '%s' has the joint '%s' the skeleton hasn't, it's left out\n", mask.name.AsCharPtr(), weight->joint.AsCharPtr());
            else
                info->weights[joint] = Math::clamp(weight->weight, 0.0f, 1.0f);
        }
        scene->joint_masks.push_back(std::move(info));
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
PackageAnimation(
    const ToolkitUtil::AnimResourceT* anim,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    IO::URI output = Util::String::Sprintf("%s/%s.nax", destinationFolder.LocalPath().AsCharPtr(), fileName.AsCharPtr());
    output.SetScheme("safefile");
    bool res = ToolkitUtil::AnimBuilderSaver::SaveBinary(output, anim, Platform::Win32);

    if (res)
        logger->Print("%s\n", Util::Format("Packaged animation: %s", Text(output.LocalPath()).Color(TextColor::Green).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    else
        logger->Print("%s\n", Util::Format("%s %s", Text("Failed to package animation").Color(TextColor::Red).AsCharPtr(), Text(output.LocalPath()).Color(TextColor::Green).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    return res;
}

//------------------------------------------------------------------------------
/**
*/
bool
PackageSkeleton(
    const ToolkitUtil::SkeletonResourceT* skel,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    IO::URI output = Util::String::Sprintf("%s/%s.nsk", destinationFolder.LocalPath().AsCharPtr(), fileName.AsCharPtr());
    output.SetScheme("safefile");
    bool res = ToolkitUtil::SkeletonBuilderSaver::SaveBinary(output, skel, Platform::Win32);
    if (res)
        logger->Print("%s\n", Util::Format("Packaged skeleton: %s", Text(output.LocalPath()).Color(TextColor::Green).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    else
        logger->Print("%s\n", Util::Format("%s %s", Text("Failed to package skeleton").Color(TextColor::Red).AsCharPtr(), Text(output.LocalPath()).Color(TextColor::Green).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    return res;
}

//------------------------------------------------------------------------------
/**
*/
bool
PackageMesh(
    const ToolkitUtil::MeshResourceT* mesh,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    IO::URI output = Util::String::Sprintf("%s/%s.nvx", destinationFolder.LocalPath().AsCharPtr(), fileName.AsCharPtr());
    output.SetScheme("safefile");
    bool res = ToolkitUtil::MeshBuilderSaver::SaveBinary(output, mesh, Platform::Win32);
    if (res)
        logger->Print("%s\n", Util::Format("Packaged mesh: %s", Text(output.LocalPath()).Color(TextColor::Green).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    else
        logger->Print("%s\n", Util::Format("%s %s", Text("Failed to package mesh").Color(TextColor::Red).AsCharPtr(), Text(output.LocalPath()).Color(TextColor::Green).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    return res;
}

// converters and texassemble pick the image loader from the file extension
static const char* ContainerExtension[] = {
    "",    // Unknown
    "jpg", // JPG
    "tga", // TGA
    "bmp", // BMP
    "dds", // DDS
    "png", // PNG
    "exr", // EXR
    "tif", // TIF
    "dds", // CUBE
    "hdr"  // HDR
};

//------------------------------------------------------------------------------
/**
*/
static bool
WriteTextureFile(const IO::URI& path, const std::vector<uint8_t>& data)
{
    Ptr<IO::BinaryWriter> writer = IO::BinaryWriter::Create();
    writer->SetStream(IO::CreateStream(path));
    if (writer->Open())
    {
        writer->WriteRawData(data.data(), (uint)data.size());
        writer->Close();
        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
    texassemble loads PNG and JPG faces with sRGB formats on Linux (and on Windows when the
    file says so), which makes the converters linearize textures with a linear color space.
    Relabels the assembled DDS as UNORM, the texture's color space decides like for every
    other texture.
*/
static bool
StripSRGBFormat(const IO::URI& dds)
{
    static const uint32_t SRGBFormats[][2] = {
        { 29, 28 }, // R8G8B8A8_UNORM_SRGB
        { 72, 71 }, // BC1_UNORM_SRGB
        { 75, 74 }, // BC2_UNORM_SRGB
        { 78, 77 }, // BC3_UNORM_SRGB
        { 91, 87 }, // B8G8R8A8_UNORM_SRGB
        { 93, 88 }, // B8G8R8X8_UNORM_SRGB
        { 99, 98 }, // BC7_UNORM_SRGB
    };
    // magic and DDS_HEADER, followed by DDS_HEADER_DXT10 if the pixel format's fourcc is DX10
    const SizeT FourCCOffset = 84, DXGIFormatOffset = 128;

    std::vector<uint8_t> data;
    Ptr<IO::Stream> stream = IO::CreateStream(dds);
    stream->SetAccessMode(IO::Stream::ReadAccess);
    if (!stream->Open())
    {
        return false;
    }
    data.resize(stream->GetSize());
    memcpy(data.data(), stream->MemoryMap(), stream->GetSize());
    stream->MemoryUnmap();
    stream->Close();

    if (data.size() < DXGIFormatOffset + 4 || memcmp(&data[FourCCOffset], "DX10", 4) != 0)
    {
        return true;
    }
    uint32_t format;
    memcpy(&format, &data[DXGIFormatOffset], 4);
    for (const auto& [srgb, unorm] : SRGBFormats)
    {
        if (format == srgb)
        {
            memcpy(&data[DXGIFormatOffset], &unorm, 4);
            return WriteTextureFile(dds, data);
        }
    }
    return true;
}

//------------------------------------------------------------------------------
/**
    Assembles the source images of a cube texture into an uncompressed DDS cube
    with texassemble, which the converters then compress like any other DDS cube.
    The face images have to be readable by texassemble on the batching platform,
    PNG, JPG, TGA, HDR and DDS work everywhere, EXR only on Linux, BMP and TIF only on Windows.
*/
static bool
AssembleCubeTexture(
    const ToolkitUtil::TextureResourceT* tex,
    const Util::String& fileName,
    const Util::String& output,
    ToolkitUtil::Logger* logger
)
{
    static const char* LayoutCommand[] = {
        "",                 // None
        "cube",             // Faces
        "cube-from-hc",     // HorizontalCross
        "cube-from-vc",     // VerticalCross
        "cube-from-vc-fnz", // VerticalCrossFlipNegZ
        "cube-from-ht",     // HorizontalTee
        "cube-from-hs",     // HorizontalStrip
        "cube-from-vs"      // VerticalStrip
    };

    Util::Array<Util::String> inputs;
    bool written = true;
    if (tex->cube_layout == ToolkitUtil::TextureCubeLayout_Faces)
    {
        if (tex->faces.size() != 6)
        {
            logger->Error("Cube texture '%s' needs 6 faces, but has %d\n", fileName.AsCharPtr(), (int)tex->faces.size());
            return false;
        }
        for (IndexT i = 0; i < 6; i++)
        {
            inputs.Append(Util::Format("temp:texturepackager/%s_face%d.%s", fileName.AsCharPtr(), i, ContainerExtension[tex->faces[i]->container]));
            written &= WriteTextureFile(inputs.Back(), tex->faces[i]->data);
        }
    }
    else
    {
        // single cross, tee or strip image
        inputs.Append(Util::Format("temp:texturepackager/%s_cube.%s", fileName.AsCharPtr(), ContainerExtension[tex->container]));
        written &= WriteTextureFile(inputs.Back(), tex->data);
    }

    bool res = false;
    if (written)
    {
        // '--' ends the options, texassemble would take absolute linux paths for options otherwise
        Util::String args = Util::Format(" %s -y -nologo -o \"%s\" --", LayoutCommand[tex->cube_layout], IO::NativePath(IO::URI(output).LocalPath()).AsCharPtr());
        for (const Util::String& input : inputs)
        {
            args.Append(" \"");
            args.Append(IO::NativePath(IO::URI(input).LocalPath()));
            args.Append("\"");
        }

        System::ProcessStartInfo startInfo;
        startInfo.args = args;
        startInfo.workingDir = "temp:texturepackager";
        startInfo.exePath = Util::Format("toolkit:bin/%s/texassemble", System::PlatformTypeAsString(System::Platform));
        startInfo.consoleWindow = false;

        System::ProcessId process = System::StartProcess(startInfo);
        if (process == System::InvalidProcessId)
        {
            logger->Warning("Failed to launch texassemble '%s'!\n", startInfo.exePath.LocalPath().AsCharPtr());
        }
        else
        {
            uint exitCode = System::WaitForProcess(process);
            res = exitCode == 0;
            if (!res)
                logger->Error("texassemble failed to assemble cube texture '%s', exit code: %d\n", fileName.AsCharPtr(), exitCode);
            else
                res = StripSRGBFormat(output);
        }
    }

    for (const Util::String& input : inputs)
    {
        IO::DeleteFile(input);
    }
    return res;
}

//------------------------------------------------------------------------------
/**
*/
bool
PackageTexture(
    const ToolkitUtil::TextureResourceT* tex,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    static const bool IsExportedFormat[] = {
        false, // Unknown
        false, // JPG
        false, // TGA
        false, // BMP
        true,  // DDS
        false, // PNG
        false, // EXR
        false, // TIF
        false, // CUBE (assumed to be in DDS format)
        false  // HDR
    };
    const bool assembleCube = tex->cube_layout != ToolkitUtil::TextureCubeLayout_None;

    // If already in an 'exported' format, just copy over
    if (IsExportedFormat[tex->container] && !assembleCube)
    {
        IO::CreateDirectory(destinationFolder);
        IO::URI destFile = Util::Format("%s/%s.dds", destinationFolder.LocalPath().AsCharPtr(), fileName.AsCharPtr());
        logger->Print("%s", destFile.LocalPath().AsCharPtr());
        return WriteTextureFile(destFile, tex->data);
    }
    else
    {
        IO::CreateDirectory("temp:texturepackager");
        const Util::String tmpFile = Util::Format("temp:texturepackager/%s.%s", fileName.AsCharPtr(), assembleCube ? "dds" : ContainerExtension[tex->container]);

        // Create intermediate file for texture conversion
        bool written = false;
        if (assembleCube)
        {
            written = AssembleCubeTexture(tex, fileName, tmpFile, logger);
        }
        else
        {
            written = WriteTextureFile(tmpFile, tex->data);
        }
        if (!written)
        {
            IO::DeleteFile(tmpFile);
            logger->Print("%s\n", Util::Format("%s %s", Text("Failed to package texture:").Color(TextColor::Red).AsCharPtr(), Text(fileName).Color(TextColor::Blue).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
            return false;
        }

        Util::String platformExtension;
        if (platform == ToolkitUtil::Platform::Win32 || platform == ToolkitUtil::Platform::Linux)
        {
            platformExtension = "dds";
        }
        IO::URI output = Util::String::Sprintf("%s/%s.%s", destinationFolder.LocalPath().AsCharPtr(), fileName.AsCharPtr(), platformExtension.AsCharPtr());
        output.SetScheme("safefile");

        // cube maps (CUBE and assembled ones) are DDS cube textures, both converters keep them as cubes
        TextureConversionInfo info;
        info.logger = logger;
        info.destPath = destinationFolder.LocalPath();
        info.sourcePath = tmpFile;
        info.tmpDir = "temp:texturepackager";
        info.texture = tex;
        bool res = ConvertTexture(info);
        IO::DeleteFile(tmpFile);
        if (res)
            logger->Print("%s\n", Util::Format("Packaged texture: %s", Text(output.LocalPath()).Color(TextColor::Blue).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
        else
            logger->Print("%s\n", Util::Format("%s %s", Text("Failed to package texture:").Color(TextColor::Red).AsCharPtr(), Text(output.LocalPath()).Color(TextColor::Blue).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
        return res;
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
PackageAudio(
    const ToolkitUtil::AudioResourceT* audio,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    return false;
}

//------------------------------------------------------------------------------
/**
*/
bool
PackageMaterial(
    const ToolkitUtil::MaterialResourceT* mat,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    Ptr<IO::MemoryStream> stream = IO::MemoryStream::Create();
    stream->SetAccessMode(IO::Stream::AccessMode::WriteAccess);

    Ptr<IO::XmlWriter> writer = IO::XmlWriter::Create();
    writer->SetStream(stream);
    writer->Open();

    writer->BeginNode("Nebula");
    {
        writer->BeginNode("Surface");
        writer->SetString("template", mat->template_name);
        writer->BeginNode("Params");
        for (IndexT i = 0; i < mat->value_names.size(); i++)
        {
            writer->BeginNode(mat->value_names[i]);
            writer->SetString("value", mat->values[i]);
            writer->EndNode();
        }
        writer->EndNode();
        writer->EndNode();
    }
    writer->EndNode();
    writer->Close();

    stream->SetAccessMode(IO::Stream::AccessMode::ReadAccess);

    ToolkitUtil::BinaryXmlConverter converter;
    Util::String fileNameNoExt = fileName;
    fileNameNoExt.StripFileExtension();
    IO::URI output = Util::String::Sprintf("%s/%s.mat", destinationFolder.LocalPath().AsCharPtr(), fileNameNoExt.AsCharPtr());
    output.SetScheme("safefile");
    bool res = converter.ConvertStream(stream, output.LocalPath(), *logger);
    if (res)
        logger->Print("%s\n", Util::Format("Packaged material: %s", Text(output.LocalPath()).Color(TextColor::Blue).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    else
        logger->Print("%s\n", Util::Format("%s %s", Text("Failed to package material:").Color(TextColor::Red).AsCharPtr(), Text(output.LocalPath()).Color(TextColor::Blue).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    return res;
}

//------------------------------------------------------------------------------
/**
*/
bool
PackageParticle(
    const ToolkitUtil::ParticleWorkT* par,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    const Util::Blob data = ParticleExportBuffer(*par, false);

    Util::String fileNameNoExt = fileName;
    fileNameNoExt.StripFileExtension();
    IO::URI output = Util::String::Sprintf("%s/%s.par", destinationFolder.LocalPath().AsCharPtr(), fileNameNoExt.AsCharPtr());
    Ptr<IO::Stream> stream = IO::CreateStream(output);
    stream->SetAccessMode(IO::Stream::WriteAccess);
    if (!stream->Open())
    {
        logger->Print("%s\n", Util::Format("%s %s", Text("Failed to package particle:").Color(TextColor::Red).AsCharPtr(), Text(output.LocalPath()).Color(TextColor::Blue).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
        return false;
    }
    stream->Write(data.GetPtr(), data.Size());
    stream->Close();
    logger->Print("%s\n", Util::Format("Packaged particle: %s", Text(output.LocalPath()).Color(TextColor::Blue).Style(FontMode::Underline).AsCharPtr()).AsCharPtr());
    return true;
}

//------------------------------------------------------------------------------
/**
    The emitters are packed from the work file's into a new buffer, so the work file's editor data
    is left behind without copying the emitters
*/
Util::Blob
ParticleExportBuffer(const ToolkitUtil::ParticleWorkT& work, bool soloOnly)
{
    bool anySolo = false;
    if (soloOnly)
    {
        for (const auto& emitter : work.emitters)
        {
            anySolo = anySolo || (emitter != nullptr && emitter->enabled && emitter->solo);
        }
    }

    flatbuffers::FlatBufferBuilder builder(4096);
    std::vector<flatbuffers::Offset<Render::ParticleEmitter>> emitters;
    for (const auto& emitter : work.emitters)
    {
        if (emitter == nullptr || emitter->emitter == nullptr || !emitter->enabled || (anySolo && !emitter->solo))
        {
            continue;
        }
        emitters.push_back(Render::ParticleEmitter::Pack(builder, emitter->emitter.get()));
    }
    const auto root = Render::CreateParticleResource(builder, builder.CreateVector(emitters));
    Render::FinishParticleResourceBuffer(builder, root);
    return Util::Blob(builder.GetBufferPointer(), builder.GetSize());
}

//------------------------------------------------------------------------------
/**
*/
bool
PackagePhysics(
    const ToolkitUtil::PhysicsResourceT* phy,
    const Util::String& fileName,
    const IO::URI& destinationFolder,
    ToolkitUtil::Platform::Code platform,
    ToolkitUtil::Logger* logger
)
{
    return false;
}

//------------------------------------------------------------------------------
/**
*/
bool 
PackageTextureFile(const IO::URI& file, const IO::URI& destinationFolder, ToolkitUtil::Platform::Code platform, ToolkitUtil::Logger* logger)
{
    Ptr<IO::Stream> stream = IO::CreateStream(file);
    stream->SetAccessMode(IO::Stream::ReadAccess);
    if (stream->Open())
    {
        IO::CreateDirectory(destinationFolder);
        IO::Stream::Size size = stream->GetSize();
        const void* data = stream->MemoryMap();

        ToolkitUtil::TextureResourceT tex;
        Flat::FlatbufferInterface::DeserializeFlatbuffer<ToolkitUtil::TextureResource>(tex, (const uint8_t*)data);

        Util::String fileNameNoExt = file.LocalPath().ExtractFileName();
        fileNameNoExt.StripFileExtension();

        stream->MemoryUnmap();
        stream->Close();

        return PackageTexture(&tex, fileNameNoExt, destinationFolder, platform, logger);
    }

    return false;
}

//------------------------------------------------------------------------------
/**
*/
bool 
PackageAudioFile(const IO::URI& file, const IO::URI& destinationFolder, ToolkitUtil::Platform::Code platform, ToolkitUtil::Logger* logger)
{
    Ptr<IO::Stream> stream = IO::CreateStream(file);
    stream->SetAccessMode(IO::Stream::ReadAccess);
    if (stream->Open())
    {
        IO::CreateDirectory(destinationFolder);
        IO::Stream::Size size = stream->GetSize();
        const void* data = stream->MemoryMap();

        ToolkitUtil::AudioResourceT aud;
        Flat::FlatbufferInterface::DeserializeFlatbuffer<ToolkitUtil::AudioResource>(aud, (const uint8_t*)data);

        stream->MemoryUnmap();
        stream->Close();

        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
bool 
PackageMaterialFile(const IO::URI& file, const IO::URI& destinationFolder, ToolkitUtil::Platform::Code platform, ToolkitUtil::Logger* logger)
{
    Ptr<IO::Stream> stream = IO::CreateStream(file);
    stream->SetAccessMode(IO::Stream::ReadAccess);
    if (stream->Open())
    {
        IO::CreateDirectory(destinationFolder);
        IO::Stream::Size size = stream->GetSize();
        const void* data = stream->MemoryMap();

        ToolkitUtil::MaterialResourceT mat;
        Flat::FlatbufferInterface::DeserializeFlatbuffer<ToolkitUtil::MaterialResource>(mat, (const uint8_t*)data);

        stream->MemoryUnmap();
        stream->Close();

        return PackageMaterial(&mat, file.LocalPath().ExtractFileName(), destinationFolder, platform, logger);
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
bool 
PackageParticleFile(const IO::URI& file, const IO::URI& destinationFolder, ToolkitUtil::Platform::Code platform, ToolkitUtil::Logger* logger)
{
    Ptr<IO::Stream> stream = IO::CreateStream(file);
    stream->SetAccessMode(IO::Stream::ReadAccess);
    if (stream->Open())
    {
        IO::CreateDirectory(destinationFolder);
        IO::Stream::Size size = stream->GetSize();
        const void* data = stream->MemoryMap();

        ToolkitUtil::ParticleWorkT par;
        Flat::FlatbufferInterface::DeserializeFlatbuffer<ToolkitUtil::ParticleWork>(par, (const uint8_t*)data);

        stream->MemoryUnmap();
        stream->Close();

        return PackageParticle(&par, file.LocalPath().ExtractFileName(), destinationFolder, platform, logger);
    }
    return false;
}

} // namespace ToolkitUtil