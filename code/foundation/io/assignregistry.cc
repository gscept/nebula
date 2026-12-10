//------------------------------------------------------------------------------
//  assignregistry.cc
//  (C) 2008 Radon Labs GmbH
//  (C) 2013-2020 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------

#include "io/assignregistry.h"
#include "io/fswrapper.h"
#include "io/ioserver.h"
#include "io/projectlocator.h"
#include "core/coreserver.h"
#include "db/sqlite3/sqlite3factory.h"
#include "db/dataset.h"

namespace IO
{
__ImplementClass(IO::AssignRegistry, 'ASRG', Core::RefCounted);
__ImplementInterfaceSingleton(IO::AssignRegistry);

using namespace Util;

//------------------------------------------------------------------------------
/**
*/
AssignRegistry::AssignRegistry() :
    isValid(false)
{
    __ConstructInterfaceSingleton;
}

//------------------------------------------------------------------------------
/**
*/
AssignRegistry::~AssignRegistry()
{
    if (this->IsValid())
    {
        this->Discard();
    }
    __DestructInterfaceSingleton;
}

//------------------------------------------------------------------------------
/**
*/
void
AssignRegistry::Setup()
{
    this->critSect.Enter();

    n_assert(!this->IsValid());
    this->isValid = true;
    this->SetupSystemAssigns();
    this->SetupProjectAssigns();

    // Read the resource table and populate URN -> URI lookup map
    IO::URI resTableUri("export:resource_mappings.sqlite");
    
    this->critSect.Leave();
}

//------------------------------------------------------------------------------
/**
*/
void
AssignRegistry::Discard()
{
    this->critSect.Enter();
    
    n_assert(this->IsValid());
    this->assignTable.Clear();
    this->isValid = false;
    
    this->critSect.Leave();
}

//------------------------------------------------------------------------------
/**
*/
bool
AssignRegistry::IsValid() const
{
    return this->isValid;
}

//------------------------------------------------------------------------------
/**
*/
void
AssignRegistry::SetupSystemAssigns()
{
    this->critSect.Enter();

    n_assert(this->IsValid()); 
    
    String homeLocation = FSWrapper::GetHomeDirectory();
    if (homeLocation.IsValid())
    {
        this->SetAssign(Assign("home", homeLocation));
    }

    String binLocation = FSWrapper::GetBinDirectory();
    if (binLocation.IsValid())
    {
        this->SetAssign(Assign("bin", binLocation));
    }
    String tempLocation = FSWrapper::GetTempDirectory();
    if (tempLocation.IsValid())
    {
        this->SetAssign(Assign("temp", tempLocation));
    }
    String userLocation = FSWrapper::GetUserDirectory();
    if (userLocation.IsValid())
    {
        this->SetAssign(Assign("user", userLocation));
    }
    
    String appDataLocation = FSWrapper::GetAppDataDirectory();
    if (appDataLocation.IsValid())
    {
        this->SetAssign(Assign("appdata", appDataLocation));
    }

    #if __WIN32__
    String programsLocation = FSWrapper::GetProgramsDirectory();
    if (programsLocation.IsValid())
    {
        this->SetAssign(Assign("programs", programsLocation));
    }
    #endif

    this->critSect.Leave();
}    

//------------------------------------------------------------------------------
/**
*/
void
AssignRegistry::SetupProjectAssigns()
{
    this->critSect.Enter();
        
    n_assert(this->IsValid());

    String rootDir = Core::CoreServer::Instance()->GetRootDirectory().AsString();
    this->SetAssign(Assign("root", rootDir));
    // development builds know where the build put this project's assets
    String exportRoot = ProjectLocator::GetExportRoot();
    if (!exportRoot.IsEmpty())
    {
        this->SetAssign(Assign("export", exportRoot));
    }
    else
    {
        this->SetAssign(Assign("export", "root:export"));
    }
    
    // setup content assigns
    this->SetAssign(Assign("msh",   "export:meshes"));
    // 'scene:' names compiled scenes ('.nscn') under 'export:scenes' in a running game. An
    // editing process overrides this to point at the authored folder instead, which is how one
    // name, 'scene:name.scn', works on both sides
    this->SetAssign(Assign("scene", "export:scenes"));
    this->SetAssign(Assign("ani",   "export:anims"));
    this->SetAssign(Assign("ske",   "export:skeletons"));
#if PUBLIC_BUILD
    this->SetAssign(Assign("data",  "export:data"));        
#else
    this->SetAssign(Assign("data", "root:data"));
#endif
    this->SetAssign(Assign("video", "export:video"));
    this->SetAssign(Assign("db",    "export:db"));
    this->SetAssign(Assign("audio", "export:audio"));
    this->SetAssign(Assign("shd",   "export:shaders"));
    this->SetAssign(Assign("tex",   "export:textures"));
    this->SetAssign(Assign("frame", "export:frame"));
    this->SetAssign(Assign("mdl",   "export:models"));
    this->SetAssign(Assign("phys",  "export:physics"));
    this->SetAssign(Assign("audio", "export:audio"));    
    this->SetAssign(Assign("mat",   "export:materials"));
    this->SetAssign(Assign("sur",   "export:surfaces"));
    this->SetAssign(Assign("mat",   "export:materials"));
    this->SetAssign(Assign("par",   "export:particles"));
    this->SetAssign(Assign("scr",   "data:scripts"));
    this->SetAssign(Assign("gui",   "data:gui"));
    this->SetAssign(Assign("tbl", "export:data/tables"));
    
    // baked nav meshes are exported like every other asset, tools that never run the navigation feature resolve them too
    this->SetAssign(Assign("nav",   "export:navigation"));
    // terrain files, folder:file:ter, copied there from work by the batcher
    this->SetAssign(Assign("ter",   "export:terrain"));

    // setup special system assigns (for placeholders, etc...)
    this->SetAssign(Assign("sysmsh",    "msh:system"));
    this->SetAssign(Assign("systex",    "tex:system"));
    this->SetAssign(Assign("sysani",    "ani:system"));
    this->SetAssign(Assign("sysmdl",    "mdl:system"));
    this->SetAssign(Assign("sysmat",    "mat:system"));
    this->SetAssign(Assign("syssur",    "sur:system"));
    this->SetAssign(Assign("sysphys",   "phys:system"));

    this->SetAssign(Assign("config", "data:config"));

    // tools assigns
    String toolkitRoot = ProjectLocator::GetToolkitRoot();
    if (!toolkitRoot.IsEmpty())
    {
        this->SetAssign(Assign("tool", toolkitRoot));
    }
    else
    {
        this->SetAssign(Assign("tool", Core::CoreServer::Instance()->GetToolDirectory().AsString()));
    }

    // the project assign is the directory the project info file lives in
    String projectRoot = ProjectLocator::GetProjectRoot();
    if (!projectRoot.IsEmpty())
    {
        this->SetAssign(Assign("proj", projectRoot));
    }
    else
    {
        this->SetAssign(Assign("proj", "root:"));
    }
    

    this->critSect.Leave();
}

//------------------------------------------------------------------------------
/**
*/
void
AssignRegistry::SetAssign(const Assign& assign)
{
    this->critSect.Enter();

    n_assert(this->IsValid());
    if (this->HasAssign(assign.GetName()))
    {
        this->ClearAssign(assign.GetName());
    }
    this->assignTable.Add(assign);
    
    this->critSect.Leave();
}

//------------------------------------------------------------------------------
/**
*/
bool
AssignRegistry::HasAssign(const String& assignName) const
{
    this->critSect.Enter();
    n_assert(assignName.IsValid());
    bool result = this->assignTable.Contains(assignName);
    this->critSect.Leave();
    return result;
}

//------------------------------------------------------------------------------
/**
*/
String
AssignRegistry::GetAssign(const String& assignName) const
{
    this->critSect.Enter();

    n_assert(assignName.IsValid());
    n_assert(this->HasAssign(assignName));
    String result = this->assignTable[assignName];
    
    this->critSect.Leave();
    return result;
}

//------------------------------------------------------------------------------
/**
*/
void
AssignRegistry::ClearAssign(const String& assignName)
{
    this->critSect.Enter();

    n_assert(assignName.IsValid());
    n_assert(this->HasAssign(assignName));
    this->assignTable.Erase(assignName);

    this->critSect.Leave();
}

//------------------------------------------------------------------------------
/**
*/
Array<Assign>
AssignRegistry::GetAllAssigns() const
{
    this->critSect.Enter();

    StackArray<KeyValuePair<String,String>, 1> content = this->assignTable.Content();
    Array<Assign> assigns(content.Size(), 0);
    IndexT i;
    for (i = 0; i < content.Size(); i++)
    {
        assigns.Append(Assign(content[i].Key(), content[i].Value()));
    }

    this->critSect.Leave();
    return assigns;
}

//------------------------------------------------------------------------------
/**
    Resolves all assigns from an URI returning an URI. It is allowed to
    "stack" assigns, which means, defining an assign as pointing to
    another assign.
*/
URI
AssignRegistry::ResolveAssigns(const URI& uri) const
{
    this->critSect.Enter();
    URI resolvedUri = this->ResolveAssignsInString(uri.AsString());
    this->critSect.Leave();
    return resolvedUri;
}

//------------------------------------------------------------------------------
/**
    Resolves all assigns from a URI. It is allowed to
    "stack" assigns, which means, defining an assign as pointing to
    another assign.s
*/
String
AssignRegistry::ResolveAssignsInString(const String& uriString) const
{
    this->critSect.Enter();
    String result = uriString;
    
    // check for assigns
    int colonIndex;
    while ((colonIndex = result.FindCharIndex(':', 0)) > 0)
    {
        // special case: ignore one-caracter "assigns" because they are 
        // really DOS drive letters
        if (colonIndex > 1)
        {
            String assignString = result.ExtractRange(0, colonIndex);
            
            // ignore unknown assigns, because these may be part of an URI
            if (this->HasAssign(assignString))
            {
                String postAssignString = result.ExtractRange(colonIndex + 1, result.Length() - (colonIndex + 1));
                String replace = this->GetAssign(assignString);
                if (!replace.IsEmpty())
                {
                    if (replace[replace.Length()-1] != ':'
                        && (replace[replace.Length()-1] != '/'
                        || replace[replace.Length()-2] != ':'))
                    {
                        replace.Append("/");
                    }
                    replace.Append(postAssignString);
                }
                result = replace;
            }
            else break;
        }
        else break;
    }
    result.ConvertBackslashes();
    result.TrimRight("/");
    this->critSect.Leave();
    return result;
}

//------------------------------------------------------------------------------
/**
*/
void
AssignRegistry::PrintAll() const
{
    this->critSect.Enter();
    auto keys = this->assignTable.KeysAsArray();
    for (int i = 0; i < keys.Size(); i++)
    {
        Util::String assign = this->assignTable[keys[i]];
        Util::String path = IO::URI(this->assignTable[keys[i]]).LocalPath();
        n_printf("%-10s  =>   %-24s  =>  %s\n", (keys[i] + ":").AsCharPtr(), assign.AsCharPtr(), path.AsCharPtr());
    }
    this->critSect.Leave();
}

} // namespace IO
