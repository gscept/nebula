//------------------------------------------------------------------------------
//  @file gamepagehandler.cc
//  @copyright (C) 2026 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "game/debug/gamepagehandler.h"
#include "game/gameserver.h"
#include "game/world.h"
#include "game/featureunit.h"
#include "game/manager.h"
#include "game/frameevent.h"
#include "game/component.h"
#include "game/componentinspection.h"
#include "memdb/database.h"
#include "http/html/htmlpagewriter.h"
#include "util/fourcc.h"

namespace Debug
{
__ImplementClass(Debug::GamePageHandler, 'GMPH', Http::HttpRequestHandler);

using namespace Http;
using namespace Util;
using namespace Game;

//------------------------------------------------------------------------------
/**
    Writes the heading and navigation links every game page starts with. The
    worldLink leads back to the world page and is empty on the overview page.
*/
static void
WritePageHeading(const Ptr<HtmlPageWriter>& writer, const String& title, const String& worldLink)
{
    writer->Element(HtmlElement::Heading1, title);
    writer->AddAttr("href", "/index.html");
    writer->Element(HtmlElement::Anchor, "Home");
    writer->Text(" | ");
    writer->AddAttr("href", "/game");
    writer->Element(HtmlElement::Anchor, "Game overview");
    if (!worldLink.IsEmpty())
    {
        writer->Text(" | ");
        writer->AddAttr("href", "/game" + worldLink);
        writer->Element(HtmlElement::Anchor, "World");
    }
    writer->LineBreak();
}

//------------------------------------------------------------------------------
/**
*/
static const char*
ComponentName(MemDb::AttributeId attr)
{
    MemDb::Attribute* attrDesc = MemDb::AttributeRegistry::GetAttribute(attr);
    return (attrDesc != nullptr && attrDesc->name.IsValid()) ? attrDesc->name.Value() : "(unknown)";
}

//------------------------------------------------------------------------------
/**
*/
static String
WorldHashToString(WorldHash hash)
{
    String str = FourCC(hash.id).AsString();
    bool ascii = String::IsAlNum(str[0]) && String::IsAlNum(str[1]) && String::IsAlNum(str[2]) && String::IsAlNum(str[3]);
    return ascii ? str : String::Hex(hash.id);
}

//------------------------------------------------------------------------------
/**
    Counts the set bits of a partition bitfield, skipping whole empty sections.
*/
static SizeT
CountSetBits(const Util::BitField<256>& bits)
{
    SizeT count = 0;
    for (uint64_t section = 0; section < 4; section++)
    {
        if (!bits.SectionIsNull(section))
        {
            const uint64_t base = section * 64;
            for (uint64_t bit = 0; bit < 64; bit++)
            {
                if (bits.IsSet(base + bit))
                {
                    ++count;
                }
            }
        }
    }
    return count;
}

//------------------------------------------------------------------------------
/**
    A row with two cells, used by the small key value tables.
*/
static void
WriteInfoRow(const Ptr<HtmlPageWriter>& writer, const String& key, const String& value)
{
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableData, key);
    writer->Element(HtmlElement::TableData, value);
    writer->End(HtmlElement::TableRow);
}

//------------------------------------------------------------------------------
/**
*/
GamePageHandler::GamePageHandler()
{
    this->SetName("Game");
    this->SetDesc("inspect game worlds, entities, processors and the component database");
    this->SetRootLocation("game");
}

