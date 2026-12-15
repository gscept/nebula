#pragma once
//------------------------------------------------------------------------------
/**
    @class Debug::GamePageHandler

    Http request handler for the Game subsystem.

    Shows the game server and its worlds: an overview of every world, a world's
    frame pipeline and component database tables, the columns, partitions and
    rows of a single table, and the component values of a single entity. The
    entity view mirrors what the "World inspector" imgui window shows.

    @copyright
    (C) 2026 Individual contributors, see AUTHORS file
*/
//------------------------------------------------------------------------------
#include "http/httprequesthandler.h"

//------------------------------------------------------------------------------
namespace Game
{
class World;
}

namespace Debug
{
class GamePageHandler : public Http::HttpRequestHandler
{
    __DeclareClass(GamePageHandler);
public:
    /// constructor
    GamePageHandler();
    /// handle a http request
    virtual void HandleRequest(const Ptr<Http::HttpRequest>& request);

private:
    /// page listing all worlds, game features, managers and registered components
    void HandleOverviewRequest(const Ptr<Http::HttpRequest>& request);
    /// one world: stats, frame pipeline, decay buffers and its database tables
    void HandleWorldRequest(Game::World* world, const Ptr<Http::HttpRequest>& request);
    /// one table in a world's database: columns, partitions and rows
    void HandleTableRequest(Game::World* world, const Util::String& tableIdStr, const Ptr<Http::HttpRequest>& request);
    /// one entity: where it lives in the database and what its components hold
    void HandleEntityRequest(Game::World* world, const Util::String& entityIndexStr, const Ptr<Http::HttpRequest>& request);
};

} // namespace Debug
//------------------------------------------------------------------------------
