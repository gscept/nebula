//------------------------------------------------------------------------------
//  navigationfeature/navigationfeatureunit.cc
//  (C) 2022 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "application/stdneb.h"
#include "navigationfeatureunit.h"
#include "debug/detourdebug.h"
#include "game/api.h"
#include "resources/resourceserver.h"
#include "io/assignregistry.h"
#include "io/path.h"
#include "DetourDebugDraw.h"
#include "DebugDraw.h"
#include "navbuild/tilecachenavmesh.h"
#include "navbuild/navmeshasset.h"
#include "navbuild/geometrysources.h"
#include "components/navigation.h"
#include "managers/navigationmanager.h"
#include "managers/agentmanager.h"
#include "game/timesource.h"
#include "basegamefeature/managers/timemanager.h"
#include "profiling/profiling.h"
#if WITH_NEBULA_EDITOR
#include "navigationfeature/editor/navigationeditor.h"
#endif

namespace Navigation
{
StreamNavMeshCache* navMeshCache;
}

namespace
{
// owned by the feature, a static would be destroyed by exit(), after the heap its table data lives in is gone
Navigation::Build::AreaTable* areaTable = nullptr;
}


namespace NavigationFeature
{
__ImplementClass(NavigationFeature::NavigationFeatureUnit, 'NAFU' , Game::FeatureUnit);
__ImplementSingleton(NavigationFeatureUnit);

//------------------------------------------------------------------------------
/**
*/
NavigationFeatureUnit::NavigationFeatureUnit()
{
    __ConstructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
NavigationFeatureUnit::~NavigationFeatureUnit()
{
    __DestructSingleton;
}

//------------------------------------------------------------------------------
/**
*/
void
NavigationFeatureUnit::OnAttach()
{
    this->RegisterComponentType<NavArea>();
    this->RegisterComponentType<NavMesh>({ .OnInit = &NavigationManager::InitNavMesh, .OnDecay = &NavigationManager::DecayNavMesh });
    this->RegisterComponentType<NavAgent>({ .OnInit = &AgentManager::InitAgent, .OnDecay = &AgentManager::DecayAgent });
}

//------------------------------------------------------------------------------
/**
*/
void
NavigationFeatureUnit::OnActivate()
{
    FeatureUnit::OnActivate();

    this->navMeshCache = Navigation::StreamNavMeshCache::Create(); this->navMeshCache->Setup();
    // nav meshes are addressed with URNs in the nav namespace, folder:file:nav, which resolves to nav:folder/file.navmesh.
    // Like physics the loader is also registered by its file extension, which resource reloads look it up by
    Resources::ResourceServer::Instance()->RegisterStreamLoader("nav", this->navMeshCache);
    Resources::ResourceServer::Instance()->RegisterStreamLoader("navmesh", this->navMeshCache);
    Navigation::Build::RegisterPathMappings();
    IO::AssignRegistry::Instance()->SetAssign(IO::Assign("nav", "export:navigation"));

    Navigation::navMeshCache = Resources::GetStreamLoader<Navigation::StreamNavMeshCache>();
    ReloadAreaTable();

    this->AttachManager(NavigationManager::Create());
    this->AttachManager(AgentManager::Create());

#if WITH_NEBULA_EDITOR
    // The feature's own contribution. The editor reads the registry when it opens, after this
    RegisterEditorContributions();
#endif
}

//------------------------------------------------------------------------------
/**
*/
void
NavigationFeatureUnit::OnDeactivate()
{   
#if WITH_NEBULA_EDITOR
    // taken back here rather than by the editor, because the editor never knew who registered it
    ClearEditorContributions();
#endif
    delete areaTable;
    areaTable = nullptr;
    FeatureUnit::OnDeactivate();    
}

//------------------------------------------------------------------------------
/**
*/
void 
NavigationFeatureUnit::OnBeginFrame()
{
    FeatureUnit::OnBeginFrame();
    // tiles where obstacles changed are rebuilt before the crowds step on them this frame
    if (Navigation::navMeshCache != nullptr)
    {
        NavigationFeature::AgentManager::WaitForCrowds();
        Game::TimeSource* time = Game::Time::GetTimeSource(TIMESOURCE_GAMEPLAY);
        Navigation::navMeshCache->UpdateTileCaches(time != nullptr ? (float)time->frameTime : 0.0f);
    }
    OnRenderDebug();
}

//------------------------------------------------------------------------------
/**
*/
static void
DrawLoadedNavMeshes()
{
    N_SCOPE(NavDrawNavMeshes, Navigation);
    if (Navigation::navMeshCache == nullptr)
    {
        return;
    }
    Util::Array<Navigation::NavMeshId> meshes = Navigation::navMeshCache->GetLoadedMeshes();
    for (Navigation::NavMeshId id : meshes)
    {
        // failed loads have no navmesh
        if (id == Navigation::InvalidNavMeshId)
        {
            continue;
        }
        dtNavMesh* mesh = Navigation::navMeshCache->GetDetourMesh(id);
        if (mesh != nullptr)
        {
            Navigation::DebugDraw dd;
            duDebugDrawNavMesh(&dd, *mesh, 0);

            // the bounds of the obstacles, red while their tiles wait to be rebuilt
            Navigation::Build::TileCacheNavMesh* tileCache = Navigation::navMeshCache->GetTileCache(id);
            if (tileCache != nullptr)
            {
                const dtTileCache* cache = tileCache->GetTileCache();
                for (int i = 0; i < cache->getObstacleCount(); i++)
                {
                    const dtTileCacheObstacle* obstacle = cache->getObstacle(i);
                    if (obstacle->state == DT_OBSTACLE_EMPTY)
                        continue;
                    float bmin[3], bmax[3];
                    cache->getObstacleBounds(obstacle, bmin, bmax);
                    const unsigned int color = obstacle->state == DT_OBSTACLE_PROCESSED ? duRGBA(255, 200, 0, 255) : duRGBA(255, 40, 40, 255);
                    //duDebugDrawBoxWire(&dd, bmin[0], bmin[1], bmin[2], bmax[0], bmax[1], bmax[2], color, 2.0f);
                }
            }
        }
    }
}

//------------------------------------------------------------------------------
/**
*/
void 
NavigationFeatureUnit::OnRenderDebug()
{
    DrawLoadedNavMeshes();
    DrawAgents();
    FeatureUnit::OnRenderDebug();
}


//------------------------------------------------------------------------------
/**
*/
Navigation::StreamNavMeshCache*
GetNavMeshCache()
{
    return Navigation::navMeshCache;
}

//------------------------------------------------------------------------------
/**
*/
const Navigation::Build::AreaTable&
GetAreaTable()
{
    // the editor may ask before the feature is activated or after it is gone, the built in areas are there anyway
    if (areaTable == nullptr)
    {
        areaTable = new Navigation::Build::AreaTable();
    }
    return *areaTable;
}

//------------------------------------------------------------------------------
/**
*/
void
ReloadAreaTable()
{
    if (areaTable == nullptr)
    {
        areaTable = new Navigation::Build::AreaTable();
    }
    areaTable->Load(IO::URI(Navigation::Build::AreaTableFile));
}

//------------------------------------------------------------------------------
/**
*/
bool
RaycastNavMeshes(const Math::point& start, const Math::vector& dir, float& outT)
{
    N_SCOPE_ACCUM(NavRaycastNavMeshes, Navigation);
    if (Navigation::navMeshCache == nullptr)
    {
        return false;
    }
    bool hit = false;
    outT = FLT_MAX;
    for (Navigation::NavMeshId id : Navigation::navMeshCache->GetLoadedMeshes())
    {
        if (id == Navigation::InvalidNavMeshId)
        {
            continue;
        }
        const dtNavMesh* mesh = Navigation::navMeshCache->GetDetourMesh(id);
        float t;
        if (mesh != nullptr && Navigation::Build::RaycastNavMesh(*mesh, start, dir, t) && t < outT)
        {
            outT = t;
            hit = true;
        }
    }
    return hit;
}

//------------------------------------------------------------------------------
/**
*/
void
DrawNavMeshesAndAgents()
{
    DrawLoadedNavMeshes();
    DrawAgents();
}

//------------------------------------------------------------------------------
/**
*/
void RenderUI(Graphics::GraphicsEntityId camera)
{
    ImGui::Separator();
    static bool showNavmesh = false;
    ImGui::Checkbox("Render navmeshes and agents", &showNavmesh);
    // the window runs every frame, debug shapes only last for the frame they are drawn in
    if (showNavmesh)
    {
        DrawLoadedNavMeshes();
        DrawAgents();
    }
}

} // namespace NavigationFeature