//------------------------------------------------------------------------------
/**
*/
void
GamePageHandler::HandleRequest(const Ptr<HttpRequest>& request)
{
    n_assert(HttpMethod::Get == request->GetMethod());

    if (!GameServer::HasInstance())
    {
        // the http server can run in applications that have no game world
        Ptr<HtmlPageWriter> htmlWriter = HtmlPageWriter::Create();
        htmlWriter->SetStream(request->GetResponseContentStream());
        htmlWriter->SetTitle("Nebula Game Subsystem");
        if (htmlWriter->Open())
        {
            WritePageHeading(htmlWriter, "Game Subsystem", "");
            htmlWriter->Text("This application has no running GameServer, there is nothing game related to show.");
            htmlWriter->Close();
            request->SetStatus(HttpStatus::OK);
        }
        else
        {
            request->SetStatus(HttpStatus::InternalServerError);
        }
        return;
    }

    Dictionary<String, String> query = request->GetURI().ParseQuery();
    if (query.Contains("world"))
    {
        World* world = GameServer::Instance()->GetWorld((WorldId)query["world"].AsInt());
        if (world == nullptr)
        {
            Ptr<HtmlPageWriter> htmlWriter = HtmlPageWriter::Create();
            htmlWriter->SetStream(request->GetResponseContentStream());
            htmlWriter->SetTitle("Nebula Game Subsystem");
            if (htmlWriter->Open())
            {
                WritePageHeading(htmlWriter, "No such world", "");
                htmlWriter->Text("The game server has no world with that id.");
                htmlWriter->Close();
                request->SetStatus(HttpStatus::NotFound);
            }
            else
            {
                request->SetStatus(HttpStatus::InternalServerError);
            }
            return;
        }

        if (query.Contains("table"))
        {
            this->HandleTableRequest(world, query["table"], request);
        }
        else if (query.Contains("entity"))
        {
            this->HandleEntityRequest(world, query["entity"], request);
        }
        else
        {
            this->HandleWorldRequest(world, request);
        }
    }
    else
    {
        this->HandleOverviewRequest(request);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
GamePageHandler::HandleOverviewRequest(const Ptr<HttpRequest>& request)
{
    Ptr<HtmlPageWriter> writer = HtmlPageWriter::Create();
    writer->SetStream(request->GetResponseContentStream());
    writer->SetTitle("Nebula Game Subsystem");
    if (!writer->Open())
    {
        request->SetStatus(HttpStatus::InternalServerError);
        return;
    }
    WritePageHeading(writer, "Game Subsystem", "");

    GameServer* server = GameServer::Instance();

    // -- worlds --
    writer->Element(HtmlElement::Heading2, "Worlds");
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    writer->AddAttr("bgcolor", "lightsteelblue");
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableHeader, "World id");
    writer->Element(HtmlElement::TableHeader, "Hash");
    writer->Element(HtmlElement::TableHeader, "Mode");
    writer->Element(HtmlElement::TableHeader, "Live entities");
    writer->Element(HtmlElement::TableHeader, "Entity indices");
    writer->Element(HtmlElement::TableHeader, "Tables");
    writer->Element(HtmlElement::TableHeader, "Deferred allocs");
    writer->Element(HtmlElement::TableHeader, "Deferred deallocs");
    writer->Element(HtmlElement::TableHeader, "Staged components");
    writer->Element(HtmlElement::TableHeader, "Page");
    writer->End(HtmlElement::TableRow);

    for (uint worldId = 0; worldId < GameServer::MaxWorlds; worldId++)
    {
        World* world = server->state.worlds[worldId];
        if (world == nullptr)
        {
            continue;
        }

        writer->Begin(HtmlElement::TableRow);
        writer->Element(HtmlElement::TableData, String::FromInt((int)worldId));
        writer->Element(HtmlElement::TableData, WorldHashToString(world->GetWorldHash()));
        writer->Element(HtmlElement::TableData, world->mode == PlayMode ? "Play" : "Editor");
        writer->Element(HtmlElement::TableData, String::FromInt((int)world->GetNumEntities()));
        writer->Element(HtmlElement::TableData, String::FromInt((int)world->GetEntityMap().Size()));
        writer->Element(HtmlElement::TableData, String::FromInt((int)world->GetDatabase()->GetNumTables()));
        writer->Element(HtmlElement::TableData, String::FromInt((int)world->GetNumDeferredAllocations()));
        writer->Element(HtmlElement::TableData, String::FromInt((int)world->GetNumDeferredDeallocations()));
        writer->Element(HtmlElement::TableData, String::FromInt((int)world->GetNumStagedComponents()));
        writer->Begin(HtmlElement::TableData);
        writer->AddAttr("href", String::Sprintf("/game?world=%d", worldId));
        writer->Element(HtmlElement::Anchor, "Inspect");
        writer->End(HtmlElement::TableData);
        writer->End(HtmlElement::TableRow);
    }
    writer->End(HtmlElement::Table);

    // -- game features and their managers --
    const Array<Ptr<FeatureUnit>>& features = server->GetGameFeatures();
    writer->Element(HtmlElement::Heading2, String::Sprintf("Game features (%d)", features.Size()));
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    writer->AddAttr("bgcolor", "lightsteelblue");
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableHeader, "Feature");
    writer->Element(HtmlElement::TableHeader, "Active");
    writer->Element(HtmlElement::TableHeader, "Managers");
    writer->End(HtmlElement::TableRow);
    IndexT f;
    for (f = 0; f < features.Size(); f++)
    {
        const Ptr<FeatureUnit>& feature = features[f];
        writer->Begin(HtmlElement::TableRow);
        writer->Element(HtmlElement::TableData, feature->GetClassName());
        writer->Element(HtmlElement::TableData, feature->IsActive() ? "yes" : "no");
        String managers;
        const Array<Ptr<Manager>>& featureManagers = feature->GetManagers();
        IndexT m;
        for (m = 0; m < featureManagers.Size(); m++)
        {
            if (m > 0)
            {
                managers.Append(", ");
            }
            managers.Append(featureManagers[m]->GetClassName());
        }
        writer->Element(HtmlElement::TableData, managers.IsEmpty() ? "-" : managers);
        writer->End(HtmlElement::TableRow);
    }
    writer->End(HtmlElement::Table);

    // -- component registry --
    const Util::FixedArray<MemDb::Attribute*> attributes = MemDb::AttributeRegistry::GetAllAttributes();
    writer->Element(HtmlElement::Heading2, String::Sprintf("Registered components (%d)", attributes.Size()));
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    writer->AddAttr("bgcolor", "lightsteelblue");
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableHeader, "Id");
    writer->Element(HtmlElement::TableHeader, "Name");
    writer->Element(HtmlElement::TableHeader, "Type size (bytes)");
    writer->Element(HtmlElement::TableHeader, "Flags");
    writer->End(HtmlElement::TableRow);
    IndexT a;
    for (a = 0; a < attributes.Size(); a++)
    {
        const MemDb::Attribute* attr = attributes[a];
        if (attr == nullptr)
        {
            // a hole in the array means this attribute id was never registered
            continue;
        }

        String flags;
        if (attr->externalFlags & ComponentFlags::COMPONENTFLAG_DECAY)
        {
            flags.Append("decay ");
        }
        if (attr->externalFlags & ComponentFlags::COMPONENTFLAG_RUNTIME)
        {
            flags.Append("runtime ");
        }

        writer->Begin(HtmlElement::TableRow);
        writer->Element(HtmlElement::TableData, String::FromInt(a));
        writer->Element(HtmlElement::TableData, attr->name.IsValid() ? attr->name.Value() : "(unknown)");
        writer->Element(HtmlElement::TableData, String::FromInt((int)attr->typeSize));
        writer->Element(HtmlElement::TableData, flags.IsEmpty() ? "-" : flags);
        writer->End(HtmlElement::TableRow);
    }
    writer->End(HtmlElement::Table);

    writer->Close();
    request->SetStatus(HttpStatus::OK);
}

