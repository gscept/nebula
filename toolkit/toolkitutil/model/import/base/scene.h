#pragma once
//------------------------------------------------------------------------------
/**
    Scene base

    @copyright
    (C) 2022 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "core/refcounted.h"
#include "scenenode.h"
#include "toolkitutil/base/exporttypes.h"
#include "toolkitutil/logger.h"

namespace ToolkitUtil
{

extern int KeysPerMS;
extern float SceneScale;
extern float AdjustedScale;
extern float AnimationFrameRate;
class ModelAttributes;
struct SkeletonBuilder;
class MeshBuilder;
class Scene
{
public:

    /// constructor
    Scene();
    /// destructor
    virtual ~Scene();

    /// sets the name of the scene
    void SetName(const Util::String& name);
    /// gets the name of the scene
    const Util::String& GetName() const;
    /// sets the category for the scene
    void SetCategory(const Util::String& category);
    /// gets the category for the scene
    const Util::String& GetCategory() const;

    /// A level of detail generated from the imported mesh, which is LOD 0
    struct GeneratedLod
    {
        /// the part of the triangles of LOD 0 that is kept
        float ratio = 1.0f;
        /// the largest simplification error, relative to the extents of the mesh
        float error = 1.0f;
        /// the camera distance the level starts at, a negative distance is derived from the error
        float distance = -1.0f;
        /// the pixels on a 1080 lines high screen the error may cover at a derived distance
        float pixelError = 12.0f;
    };

    /// Merges the scene into a set of nodes and their corresponding primitive groups, and a set of meshes
    void OptimizeGraphics(ToolkitUtil::Logger* logger, Util::Array<SceneNode*>& outMeshNodes, Util::Array<MeshBuilder*>& outMeshes);
    /// Merges physics nodes and meshes into a single mesh builder and a set of nodes
    void OptimizePhysics(Util::Array<SceneNode*>& outNodes, Util::Array<MeshBuilder*>& outMeshes);

    /// Get nodes
    const Util::Array<SceneNode>& GetNodes() const;

protected:
    friend class ModelImporter;

    /// Generate animation clips
    static void GenerateClip(SceneNode* node, AnimBuilder& animBuilder, const Util::String& name);
    /// Setup skeleton hierarchies
    void SetupSkeletons();
    /// Extract skeleton roots
    void ExtractSkeletons();
    /// Generate the requested levels of detail for the mesh OptimizeGraphics merged last, and the nodes drawing them
    void GenerateLods(ToolkitUtil::Logger* logger, IndexT firstNode, Util::Array<SceneNode*>& outMeshNodes, Util::Array<MeshBuilder*>& outMeshes);

    Util::Array<MeshBuilder> meshes;
    Util::Array<SkeletonBuilder> skeletons;
    Util::Array<AnimBuilder> animations;

    Util::Array<SceneNode> nodes;
    /// levels of detail to generate for meshes that don't have levels of their own
    Util::Array<GeneratedLod> generatedLods;
    /// the nodes drawing generated levels, owned by the scene
    Util::Array<SceneNode*> lodNodes;
    Util::String name;
    Util::String category;
    ToolkitUtil::ImportFlags flags;
};


//------------------------------------------------------------------------------
/**
*/
inline void
Scene::SetName(const Util::String& name)
{
    n_assert(name.IsValid());
    this->name = name;
}

//------------------------------------------------------------------------------
/**
*/
inline const Util::String&
Scene::GetName() const
{
    return this->name;
}


//------------------------------------------------------------------------------
/**
*/
inline void
Scene::SetCategory(const Util::String& category)
{
    n_assert(category.IsValid());
    this->category = category;
}

//------------------------------------------------------------------------------
/**
*/
inline const Util::String&
Scene::GetCategory() const
{
    return this->category;
}

//------------------------------------------------------------------------------
/**
*/
inline const 
Util::Array<SceneNode>& Scene::GetNodes() const
{
    return this->nodes;
}

} // namespace ToolkitUtil
