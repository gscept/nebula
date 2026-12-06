//------------------------------------------------------------------------------
//  particleloader.cc
//  (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "particleloader.h"
#include "particleresource.h"
#include "resources/resourceserver.h"

namespace Particles
{

__ImplementClass(ParticleLoader, 'PALD', Resources::ResourceLoader)

CoreGraphics::MeshId DefaultEmitterMesh;

//------------------------------------------------------------------------------
/**
*/
void
ParticleLoader::Setup()
{

    struct VectorB4N
    {
        char x : 8;
        char y : 8;
        char z : 8;
        char w : 8;
    };

    VectorB4N normal;
    normal.x = 0;
    normal.y = 127;
    normal.z = 0;
    normal.w = 0;

    VectorB4N tangent;
    tangent.x = 0;
    tangent.y = 0;
    tangent.z = 127;
    tangent.w = 0;

    float vertex[] = { 0, 0, 0, 0, 0 };
    memcpy(&vertex[3], &normal, 4);
    memcpy(&vertex[4], &tangent, 4);

    Util::Array<CoreGraphics::VertexComponent> emitterComponents;
    emitterComponents.Append(CoreGraphics::VertexComponent(CoreGraphics::VertexComponent::Position, CoreGraphics::VertexComponent::Float3, 0));
    emitterComponents.Append(CoreGraphics::VertexComponent(CoreGraphics::VertexComponent::Normal, CoreGraphics::VertexComponent::Byte4N, 0));
    emitterComponents.Append(CoreGraphics::VertexComponent(CoreGraphics::VertexComponent::Tangent, CoreGraphics::VertexComponent::Byte4N, 0));
    CoreGraphics::VertexLayoutId emitterLayout = CoreGraphics::CreateVertexLayout({ .name = "Emitter"_atm, .comps = emitterComponents });

    CoreGraphics::BufferCreateInfo vboInfo;
    vboInfo.name = "Single Point Particle Emitter VBO";
    vboInfo.size = 1;
    vboInfo.elementSize = CoreGraphics::VertexLayoutGetSize(emitterLayout);
    vboInfo.mode = CoreGraphics::HostLocal;
    vboInfo.usageFlags = CoreGraphics::BufferUsage::Vertex;
    vboInfo.data = vertex;
    vboInfo.dataSize = sizeof(vertex);
    CoreGraphics::BufferId vbo = CoreGraphics::CreateBuffer(vboInfo);

    uint indices[] = { 0 };
    CoreGraphics::BufferCreateInfo iboInfo;
    iboInfo.name = "Single Point Particle Emitter IBO";
    iboInfo.size = 1;
    iboInfo.elementSize = CoreGraphics::IndexType::SizeOf(CoreGraphics::IndexType::Index32);
    iboInfo.mode = CoreGraphics::HostLocal;
    iboInfo.usageFlags = CoreGraphics::BufferUsage::Index;
    iboInfo.data = indices;
    iboInfo.dataSize = sizeof(indices);
    CoreGraphics::BufferId ibo = CoreGraphics::CreateBuffer(iboInfo);

    CoreGraphics::PrimitiveGroup group;
    group.SetBaseIndex(0);
    group.SetBaseVertex(0);
    group.SetNumIndices(1);
    group.SetNumVertices(1);

    // setup single point emitter mesh
    CoreGraphics::MeshCreateInfo meshInfo;
    CoreGraphics::VertexStream stream;
    stream.vertexBuffer = vbo;
    stream.index = 0;
    meshInfo.streams.Append(stream);
    meshInfo.indexBuffer = ibo;
    meshInfo.name = "Single Point Particle Emitter Mesh";
    meshInfo.primitiveGroups.Append(group);
    meshInfo.topology = CoreGraphics::PrimitiveTopology::PointList;
    meshInfo.vertexLayout = emitterLayout;
    meshInfo.indexType = CoreGraphics::IndexType::Index16;
    DefaultEmitterMesh = CoreGraphics::CreateMesh(meshInfo);
}

//------------------------------------------------------------------------------
/**
*/
Resources::ResourceLoader::ResourceInitOutput
ParticleLoader::InitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream)
{
    Resources::ResourceLoader::ResourceInitOutput ret;
    const void* data = stream->MemoryMap();
    const SizeT size = (SizeT)stream->GetSize();

    ParticleEmitters emitters;
    Util::String error;
    const bool loaded = ParticleEmittersSetup(emitters, data, size, job.tag, error);
    stream->MemoryUnmap();
    if (!loaded)
    {
        n_warning("ParticleLoader: '%s' is %s\n", stream->GetURI().AsString().AsCharPtr(), error.AsCharPtr());
        return ret;
    }

    ParticleResourceId id = particleResourceAllocator.Alloc();
    particleResourceAllocator.Set<ParticleResource_Emitters>(id.id, std::move(emitters));
    ret.id = id;
    return ret;
}

//------------------------------------------------------------------------------
/**
    The instances of the effect are set up again when the new one is swapped in
*/
Resources::ResourceLoader::ResourceInitOutput
ParticleLoader::ReinitializeResource(const ResourceLoadJob& job, const Ptr<IO::Stream>& stream)
{
    Resources::ResourceLoader::ResourceInitOutput ret;
    ret.id = job.id.resource;
    const void* data = stream->MemoryMap();
    const SizeT size = (SizeT)stream->GetSize();
    Util::String error;
    if (!ParticleResourceReplace(job.id, data, size, job.tag, error))
    {
        n_warning("ParticleLoader: '%s' is %s, the effect stays as it was\n", stream->GetURI().AsString().AsCharPtr(), error.AsCharPtr());
    }
    stream->MemoryUnmap();
    return ret;
}

//------------------------------------------------------------------------------
/**
*/
void
ParticleLoader::Unload(const Resources::ResourceId id)
{
    ParticleEmitters& emitters = particleResourceAllocator.Get<ParticleResource_Emitters>(ParticleResourceId(id).id);
    ParticleEmittersDiscard(emitters);
    particleResourceAllocator.Dealloc(ParticleResourceId(id).id);
}

} // namespace Particles