//------------------------------------------------------------------------------
/**
*/
void
GamePageHandler::HandleWorldRequest(World* world, const Ptr<HttpRequest>& request)
{
    const String worldLink = String::Sprintf("?world=%d", (int)world->GetWorldId());

    Ptr<HtmlPageWriter> writer = HtmlPageWriter::Create();
    writer->SetStream(request->GetResponseContentStream());
    writer->SetTitle("Nebula Game World");
    if (!writer->Open())
    {
        request->SetStatus(HttpStatus::InternalServerError);
        return;
    }
    WritePageHeading(writer, String::Sprintf("World %d", (int)world->GetWorldId()), worldLink);

    const Ptr<MemDb::Database> db = world->GetDatabase();

    // -- stats --
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    WriteInfoRow(writer, "World id", String::FromInt((int)world->GetWorldId()));
    WriteInfoRow(writer, "World hash", WorldHashToString(world->GetWorldHash()));
    WriteInfoRow(writer, "Mode", world->mode == PlayMode ? "Play" : "Editor");
    WriteInfoRow(writer, "Live entities", String::FromInt((int)world->GetNumEntities()));
    WriteInfoRow(writer, "Entity indices", String::FromInt((int)world->GetEntityMap().Size()));
    WriteInfoRow(writer, "Default table", String::Sprintf("%d", world->GetDefaultTableId().id));
    WriteInfoRow(writer, "Database tables", String::FromInt((int)db->GetNumTables()));
    WriteInfoRow(writer, "Deferred allocations", String::FromInt((int)world->GetNumDeferredAllocations()));
    WriteInfoRow(writer, "Deferred deallocations", String::FromInt((int)world->GetNumDeferredDeallocations()));
    WriteInfoRow(writer, "Staged component adds", String::FromInt((int)world->GetNumStagedComponents()));
    WriteInfoRow(writer, "Staged component removals", String::FromInt((int)world->GetNumDeferredComponentRemovals()));
    WriteInfoRow(writer, "Loaded scenes", String::FromInt((int)world->loadedScenes.Size()));
    writer->End(HtmlElement::Table);

    // -- frame pipeline --
    writer->Element(HtmlElement::Heading2, "Frame pipeline");
    writer->Text("Timers show the time of a processor's last run during the current frame.");
    const FramePipeline& pipeline = world->GetFramePipeline();
    const Array<FrameEvent const*> events = pipeline.GetFrameEvents();
    IndexT e;
    for (e = 0; e < events.Size(); e++)
    {
        const FrameEvent* event = events[e];
        writer->Element(
            HtmlElement::Heading3,
            String::Sprintf(
                "Event: %s (order %d, %s)",
                event->name.IsValid() ? event->name.Value() : "(unnamed)",
                event->order,
                event->fixedStep > 0.0 ? String::Sprintf("fixed step %.4f s", event->fixedStep).AsCharPtr() : "once per frame"));

        writer->AddAttr("border", "1");
        writer->Begin(HtmlElement::Table);
        writer->AddAttr("bgcolor", "lightsteelblue");
        writer->Begin(HtmlElement::TableRow);
        writer->Element(HtmlElement::TableHeader, "Batch");
        writer->Element(HtmlElement::TableHeader, "Processor");
        writer->Element(HtmlElement::TableHeader, "Order");
        writer->Element(HtmlElement::TableHeader, "Async");
        writer->Element(HtmlElement::TableHeader, "Active");
        writer->Element(HtmlElement::TableHeader, "Phase");
        writer->Element(HtmlElement::TableHeader, "Includes");
        writer->Element(HtmlElement::TableHeader, "Excludes");
        writer->Element(HtmlElement::TableHeader, "Cached tables");
        writer->Element(HtmlElement::TableHeader, "Time (ms)");
        writer->End(HtmlElement::TableRow);

        const Array<FrameEvent::Batch const*> batches = event->GetBatches();
        IndexT b;
        for (b = 0; b < batches.Size(); b++)
        {
            const FrameEvent::Batch* batch = batches[b];
            const Array<Processor const*> processors = batch->GetProcessors();
            IndexT p;
            for (p = 0; p < processors.Size(); p++)
            {
                const Processor* processor = processors[p];

                // the filter's components with their access modes
                String includes;
                const auto& comps = ComponentsInFilter(processor->filter);
                const auto& modes = AccessModesInFilter(processor->filter);
                IndexT c;
                for (c = 0; c < comps.Size(); c++)
                {
                    if (c > 0)
                    {
                        includes.Append(", ");
                    }
                    includes.Append(ComponentName(comps[c]));
                    includes.Append(modes[c] == READ ? "(read)" : "(write)");
                }
                String excludes;
                const auto& exclComps = ExcludedComponentsInFilter(processor->filter);
                for (c = 0; c < exclComps.Size(); c++)
                {
                    if (c > 0)
                    {
                        excludes.Append(", ");
                    }
                    excludes.Append(ComponentName(exclComps[c]));
                }

                writer->Begin(HtmlElement::TableRow);
                writer->Element(HtmlElement::TableData, String::Sprintf("#%d (%s)", b, batch->async ? "async" : "sync"));
                writer->Element(HtmlElement::TableData, processor->name);
                writer->Element(HtmlElement::TableData, String::FromInt(processor->order));
                writer->Element(HtmlElement::TableData, processor->async ? "yes" : "no");
                writer->Element(HtmlElement::TableData, processor->active ? "yes" : "no");
                writer->Element(
                    HtmlElement::TableData,
                    processor->phase == BothPhases ? "editor+play" : (processor->phase == EditorPhase ? "editor" : "play"));
                writer->Element(HtmlElement::TableData, includes.IsEmpty() ? "-" : includes);
                writer->Element(HtmlElement::TableData, excludes.IsEmpty() ? "-" : excludes);
                writer->Element(HtmlElement::TableData, String::FromInt(processor->cache.Size()));
                writer->Element(HtmlElement::TableData, String::Sprintf("%.3f", processor->timer.GetTime() * 1000.0));
                writer->End(HtmlElement::TableRow);
            }
        }
        writer->End(HtmlElement::Table);
    }

    // -- decay buffers --
    writer->Element(HtmlElement::Heading2, "Component decay buffers");
    writer->Text("Components removed this frame wait here so managers can clean up before the memory is reused.");
    const Util::FixedArray<MemDb::Attribute*> attributes = MemDb::AttributeRegistry::GetAllAttributes();
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    writer->AddAttr("bgcolor", "lightsteelblue");
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableHeader, "Component");
    writer->Element(HtmlElement::TableHeader, "Waiting");
    writer->Element(HtmlElement::TableHeader, "Capacity");
    writer->End(HtmlElement::TableRow);
    IndexT a;
    for (a = 0; a < attributes.Size(); a++)
    {
        const MemDb::Attribute* attr = attributes[a];
        if (attr == nullptr || !(attr->externalFlags & ComponentFlags::COMPONENTFLAG_DECAY))
        {
            continue;
        }

        const ComponentDecayBuffer buffer = world->GetDecayBuffer(MemDb::AttributeId((Ids::Id16)a));
        writer->Begin(HtmlElement::TableRow);
        writer->Element(HtmlElement::TableData, attr->name.IsValid() ? attr->name.Value() : "(unknown)");
        writer->Element(HtmlElement::TableData, String::FromInt((int)buffer.size));
        writer->Element(HtmlElement::TableData, String::FromInt((int)buffer.capacity));
        writer->End(HtmlElement::TableRow);
    }
    writer->End(HtmlElement::Table);

    // -- database tables --
    Array<MemDb::TableId> tableIds;
    db->ForEachTable([&tableIds](MemDb::TableId tid) { tableIds.Append(tid); });
    writer->Element(HtmlElement::Heading2, String::Sprintf("Database tables (%d)", tableIds.Size()));
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    writer->AddAttr("bgcolor", "lightsteelblue");
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableHeader, "Tid");
    writer->Element(HtmlElement::TableHeader, "Name");
    writer->Element(HtmlElement::TableHeader, "Rows");
    writer->Element(HtmlElement::TableHeader, "Partitions active/total");
    writer->Element(HtmlElement::TableHeader, "Components");
    writer->Element(HtmlElement::TableHeader, "Column memory (bytes)");
    writer->Element(HtmlElement::TableHeader, "Page");
    writer->End(HtmlElement::TableRow);
    IndexT t;
    for (t = 0; t < tableIds.Size(); t++)
    {
        MemDb::TableId tid = tableIds[t];
        MemDb::Table& table = db->GetTable(tid);

        // every partition reserves CAPACITY rows for every typed column
        SizeT bytesPerRow = 0;
        String comps;
        const Array<MemDb::AttributeId>& attrs = table.GetAttributes();
        IndexT c;
        for (c = 0; c < attrs.Size(); c++)
        {
            if (c > 0)
            {
                comps.Append(", ");
            }
            comps.Append(ComponentName(attrs[c]));
            MemDb::Attribute* attrDesc = MemDb::AttributeRegistry::GetAttribute(attrs[c]);
            if (attrDesc != nullptr)
            {
                bytesPerRow += attrDesc->typeSize;
            }
        }

        writer->Begin(HtmlElement::TableRow);
        writer->Element(HtmlElement::TableData, String::FromInt(tid.id));
        writer->Element(HtmlElement::TableData, table.name.IsValid() ? table.name.Value() : "(unnamed)");
        writer->Element(HtmlElement::TableData, String::FromInt((int)table.GetNumRows()));
        writer->Element(
            HtmlElement::TableData, String::Sprintf("%d/%d", (int)table.GetNumActivePartitions(), (int)table.GetNumPartitions()));
        writer->Element(HtmlElement::TableData, comps.IsEmpty() ? "-" : comps);
        writer->Element(
            HtmlElement::TableData, String::Sprintf("%d", (int)(table.GetNumPartitions() * MemDb::Table::Partition::CAPACITY * bytesPerRow)));
        writer->Begin(HtmlElement::TableData);
        writer->AddAttr("href", worldLink + String::Sprintf("&table=%d", tid.id));
        writer->Element(HtmlElement::Anchor, "Inspect");
        writer->End(HtmlElement::TableData);
        writer->End(HtmlElement::TableRow);
    }
    writer->End(HtmlElement::Table);

    writer->Close();
    request->SetStatus(HttpStatus::OK);
}

