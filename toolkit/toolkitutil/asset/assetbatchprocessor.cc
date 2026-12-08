//------------------------------------------------------------------------------
//  assetexporter.cc
//  (C) 2015-2016 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "assetbatchprocessor.h"
#include "io/ioserver.h"
#include "io/assignregistry.h"
#include "toolkitutil/toolkitconsolehandler.h"
#include "nflatbuffer/flatbufferinterface.h"
#include "toolkitutil/text.h"
#include "io/jsonreader.h"
#include "db/dataset.h"
#include "db/sqlite3/sqlite3factory.h"

#include "nflatbuffer/flatbufferinterface.h"
#include "nflatbuffer/nebula_flat.h"
#include "flat/model.h"
#include "assetpackager.h"
#include "assetimporter.h"
#include "navbuild/navmeshasset.h"

using namespace Util;
using namespace IO;
namespace ToolkitUtil
{
__ImplementClass(ToolkitUtil::AssetBatchProcessor, 'ASEX', Core::RefCounted);

//------------------------------------------------------------------------------
/**
*/
AssetBatchProcessor::AssetBatchProcessor() :
    packageMode(All),
    importMode(None)
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
AssetBatchProcessor::~AssetBatchProcessor()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
void
AssetBatchProcessor::UpdateSource()
{
    this->RecurseValidateIntermediates("intermediate:");
}

//------------------------------------------------------------------------------
/**
*/
void
AssetBatchProcessor::ProcessFile(const IO::URI& file)
{
    Util::String const ext = file.AsString().GetFileExtension();
    Util::String fileName = file.AsString().ExtractFileName();
    fileName.StripFileExtension();

    //------------------------------------------------------------------------------
    /**
        BATCH IMPORTING
    */
    //------------------------------------------------------------------------------
    // ExtractDirName returns the whole string if there is no slash, which is the case for files in the root folder
    const auto relativeFolder = [](const Util::String& path) -> Util::String
    {
        return path.FindCharIndex('/') != InvalidIndex ? path.ExtractDirName() : Util::String();
    };
    Util::String relativeFolderPathForSource = relativeFolder(file.LocalPath().StripSubstring(IO::URI("src:").LocalPath()));

    // a model imported before is imported again with the flags and scale it was imported with, like reimporting it
    // in the editor does. A new one gets the defaults
    const auto modelSettings = [&](ToolkitUtil::ImportFlags& outFlags, float& outScale)
    {
        outFlags = ToolkitUtil::ImportFlags();
        outScale = 1.0f;
        IO::URI asset = Util::Format("work:%s/%s.nasset", relativeFolderPathForSource.AsCharPtr(), fileName.AsCharPtr());
        Ptr<IO::Stream> stream = IO::CreateStream(asset);
        stream->SetAccessMode(IO::Stream::ReadAccess);
        if (IO::FileExists(asset) && stream->Open())
        {
            const ToolkitUtil::ModelAsset* modelAsset = flatbuffers::GetRoot<ToolkitUtil::ModelAsset>(stream->MemoryMap());
            outFlags = (ToolkitUtil::ImportFlags)(ToolkitUtil::ImportFlags::ReplaceExistingMesh | ToolkitUtil::ImportFlagsFromOptimizationFlags((uint)modelAsset->flags()));
            outScale = modelAsset->scale();
            stream->MemoryUnmap();
            stream->Close();
        }
    };

    if ((this->importMode & ImportModes::FBX) && ext == "fbx")
    {
        bool force = this->force || (this->importMode & ImportModes::ForceFBX);
        ToolkitUtil::ImportFlags flags;
        float scale;
        modelSettings(flags, scale);
        ToolkitUtil::ImportFBX(file, Util::Format("work:%s", relativeFolderPathForSource.AsCharPtr()), flags, scale, this->logger, force);
    }

    if ((this->importMode & ImportModes::GLTF) && (ext == "gltf" || ext == "glb"))
    {
        bool force = this->force || (this->importMode & ImportModes::ForceGLTF);
        ToolkitUtil::ImportFlags flags;
        float scale;
        modelSettings(flags, scale);
        ToolkitUtil::ImportGLTF(file, Util::Format("work:%s", relativeFolderPathForSource.AsCharPtr()), flags, scale, this->logger, force);
    }

    if ((this->importMode & ImportModes::Images) && (ext == "tga" || ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "dds" || ext == "tif" || ext == "tiff"))
    {
        ToolkitUtil::TextureResourceT texture = ToolkitUtil::SetupTextureImportSettingsFromPath(file);
        ToolkitUtil::ImportTexture(file, Util::Format("work:%s", relativeFolderPathForSource.AsCharPtr()), texture, this->logger);
    }

    if ((this->importMode & ImportModes::Sound) && (ext == "wav" || ext == "ogg" || ext == "mp3"))
    {
        ToolkitUtil::ImportAudio(file, Util::Format("work:%s", relativeFolderPathForSource.AsCharPtr()), this->logger);
    }

    //------------------------------------------------------------------------------
    /**
        BATCH PACKAGING
    */
    //------------------------------------------------------------------------------
    Util::String relativeFolderPathForWork = relativeFolder(file.LocalPath().StripSubstring(IO::URI("work:").LocalPath()));

    // returns true if the exported file is missing or older than the work file
    auto needsPackaging = [&](PackageModes forceMode, const Util::String& dstFile) -> bool
    {
        return (this->packageMode & forceMode) || this->NeedsConversion(file.LocalPath(), dstFile);
    };
    auto logSkipped = [&]()
    {
        this->logger->Print("Skipping %s\n", Text(file.LocalPath()).Color(TextColor::Blue).AsCharPtr());
    };

    if (this->packageMode & PackageModes::Assets && ext == "nasset")
    {
        Ptr<IO::Stream> stream = IO::CreateStream(file);
        stream->SetAccessMode(IO::Stream::ReadAccess);
        if (stream->Open())
        {
            const void* data = stream->MemoryMap();

            ToolkitUtil::ModelAssetT modelAsset;
            Flat::FlatbufferInterface::DeserializeFlatbuffer<ToolkitUtil::ModelAsset>(modelAsset, (const uint8_t*)data);

            Util::String fileNameNoExt = file.LocalPath().ExtractFileName();
            fileNameNoExt.StripFileExtension();

            bool packaged = false;
            if (modelAsset.mesh != nullptr)
            {
                Util::String dstFolder = Util::String::Sprintf("msh:%s", relativeFolderPathForWork.AsCharPtr());
                IO::CreateDirectory(dstFolder);
                Util::String dstFile = Util::String::Sprintf("%s%s.nvx", dstFolder.AsCharPtr(), fileNameNoExt.AsCharPtr());
                if (needsPackaging(PackageModes::ForceAssets, dstFile))
                {
                    packaged = true;
                    ToolkitUtil::PackageMesh(modelAsset.mesh.get(), fileNameNoExt, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
                }
            }
            if (modelAsset.animation != nullptr)
            {
                Util::String dstFolder = Util::String::Sprintf("ani:%s", relativeFolderPathForWork.AsCharPtr());
                IO::CreateDirectory(dstFolder);
                Util::String dstFile = Util::String::Sprintf("%s%s.nax", dstFolder.AsCharPtr(), fileNameNoExt.AsCharPtr());
                if (needsPackaging(PackageModes::ForceAssets, dstFile))
                {
                    packaged = true;
                    ToolkitUtil::BuildClips(modelAsset.animation.get(), modelAsset.clip_sections, modelAsset.clip_events, this->logger);
                    ToolkitUtil::PackageAnimation(modelAsset.animation.get(), fileNameNoExt, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
                }
            }
            if (modelAsset.skeleton != nullptr)
            {
                Util::String dstFolder = Util::String::Sprintf("ske:%s", relativeFolderPathForWork.AsCharPtr());
                IO::CreateDirectory(dstFolder);
                Util::String dstFile = Util::String::Sprintf("%s%s.nsk", dstFolder.AsCharPtr(), fileNameNoExt.AsCharPtr());
                if (needsPackaging(PackageModes::ForceAssets, dstFile))
                {
                    packaged = true;
                    ToolkitUtil::PackageSkeleton(modelAsset.skeleton.get(), fileNameNoExt, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
                }
            }
            if (modelAsset.physics != nullptr)
            {
                Util::String dstFolder = Util::String::Sprintf("phys:%s", relativeFolderPathForWork.AsCharPtr());
                IO::CreateDirectory(dstFolder);
                Util::String dstFile = Util::String::Sprintf("%s%s.actor", dstFolder.AsCharPtr(), fileNameNoExt.AsCharPtr());
                ToolkitUtil::PackagePhysics(modelAsset.physics.get(), fileNameNoExt, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
            }
            if (modelAsset.scene != nullptr)
            {
                Util::String dstFolder = Util::String::Sprintf("mdl:%s", relativeFolderPathForWork.AsCharPtr());
                IO::CreateDirectory(dstFolder);
                Util::String dstFile = Util::String::Sprintf("%s%s.n3", dstFolder.AsCharPtr(), fileNameNoExt.AsCharPtr());
                if (needsPackaging(PackageModes::ForceAssets, dstFile))
                {
                    packaged = true;
                    ToolkitUtil::BuildJointMasks(modelAsset.scene.get(), modelAsset.skeleton.get(), modelAsset.joint_masks, this->logger);
                    ToolkitUtil::PackageModel(modelAsset.scene.get(), fileNameNoExt, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
                }
            }

            if (!packaged)
            {
                logSkipped();
            }

            stream->MemoryUnmap();
            stream->Close();
        }
    }
    if ((this->packageMode & PackageModes::Textures) && ext == "natex")
    {
        Util::String dstFolder = Util::String::Sprintf("tex:%s", relativeFolderPathForWork.AsCharPtr());
        Util::String dstFile = Util::String::Sprintf("%s%s.dds", dstFolder.AsCharPtr(), fileName.AsCharPtr());
        if (needsPackaging(PackageModes::ForceTextures, dstFile))
        {
            ToolkitUtil::PackageTextureFile(file, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
        }
        else
        {
            logSkipped();
        }
    }
    else if ((this->packageMode & PackageModes::Materials) && ext == "namat")
    {
        Util::String dstFolder = Util::String::Sprintf("mat:%s", relativeFolderPathForWork.AsCharPtr());
        Util::String dstFile = Util::String::Sprintf("%s%s.mat", dstFolder.AsCharPtr(), fileName.AsCharPtr());
        if (needsPackaging(PackageModes::ForceMaterials, dstFile))
        {
            ToolkitUtil::PackageMaterialFile(file, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
        }
        else
        {
            logSkipped();
        }
    }
    else if ((this->packageMode & PackageModes::Particles) && ext == "napar")
    {
        Util::String dstFolder = Util::String::Sprintf("par:%s", relativeFolderPathForWork.AsCharPtr());
        Util::String dstFile = Util::String::Sprintf("%s%s", dstFolder.AsCharPtr(), fileName.AsCharPtr());
        ToolkitUtil::PackageParticleFile(file, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
    }
    else if ((this->packageMode & PackageModes::Audio) && ext == "naaud")
    {
        Util::String dstFolder = Util::String::Sprintf("audio:%s", relativeFolderPathForWork.AsCharPtr());
        Util::String dstFile = Util::String::Sprintf("%s%s", dstFolder.AsCharPtr(), fileName.AsCharPtr());
        ToolkitUtil::PackageAudioFile(file, dstFolder, ToolkitUtil::Platform::Code::Win32, this->logger);
    }
    else if ((this->packageMode & PackageModes::Assets) && ext == "nater")
    {
        // a terrain is read as it is written, the export is a copy
        const Util::String dstFile = relativeFolderPathForWork.IsEmpty()
            ? Util::String::Sprintf("ter:%s.nater", fileName.AsCharPtr())
            : Util::String::Sprintf("ter:%s/%s.nater", relativeFolderPathForWork.AsCharPtr(), fileName.AsCharPtr());
        if (needsPackaging(PackageModes::ForceAssets, dstFile))
        {
            IO::CreateDirectory(IO::URI(dstFile).LocalPath().ExtractDirName());
            if (IO::CopyFile(file, dstFile))
                this->logger->Print("%s -> %s\n", file.LocalPath().AsCharPtr(), IO::URI(dstFile).LocalPath().AsCharPtr());
            else
                this->logger->Error("Could not copy %s to %s\n", file.LocalPath().AsCharPtr(), IO::URI(dstFile).LocalPath().AsCharPtr());
        }
        else
        {
            logSkipped();
        }
    }
    else if ((this->packageMode & PackageModes::Navigation) && ext == "nanav")
    {
        // baked by ProcessNavMeshes, once the meshes and textures the navmesh reads are exported
        const Util::String dstFile = relativeFolderPathForWork.IsEmpty()
            ? Util::String::Sprintf("nav:%s.navmesh", fileName.AsCharPtr())
            : Util::String::Sprintf("nav:%s/%s.navmesh", relativeFolderPathForWork.AsCharPtr(), fileName.AsCharPtr());
        bool queued = false;
        for (const auto& pending : this->pendingNavMeshes)
        {
            queued |= pending.Key() == file;
        }
        if (!queued)
        {
            this->pendingNavMeshes.Append(Util::KeyValuePair<IO::URI, Util::String>(file, dstFile));
        }
    }

    // print progress per file instead of collecting everything until the end
    this->logger->Flush();
}

//------------------------------------------------------------------------------
/**
*/
void
AssetBatchProcessor::ProcessDir(const Util::String& dir)
{
    // Scan depth first
    Array<String> folders = IO::ListDirectories(dir, "*");
    IndexT folderIndex;
    for (folderIndex = 0; folderIndex < folders.Size(); folderIndex++)
    {
        this->ProcessDir(Util::Format("%s/%s", dir.AsCharPtr(), folders[folderIndex].AsCharPtr()));
    }

    n_printf("\n----------------- Batching asset directory %s -----------------\n", Text(URI(dir).LocalPath()).Color(TextColor::Blue).Style(FontMode::Bold).AsCharPtr());

    IndexT fileIndex;
    ToolLog log(dir);
    Ptr<ToolkitUtil::ToolkitConsoleHandler> console = ToolkitUtil::ToolkitConsoleHandler::Instance();

    Array<String> files = IO::ListFiles(dir, "*");

    Array<String> fbxFiles, gltfFiles, imageFiles, soundFiles, modelFiles, textureFiles, materialFiles, particleFiles, audioFiles, navMeshFiles, terrainFiles;
    for (const auto& file : files)
    {
        if (file.GetFileExtension() == "fbx")
        {
            fbxFiles.Append(file);
        }
        else if (file.GetFileExtension() == "gltf" || file.GetFileExtension() == "glb")
        {
            gltfFiles.Append(file);
        }
        else if (
            file.GetFileExtension() == "png" || 
            file.GetFileExtension() == "jpg" || 
            file.GetFileExtension() == "jpeg" || 
            file.GetFileExtension() == "tga" || 
            file.GetFileExtension() == "dds" || 
            file.GetFileExtension() == "exr" ||
            file.GetFileExtension() == "bmp" ||
            file.GetFileExtension() == "tif" ||
            file.GetFileExtension() == "tiff")
        {
            imageFiles.Append(file);
        }
        else if (file.GetFileExtension() == "wav" || file.GetFileExtension() == "mp3" || file.GetFileExtension() == "ogg")
        {
            soundFiles.Append(file);
        }
        else if (file.GetFileExtension() == "nasset")
        {
            modelFiles.Append(file);
        }
        else if (file.GetFileExtension() == "natex")
        {
            textureFiles.Append(file);
        }
        else if (file.GetFileExtension() == "namat")
        {
            materialFiles.Append(file);
        }
        else if (file.GetFileExtension() == "napar")
        {
            particleFiles.Append(file);
        }
        else if (file.GetFileExtension() == "naaud")
        {
            audioFiles.Append(file);
        }
        else if (file.GetFileExtension() == "nanav")
        {
            navMeshFiles.Append(file);
        }
        else if (file.GetFileExtension() == "nater")
        {
            terrainFiles.Append(file);
        }
    }
    if (this->importMode & ImportModes::FBX)
    {
        // import FBX files
        this->logger->Print("\nFBXs -----------\n");
        if (fbxFiles.IsEmpty())
        {
            this->logger->Print("Nothing to import\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < fbxFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + fbxFiles[fileIndex]);
            }
        }
    }

    if (this->importMode & ImportModes::GLTF)
    {
        // import GLTF files
        this->logger->Print("\nGLTFs -----------\n");
        if (gltfFiles.IsEmpty())
        {
            this->logger->Print("Nothing to import\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < gltfFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + gltfFiles[fileIndex]);
            }
        }
    }

    if (this->importMode & ImportModes::Images)
    {
        // import image files
        this->logger->Print("\nImages -----------\n");
        if (imageFiles.IsEmpty())
        {
            this->logger->Print("Nothing to import\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < imageFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + imageFiles[fileIndex]);
            }
        }
    }

    if (this->importMode & ImportModes::Sound)
    {
        // import sound files
        this->logger->Print("\nSound -----------\n");
        if (soundFiles.IsEmpty())
        {
            this->logger->Print("Nothing to import\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < soundFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + soundFiles[fileIndex]);
            }
        }
    }

    if (this->packageMode & PackageModes::Assets)
    {
        // export models
        this->logger->Print("\nAssets --------------\n");
        if (modelFiles.IsEmpty())
        {
            this->logger->Print("Nothing to package\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < modelFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + modelFiles[fileIndex]);
            }
        }
    }

    if (this->packageMode & PackageModes::Textures)
    {
        // export textures
        this->logger->Print("\nTextures ------------\n");
        if (textureFiles.IsEmpty())
        {
            this->logger->Print("Nothing to package\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < textureFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + textureFiles[fileIndex]);
            }
        }
    }

    if (this->packageMode & PackageModes::Materials)
    {
        this->logger->Print("\nMaterials ------------\n");
        if (materialFiles.IsEmpty())
        {
            this->logger->Print("Nothing to package\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < materialFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + materialFiles[fileIndex]);
            }
        }
    }

    if (this->packageMode & PackageModes::Particles)
    {
        this->logger->Print("\nParticles ------------\n");
        if (particleFiles.IsEmpty())
        {
            this->logger->Print("Nothing to package\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < particleFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + particleFiles[fileIndex]);
            }
        }
    }

    if (this->packageMode & PackageModes::Audio)
    {
        this->logger->Print("\nAudio ---------------\n");
        if (audioFiles.IsEmpty())
        {
            this->logger->Print("Nothing to package\n");
        }
        else
        {
            for (fileIndex = 0; fileIndex < audioFiles.Size(); fileIndex++)
            {
                this->ProcessFile(dir + "/" + audioFiles[fileIndex]);
            }
        }
    }

    if ((this->packageMode & PackageModes::Assets) && !terrainFiles.IsEmpty())
    {
        this->logger->Print("\nTerrains -----------\n");
        for (fileIndex = 0; fileIndex < terrainFiles.Size(); fileIndex++)
        {
            this->ProcessFile(dir + "/" + terrainFiles[fileIndex]);
        }
    }

    if (this->packageMode & PackageModes::Navigation)
    {
        // only queued here, ProcessNavMeshes bakes them
        for (fileIndex = 0; fileIndex < navMeshFiles.Size(); fileIndex++)
        {
            this->ProcessFile(dir + "/" + navMeshFiles[fileIndex]);
        }
    }

    this->messages.Append(log);
    this->sourceDir = "";
    this->logger->Flush();
}

//------------------------------------------------------------------------------
/**
*/
void
AssetBatchProcessor::ProcessNavMeshes()
{
    if (this->pendingNavMeshes.IsEmpty())
    {
        return;
    }
    this->logger->Print("\nNavmeshes ---------------\n");
    const bool force = this->force || (this->packageMode & PackageModes::ForceNavigation);
    for (const auto& pending : this->pendingNavMeshes)
    {
        const IO::URI& workFile = pending.Key();
        switch (Navigation::Build::BakeNavMesh(workFile, pending.Value(), force))
        {
            case Navigation::Build::BakeResult::Baked:
                this->logger->Print("Baked %s\n", Text(workFile.LocalPath()).Color(TextColor::Green).AsCharPtr());
                break;
            case Navigation::Build::BakeResult::UpToDate:
                this->logger->Print("Skipping %s\n", Text(workFile.LocalPath()).Color(TextColor::Blue).AsCharPtr());
                break;
            case Navigation::Build::BakeResult::Failed:
                this->logger->Error("Failed to bake %s\n", workFile.LocalPath().AsCharPtr());
                break;
        }
        this->logger->Flush();
    }
    this->pendingNavMeshes.Clear();
}

//------------------------------------------------------------------------------
/**
*/
void
AssetBatchProcessor::ProcessAll(const Util::String& source)
{
    IndexT folderIndex;
    Array<String> folders = ListDirectories(source, "*");
    for (folderIndex = 0; folderIndex < folders.Size(); folderIndex++)
    {
        this->ProcessDir(source + folders[folderIndex]);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
AssetBatchProcessor::ProcessList(const Util::Array<Util::String>& files)
{
    for (Array<String>::Iterator iter = files.Begin(); iter != files.End(); iter++)
    {
        const Util::String& str = *iter;
        if (IO::FileExists(str))
        {
            this->ProcessFile(str);
        }
        else if (IO::DirectoryExists(str))
        {
            Array<String> filesInFolder = ListFiles(str, "*");
            filesInFolder.AppendArray(ListDirectories(str, "*"));
            for (auto& f : filesInFolder)
                f = str + "/" + f;
            this->ProcessList(filesInFolder);
        }
    }
}


} // namespace ToolkitUtil