//------------------------------------------------------------------------------
/**
*/
static Array<MemDb::AttributeId>
SignatureAttributes(const MemDb::TableSignature& signature)
{
    Array<MemDb::AttributeId> out;
    const Util::FixedArray<MemDb::Attribute*> attributes = MemDb::AttributeRegistry::GetAllAttributes();
    for (IndexT i = 0; i < attributes.Size(); i++)
    {
        if (attributes[i] != nullptr && signature.IsSet(MemDb::AttributeId((Ids::Id16)i)))
        {
            out.Append(MemDb::AttributeId((Ids::Id16)i));
        }
    }
    return out;
}

//------------------------------------------------------------------------------
/**
*/
void
GamePageHandler::HandleTableRequest(World* world, const String& tableIdStr, const Ptr<HttpRequest>& request)
{
    const String worldLink = String::Sprintf("?world=%d", (int)world->GetWorldId());

    Ptr<HtmlPageWriter> writer = HtmlPageWriter::Create();
    writer->SetStream(request->GetResponseContentStream());
    writer->SetTitle("Nebula Game Table");
    if (!writer->Open())
    {
        request->SetStatus(HttpStatus::InternalServerError);
        return;
    }
    WritePageHeading(writer, String::Sprintf("World %d - table", (int)world->GetWorldId()), worldLink);

    const Ptr<MemDb::Database> db = world->GetDatabase();
    const MemDb::TableId tid((Ids::Id32)tableIdStr.AsInt());
    if (!db->IsValid(tid))
    {
        writer->Text("This world has no table with that id.");
        writer->Close();
        request->SetStatus(HttpStatus::NotFound);
        return;
    }

    MemDb::Table& table = db->GetTable(tid);
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    WriteInfoRow(writer, "Table id", String::FromInt(tid.id));
    WriteInfoRow(writer, "Name", table.name.IsValid() ? table.name.Value() : "(unnamed)");
    WriteInfoRow(writer, "Rows", String::FromInt((int)table.GetNumRows()));
    WriteInfoRow(writer, "Active partitions", String::FromInt((int)table.GetNumActivePartitions()));
    WriteInfoRow(writer, "Total partitions", String::FromInt((int)table.GetNumPartitions()));
    WriteInfoRow(writer, "Partition capacity", String::FromInt((int)MemDb::Table::Partition::CAPACITY));
    writer->End(HtmlElement::Table);

    // -- columns --
    writer->Element(HtmlElement::Heading2, String::Sprintf("Columns (%d)", (int)table.GetAttributes().Size()));
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    writer->AddAttr("bgcolor", "lightsteelblue");
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableHeader, "Column");
    writer->Element(HtmlElement::TableHeader, "Attribute id");
    writer->Element(HtmlElement::TableHeader, "Component");
    writer->Element(HtmlElement::TableHeader, "Type size (bytes)");
    writer->End(HtmlElement::TableRow);
    const Array<MemDb::AttributeId>& attrs = table.GetAttributes();
    IndexT c;
    for (c = 0; c < attrs.Size(); c++)
    {
        MemDb::Attribute* attrDesc = MemDb::AttributeRegistry::GetAttribute(attrs[c]);
        writer->Begin(HtmlElement::TableRow);
        writer->Element(HtmlElement::TableData, String::FromInt((int)c));
        writer->Element(HtmlElement::TableData, String::FromInt(attrs[c].id));
        writer->Element(HtmlElement::TableData, ComponentName(attrs[c]));
        writer->Element(HtmlElement::TableData, attrDesc != nullptr ? String::FromInt((int)attrDesc->typeSize) : "?");
        writer->End(HtmlElement::TableRow);
    }
    writer->End(HtmlElement::Table);

    // -- signature cross check --
    // a table's signature is the bitfield of its attributes. Listing what the
    // signature holds, next to the columns above, shows it the table was built from.
    Array<MemDb::AttributeId> signatureAttrs = SignatureAttributes(table.GetSignature());
    String signatureNames;
    for (c = 0; c < signatureAttrs.Size(); c++)
    {
        if (c > 0)
        {
            signatureNames.Append(", ");
        }
        signatureNames.Append(ComponentName(signatureAttrs[c]));
    }
    writer->Element(HtmlElement::Heading2, String::Sprintf("Signature (%d attributes)", signatureAttrs.Size()));
    writer->Text(signatureNames.IsEmpty() ? "(empty)" : signatureNames);
    if (signatureAttrs.Size() != attrs.Size())
    {
        writer->LineBreak();
        writer->Element(HtmlElement::Bold, "Signature and column count differ, the table was changed after it was created.");
    }

    // -- partitions --
    writer->Element(HtmlElement::Heading2, "Partitions");
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    writer->AddAttr("bgcolor", "lightsteelblue");
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableHeader, "Partition");
    writer->Element(HtmlElement::TableHeader, "Rows");
    writer->Element(HtmlElement::TableHeader, "Free row ids");
    writer->Element(HtmlElement::TableHeader, "Valid rows");
    writer->Element(HtmlElement::TableHeader, "Modified rows");
    writer->End(HtmlElement::TableRow);
    uint16_t p;
    for (p = 0; p < table.GetNumPartitions(); p++)
    {
        MemDb::Table::Partition* partition = table.GetPartition(p);
        writer->Begin(HtmlElement::TableRow);
        if (partition == nullptr)
        {
            // a hole in the partition list, it was released back to the table
            writer->Element(HtmlElement::TableData, String::FromInt(p));
            writer->Element(HtmlElement::TableData, "(released)");
        }
        else
        {
            writer->Element(HtmlElement::TableData, String::FromInt((int)partition->partitionId));
            writer->Element(HtmlElement::TableData, String::FromInt((int)partition->numRows));
            writer->Element(HtmlElement::TableData, String::FromInt((int)partition->freeIds.Size()));
            writer->Element(HtmlElement::TableData, String::FromInt((int)CountSetBits(partition->validRows)));
            writer->Element(HtmlElement::TableData, String::FromInt((int)CountSetBits(partition->modifiedRows)));
        }
        writer->End(HtmlElement::TableRow);
    }
    writer->End(HtmlElement::Table);

    // -- rows, with the entity each row belongs to --
    const MemDb::ColumnIndex entityColumn = table.GetAttributeIndex(GetComponentId<Game::Entity>());
    writer->Element(HtmlElement::Heading2, "Rows");
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    writer->AddAttr("bgcolor", "lightsteelblue");
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableHeader, "Partition");
    writer->Element(HtmlElement::TableHeader, "Index");
    writer->Element(HtmlElement::TableHeader, "Entity id");
    writer->Element(HtmlElement::TableHeader, "Entity page");
    writer->End(HtmlElement::TableRow);
    if (entityColumn == MemDb::ColumnIndex::Invalid())
    {
        writer->End(HtmlElement::Table);
        writer->Text("This table has no Entity column, its rows do not belong to entities.");
    }
    else
    {
        for (p = 0; p < table.GetNumPartitions(); p++)
        {
            MemDb::Table::Partition* partition = table.GetPartition(p);
            if (partition == nullptr)
            {
                continue;
            }
            for (uint16_t row = 0; row < MemDb::Table::Partition::CAPACITY; row++)
            {
                if (!partition->validRows.IsSet(row))
                {
                    continue;
                }

                MemDb::RowId rowId;
                rowId.partition = p;
                rowId.index = row;
                const Game::Entity* owner = (const Game::Entity*)table.GetValuePointer(entityColumn, rowId);

                writer->Begin(HtmlElement::TableRow);
                writer->Element(HtmlElement::TableData, String::FromInt(p));
                writer->Element(HtmlElement::TableData, String::FromInt(row));
                writer->Element(HtmlElement::TableData, String::Sprintf("%llu", (unsigned long long)(Ids::Id64)*owner));
                writer->Begin(HtmlElement::TableData);
                writer->AddAttr("href", worldLink + String::Sprintf("&entity=%d", (int)owner->index));
                writer->Element(HtmlElement::Anchor, "Inspect");
                writer->End(HtmlElement::TableData);
                writer->End(HtmlElement::TableRow);
            }
        }
        writer->End(HtmlElement::Table);
    }

    writer->Close();
    request->SetStatus(HttpStatus::OK);
}

//------------------------------------------------------------------------------
/**
*/
void
GamePageHandler::HandleEntityRequest(World* world, const String& entityIndexStr, const Ptr<HttpRequest>& request)
{
    const String worldLink = String::Sprintf("?world=%d", (int)world->GetWorldId());

    Ptr<HtmlPageWriter> writer = HtmlPageWriter::Create();
    writer->SetStream(request->GetResponseContentStream());
    writer->SetTitle("Nebula Game Entity");
    if (!writer->Open())
    {
        request->SetStatus(HttpStatus::InternalServerError);
        return;
    }
    WritePageHeading(writer, String::Sprintf("World %d - entity", (int)world->GetWorldId()), worldLink);

    const Array<Game::EntityMapping>& entityMap = world->GetEntityMap();
    const Array<uint16_t>& generations = world->GetEntityGenerations();
    const IndexT entityIndex = entityIndexStr.AsInt();
    if (entityIndex < 0 || entityIndex >= (IndexT)generations.Size())
    {
        writer->Text("This world has never used that entity index.");
        writer->Close();
        request->SetStatus(HttpStatus::NotFound);
        return;
    }

    // the id of the entity this index currently holds, or held if it was freed
    Game::Entity entity;
    entity.index = (uint64_t)entityIndex;
    entity.generation = generations[entityIndex];
    entity.world = world->GetWorldId();

    const bool valid = world->IsValid(entity);
    const bool hasInstance = valid && world->HasInstance(entity);
    const Ptr<MemDb::Database> db = world->GetDatabase();

    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    WriteInfoRow(writer, "Entity id", String::Sprintf("%llu", (unsigned long long)(Ids::Id64)entity));
    WriteInfoRow(writer, "Index", String::FromInt(entityIndex));
    WriteInfoRow(writer, "Generation", String::FromInt((int)entity.generation));
    WriteInfoRow(writer, "Alive", valid ? "yes" : "no (the id was freed, or the index is not allocated yet)");
    writer->End(HtmlElement::Table);

    if (!hasInstance)
    {
        writer->Text("The entity has no instance in the database, so it holds no components in a table.");
        writer->Close();
        request->SetStatus(HttpStatus::OK);
        return;
    }

    const Game::EntityMapping mapping = world->GetEntityMapping(entity);
    MemDb::Table& table = db->GetTable(mapping.table);

    writer->LineBreak();
    writer->AddAttr("border", "1");
    writer->Begin(HtmlElement::Table);
    WriteInfoRow(writer, "Table", String::Sprintf("%d (%s)", mapping.table.id, table.name.IsValid() ? table.name.Value() : "(unnamed)"));
    WriteInfoRow(writer, "Row", String::Sprintf("partition %d, index %d", (int)mapping.instance.partition, (int)mapping.instance.index));
    writer->Begin(HtmlElement::TableRow);
    writer->Element(HtmlElement::TableData, "Table page");
    writer->Begin(HtmlElement::TableData);
    writer->AddAttr("href", worldLink + String::Sprintf("&table=%d", mapping.table.id));
    writer->Element(HtmlElement::Anchor, "Inspect table");
    writer->End(HtmlElement::TableData);
    writer->End(HtmlElement::TableRow);
    writer->End(HtmlElement::Table);

    // components that are staged for the entity but not in its table yet
    const Array<ComponentId> staged = world->GetStagedComponents(entity);
    if (staged.Size() > 0)
    {
        writer->LineBreak();
        writer->Element(HtmlElement::Heading2, String::Sprintf("Staged components (%d)", staged.Size()));
        writer->Text("These are queued to be added to the entity's table when the command queue runs.");
        String stagedNames;
        IndexT s;
        for (s = 0; s < staged.Size(); s++)
        {
            if (s > 0)
            {
                stagedNames.Append(", ");
            }
            stagedNames.Append(ComponentName(staged[s]));
        }
        writer->Text(stagedNames);
    }

    // -- component values, the same information the imgui world inspector shows --
    writer->Element(HtmlElement::Heading2, String::Sprintf("Components in table (%d)", (int)table.GetAttributes().Size()));
    const Array<MemDb::AttributeId>& attrs = table.GetAttributes();
    IndexT c;
    for (c = 0; c < attrs.Size(); c++)
    {
        const ComponentId component = attrs[c];
        MemDb::Attribute* attrDesc = MemDb::AttributeRegistry::GetAttribute(component);
        if (attrDesc == nullptr)
        {
            continue;
        }

        writer->Element(
            HtmlElement::Heading3,
            String::Sprintf(
                "%s (%d bytes%s)",
                attrDesc->name.IsValid() ? attrDesc->name.Value() : "(unknown)",
                (int)attrDesc->typeSize,
                (attrDesc->externalFlags & ComponentFlags::COMPONENTFLAG_DECAY) ? ", decays" : ""));

        if (attrDesc->typeSize == 0)
        {
            writer->Text("_flag_ component, its presence is the value.");
            continue;
        }

        byte* data = (byte*)world->GetInstanceBuffer(mapping.table, mapping.instance.partition, component);
        data += mapping.instance.index * attrDesc->typeSize;

        Array<String> lines;
        ComponentInspection::StringifyInspector(entity, component, data, lines);
        if (lines.IsEmpty())
        {
            writer->Text("(no inspectable fields)");
            continue;
        }

        writer->AddAttr("border", "1");
        writer->Begin(HtmlElement::Table);
        writer->AddAttr("bgcolor", "lightsteelblue");
        writer->Begin(HtmlElement::TableRow);
        writer->Element(HtmlElement::TableHeader, "Field");
        writer->Element(HtmlElement::TableHeader, "Value");
        writer->End(HtmlElement::TableRow);
        IndexT l;
        for (l = 0; l < lines.Size(); l++)
        {
            const IndexT equals = lines[l].FindCharIndex('=');
            if (equals != InvalidIndex)
            {
                String field = lines[l].ExtractRange(0, equals);
                String value = lines[l].ExtractToEnd(equals + 1);
                field.Trim(" ");
                value.Trim(" ");
                writer->Begin(HtmlElement::TableRow);
                writer->Element(HtmlElement::TableData, field);
                writer->Element(HtmlElement::TableData, value);
                writer->End(HtmlElement::TableRow);
            }
            else
            {
                writer->TableRow2("", lines[l]);
            }
        }
        writer->End(HtmlElement::Table);
    }

    writer->Close();
    request->SetStatus(HttpStatus::OK);
}

} // namespace Debug
