//------------------------------------------------------------------------------
//  posixfswrapper.cc
//  (C) 2006 Radon Labs GmbH
//  (C) 2013-2018 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "io/posix/posixfswrapper.h"
#include "io/projectlocator.h"
#include "core/sysfunc.h"

#include <errno.h>
#include <dirent.h>
#include <fnmatch.h>
#include <unistd.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <signal.h>
#include <pwd.h>
#include <atomic>
#include <mutex>

#ifdef __APPLE__
namespace CoreFoundation {
    #include <CoreFoundation/CoreFoundation.h>
}
#endif

namespace Posix
{

using namespace Util;
using namespace Core;
using namespace IO;

//------------------------------------------------------------------------------
/**
    Open a file using the Posix function CreateFile(). Returns a handle
    to the file which must be passed to the other PosixFSWrapper file methods.
    If opening the file fails, the function will return 0. The filename
    must be a native Posix path (no assigns, etc...).
*/
PosixFSWrapper::Handle
PosixFSWrapper::OpenFile(const String& path, Stream::AccessMode accessMode, Stream::AccessPattern accessPattern)
{
    const char * mode;
    switch (accessMode)
    {
        case Stream::ReadAccess:
            mode = "r";
            break;

        case Stream::WriteAccess:
            mode = "w";
            break;

        case Stream::ReadWriteAccess:
            mode = "w+";
            break;
        case Stream::AppendAccess:
            mode = "a";
            break;
    }

    // open/create the file
    PosixFSWrapper::Handle handle = fopen(path.AsCharPtr(), mode);
    return handle;
}

//------------------------------------------------------------------------------
/**
    Closes a file opened by PosixFSWrapper::OpenFile().
*/
void
PosixFSWrapper::CloseFile(Handle handle)
{
    n_assert(0 != handle);
    fclose(handle);
}

//------------------------------------------------------------------------------
/**
    Write data to a file.
*/
void
PosixFSWrapper::Write(Handle handle, const void* buf, Stream::Size numBytes)
{
    n_assert(0 != handle);
    n_assert(buf != 0);
    n_assert(numBytes > 0);
    Stream::Size bytesWritten = fwrite(buf, 1, numBytes, handle);
    if (bytesWritten != numBytes)
    {
        n_error("PosixFSWrapper: Write() failed\n");
    }
}

//------------------------------------------------------------------------------
/**
    Read data from a file, returns number of bytes read.
*/
Stream::Size
PosixFSWrapper::Read(Handle handle, void* buf, Stream::Size numBytes)
{
    n_assert(0 != handle);
    n_assert(buf != 0);
    n_assert(numBytes > 0);
    Stream::Size bytesRead = fread(buf, 1, numBytes, handle);
    if (bytesRead == 0)
    {
        if(0 != ferror(handle))
        {
            n_error("PosixFSWrapper: Read() failed!\n");
        }
    }
    return bytesRead;
}

//------------------------------------------------------------------------------
/**
*/
namespace
{

/// a mapped file the fault handler knows about, a size of 0 marks a free slot
struct MappedRange
{
    std::atomic<uintptr_t> start;
    std::atomic<size_t> size;
};

const int MaxMappedRanges = 65536;
MappedRange mappedRanges[MaxMappedRanges];
// one past the last slot that was ever used, the handler searches up to here
std::atomic<int> mappedRangesEnd{ 0 };
int freeMappedRanges[MaxMappedRanges];
int numFreeMappedRanges = 0;
std::mutex mappedRangesLock;

std::atomic<bool> mappedFileFaultsCaught{ false };
std::atomic<SizeT> mappedFileFaults{ 0 };
struct sigaction previousBusAction;
uintptr_t pageSize = 4096;

//------------------------------------------------------------------------------
/**
    Remembers a mapping, so the fault handler can tell its faults from other ones.
    A mapping that doesn't fit into the table is left out, its faults raise SIGBUS as before.
*/
void
AddMappedRange(char* buf, size_t size)
{
    std::lock_guard<std::mutex> lock(mappedRangesLock);
    int slot;
    if (numFreeMappedRanges > 0)
    {
        slot = freeMappedRanges[--numFreeMappedRanges];
    }
    else if (mappedRangesEnd.load(std::memory_order_relaxed) < MaxMappedRanges)
    {
        slot = mappedRangesEnd.load(std::memory_order_relaxed);
    }
    else
    {
        return;
    }
    mappedRanges[slot].start.store((uintptr_t)buf, std::memory_order_relaxed);
    mappedRanges[slot].size.store(size, std::memory_order_release);
    if (slot == mappedRangesEnd.load(std::memory_order_relaxed))
    {
        mappedRangesEnd.store(slot + 1, std::memory_order_release);
    }
}

//------------------------------------------------------------------------------
/**
*/
void
RemoveMappedRange(char* buf)
{
    std::lock_guard<std::mutex> lock(mappedRangesLock);
    int end = mappedRangesEnd.load(std::memory_order_relaxed);
    for (int i = 0; i < end; i++)
    {
        if (mappedRanges[i].size.load(std::memory_order_relaxed) != 0 && mappedRanges[i].start.load(std::memory_order_relaxed) == (uintptr_t)buf)
        {
            mappedRanges[i].size.store(0, std::memory_order_release);
            freeMappedRanges[numFreeMappedRanges++] = i;
            return;
        }
    }
}

//------------------------------------------------------------------------------
/**
    A read past the end of a mapped file that was shrunk on disk raises SIGBUS. The pages from the
    fault to the end of the mapping are replaced with zeroed ones and the read is repeated.
    Any other SIGBUS goes to the handler that was installed before.
*/
void
MappedFileFault(int signal, siginfo_t* info, void* context)
{
    uintptr_t address = (uintptr_t)info->si_addr;
    int end = mappedRangesEnd.load(std::memory_order_acquire);
    for (int i = 0; i < end; i++)
    {
        size_t size = mappedRanges[i].size.load(std::memory_order_acquire);
        uintptr_t start = mappedRanges[i].start.load(std::memory_order_relaxed);
        if (size != 0 && address >= start && address < start + size)
        {
            uintptr_t from = address & ~(pageSize - 1);
            uintptr_t to = (start + size + pageSize - 1) & ~(pageSize - 1);
            void* zeros = mmap((void*)from, to - from, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
            if (zeros != MAP_FAILED)
            {
                mappedFileFaults.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            break;
        }
    }

    if ((previousBusAction.sa_flags & SA_SIGINFO) != 0)
    {
        previousBusAction.sa_sigaction(signal, info, context);
    }
    else if (previousBusAction.sa_handler != SIG_DFL && previousBusAction.sa_handler != SIG_IGN)
    {
        previousBusAction.sa_handler(signal);
    }
    else
    {
        sigaction(SIGBUS, &previousBusAction, nullptr);
        if (info->si_code <= 0)
        {
            // sent by a process, it doesn't repeat by itself
            raise(signal);
        }
        // a fault repeats when the handler returns, and then gets the previous treatment
    }
}

} // namespace

//------------------------------------------------------------------------------
/**
    The file can be closed after this, the mapping keeps its own reference to it.
*/
char*
PosixFSWrapper::Map(Handle h, IO::Stream::AccessMode accessMode, IO::Stream::Size& mappedSize)
{
    int fd = fileno(h);
    n_assert(fd >= 0);

    IO::Stream::Size fileSize = GetFileSize(h);
    n_assert(fileSize > 0);

    void* buffer = mmap(0, fileSize, PROT_READ, MAP_PRIVATE, fd, 0);
    n_assert(buffer != MAP_FAILED);
    AddMappedRange((char*)buffer, fileSize);

    mappedSize = fileSize;
    return (char*)buffer;
}

//------------------------------------------------------------------------------
/**
*/
void 
PosixFSWrapper::Unmap(char* buf, IO::Stream::Size mappedSize)
{
    RemoveMappedRange(buf);
    int ret = munmap(buf, mappedSize);
    n_assert(ret==0);
}

//------------------------------------------------------------------------------
/**
    Meant for tools that keep files mapped while other programs rewrite them, like the editor while
    assets are batched. A read of a shrunk file returns zeros, the resource has to be reloaded anyway.
*/
void
PosixFSWrapper::CatchMappedFileFaults()
{
    if (mappedFileFaultsCaught.exchange(true))
    {
        return;
    }
    pageSize = (uintptr_t)sysconf(_SC_PAGESIZE);

    struct sigaction action = {};
    action.sa_sigaction = MappedFileFault;
    action.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&action.sa_mask);
    int ret = sigaction(SIGBUS, &action, &previousBusAction);
    n_assert(ret == 0);
}

//------------------------------------------------------------------------------
/**
*/
SizeT
PosixFSWrapper::GetMappedFileFaults()
{
    return mappedFileFaults.load(std::memory_order_relaxed);
}
//------------------------------------------------------------------------------
/**
    Seek in a file.
*/
void
PosixFSWrapper::Seek(Handle handle, Stream::Offset offset, Stream::SeekOrigin orig)
{
    n_assert(0 != handle);
    int moveMethod;
    switch (orig)
    {
        case Stream::Begin:
            moveMethod = SEEK_SET;
            break;
        case Stream::Current:
            moveMethod = SEEK_CUR;
            break;
        case Stream::End:
            moveMethod = SEEK_END;
            break;
        default:
            // can't happen
            moveMethod = SEEK_SET;
            break;
    }
    fseeko(handle, offset, moveMethod);
}

//------------------------------------------------------------------------------
/**
    Get current position in file.
*/
Stream::Position
PosixFSWrapper::Tell(Handle handle)
{
    n_assert(0 != handle);
    return ftello(handle);
}

//------------------------------------------------------------------------------
/**
    Flush unwritten data to file.
*/
void
PosixFSWrapper::Flush(Handle handle)
{
    n_assert(0 != handle);
    fflush(handle);
}

//------------------------------------------------------------------------------
/**
    Returns true if current position is at end of file.
*/
bool
PosixFSWrapper::Eof(Handle handle)
{
    n_assert(0 != handle);
    if(feof(handle))
    {
        return true;
    }
    return Tell(handle) >= GetFileSize(handle);   
    
}

//------------------------------------------------------------------------------
/**
    Returns the size of a file in bytes.
*/
Stream::Size
PosixFSWrapper::GetFileSize(Handle handle)
{
    n_assert(0 != handle);
    struct stat s;
    fstat(fileno(handle), &s);
    return s.st_size;
}

//------------------------------------------------------------------------------
/**
    Returns the size of a file in bytes.
*/
Stream::Size
PosixFSWrapper::GetFileSize(const Util::String& path)
{
    n_assert(path.IsValid());
    struct stat s;
    int r = stat(path.AsCharPtr(), &s);
    if (0 != r)
    {
        return 0;
    }
    return s.st_size;
}


//------------------------------------------------------------------------------
/**
    Get file/folder io info via stat.
*/
bool 
PosixFSWrapper::GetIOInfo(const IO::URI& path, IO::IOStat& outInfo)
{
    n_assert(path.IsValid());
    struct stat s;
    int r = stat(path.LocalPath().AsCharPtr(), &s);
    if (0 != r)
    {
        return false;
    }
    outInfo.size = s.st_size;
    outInfo.accessTime.time = s.st_atim;
    outInfo.modifiedTime.time = s.st_mtim;
    outInfo.creationTime.time = s.st_ctim;
    return true;
}


//------------------------------------------------------------------------------
/**
    Set the read-only status of a file.
*/
void
PosixFSWrapper::SetReadOnly(const String& path, bool readOnly)
{
    n_assert(path.IsValid());
    struct stat s;
    int r = stat(path.AsCharPtr(), &s);
    if (0 != r)
    {
        return;
    }
    mode_t fileAttrs = s.st_mode;
    if (readOnly)
    {
        fileAttrs &= ~S_IWUSR;
    }
    else
    {
        fileAttrs |= S_IWUSR;
    }
    chmod(path.AsCharPtr(), fileAttrs);
}

//------------------------------------------------------------------------------
/**
    Get the read-only status of a file.
*/
bool
PosixFSWrapper::IsReadOnly(const String& path)
{
    n_assert(path.IsValid());
    struct stat s;
    int r = stat(path.AsCharPtr(), &s);
    if (0 == r)
    {
        if (s.st_mode & S_IWUSR)
        {
            return true;
        }
        else if ((s.st_gid == getegid()) && (s.st_mode & S_IWGRP))
        {
            return true;
        }
    }
    return false;
}

//------------------------------------------------------------------------------
/**
    try to check for a lock by trying to lock the file. inherently racey, but
    good enough in some situations
*/
bool
PosixFSWrapper::IsLocked(const Util::String& path)
{
    n_assert(path.IsValid());
    int h = open(path.AsCharPtr(), O_RDWR);
    bool locked = 0 == flock(h, LOCK_EX);
    close(h);
    return locked;
}

//------------------------------------------------------------------------------
/**
    Deletes a file. Returns true if the operation was successful. The delete
    will fail if the fail doesn't exist or the file is read-only.
*/
bool
PosixFSWrapper::DeleteFile(const String& path)
{
    n_assert(path.IsValid());
    return (0 == unlink(path.AsCharPtr()));    
}

//------------------------------------------------------------------------------
/**
    Renames a file or a directory. The target must not exist, which is what makes rename() a
    move here rather than a replace. Cross-device moves fail, like they do on Windows.
*/
bool
PosixFSWrapper::RenameFile(const Util::String& source, const Util::String& target)
{
    n_assert(source.IsValid());
    n_assert(target.IsValid());
    return (0 == rename(source.AsCharPtr(), target.AsCharPtr()));
}

//------------------------------------------------------------------------------
/**
*/
bool
PosixFSWrapper::ReplaceFile(const Util::String& source, const Util::String& target)
{
    return (0 == rename(source.AsCharPtr(), target.AsCharPtr()));
}

//------------------------------------------------------------------------------
/**
*/
bool
PosixFSWrapper::MoveFile(const Util::String& source, const Util::String& target)
{
    return (0 == rename(source.AsCharPtr(), target.AsCharPtr()));
}

//------------------------------------------------------------------------------
/**
    Delete an empty directory. Returns true if the operation was successful.
*/
bool
PosixFSWrapper::DeleteDirectory(const String& path)
{
    n_assert(path.IsValid());
    return (0 == rmdir(path.AsCharPtr()));
}

//------------------------------------------------------------------------------
/**
    Return true if a file exists.
*/
bool
PosixFSWrapper::FileExists(const String& path)
{
    n_assert(path.IsValid());
    struct stat s;
    int r = stat(path.AsCharPtr(), &s);
    if ((0 == r) && (false == (S_ISDIR(s.st_mode))))
    {
        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
    Return true if a directory exists.
*/
bool
PosixFSWrapper::DirectoryExists(const String& path)
{
    n_assert(path.IsValid());
    struct stat s;
    int r = stat(path.AsCharPtr(), &s);
    if ((0 == r) && (true == S_ISDIR(s.st_mode)))
    {
        return true;
    }
    return false;
}

//------------------------------------------------------------------------------
/**
*/
String
PosixFSWrapper::GetCurrentDirectory()
{
    char buffer[NEBULA_MAXPATH] = { 0 };
    if (0 == getcwd(buffer, NEBULA_MAXPATH))
    {
        return String();
    }
    String result = buffer;
    result.ConvertBackslashes();
    result.TrimRight("/");
    return result;
}
 
 //------------------------------------------------------------------------------
/**
    set the write-access time stamp of a file
*/
void
PosixFSWrapper::SetFileWriteTime(const String& path, IO::FileTime fileTime)
{
  n_assert2(false,"FIXME, SetFileWriteTime not implemented");
}
    
//------------------------------------------------------------------------------
/**
    Return the last write-access time to a file.
*/
FileTime
PosixFSWrapper::GetFileWriteTime(const String& path)
{
    n_assert(path.IsValid());
    FileTime fileTime;
    struct stat s;
    int r = stat(path.AsCharPtr(), &s);
    if (0 == r)
    {
        fileTime.time = s.st_mtim;
    }
    return fileTime;
}

//------------------------------------------------------------------------------
/**
    Creates a new directory.
*/
bool
PosixFSWrapper::CreateDirectory(const String& path)
{
    n_assert(path.IsValid());
    return (0 == mkdir(path.AsCharPtr(),0700));
}

//------------------------------------------------------------------------------
/**
*/
Util::String
PosixFSWrapper::CreateTemporaryFilename(const Util::String& path)
{
    n_assert(path.IsValid());
    char buf[1024];
    snprintf(buf, 1024, "%s/NEBXXXXXX", path.AsCharPtr());
    int fd = mkstemp(buf);
    if (-1 == fd)
    {
        n_error("PosixFSWrapper: CreateTemporaryFilename() failed for '%s' (errno %d)\n", path.AsCharPtr(), errno);
        return String();
    }
    close(fd);
    return String(buf);
}

//------------------------------------------------------------------------------
/**
    Lists all files in a directory, filtered by a pattern.
*/
Array<String>
PosixFSWrapper::ListFiles(const String& dirPath, const String& pattern)
{
    n_assert(dirPath.IsValid());
    n_assert(pattern.IsValid());
    
    String pathWithPattern = dirPath + "/" + pattern;
    Array<String> fileList;
    DIR * dir = opendir(dirPath.AsCharPtr());
    if (0 != dir)
    {
        struct dirent *result = nullptr;
        do
        {
            if ((result = readdir(dir)) != nullptr)
            {
                if (0 != fnmatch(pattern.AsCharPtr(), result->d_name, FNM_CASEFOLD))
                {
                    continue;
                }
                String fullName = dirPath + "/" + result->d_name;
                struct stat s;
                stat(fullName.AsCharPtr(), &s);
                if (S_ISDIR(s.st_mode))
                {
                    continue;
                }
                fileList.Append(result->d_name);
            }
        } while (result != nullptr);
        closedir(dir);
    }
    return fileList;
}

//------------------------------------------------------------------------------
/**
    Lists all subdirectories in a directory, filtered by a pattern. This will
    not return the special directories ".." and ".".
*/
Array<String>
PosixFSWrapper::ListDirectories(const String& dirPath, const String& pattern)
{
    n_assert(dirPath.IsValid());
    n_assert(pattern.IsValid());
    
    String pathWithPattern = dirPath + "/" + pattern;
    Array<String> dirList;
    DIR * dir = opendir(dirPath.AsCharPtr());
    if (0 != dir)
    {
        struct dirent *result = nullptr;
        do
        {
            if ((result = readdir(dir)) != nullptr)
            {
                if (0 != fnmatch(pattern.AsCharPtr(), result->d_name, FNM_CASEFOLD))
                {
                    continue;
                }

                // remove dot
                if (0 == strcmp(result->d_name, ".") || 0 == strcmp(result->d_name, ".."))
                {
                    continue;
                }
                
                String fullName = dirPath + "/" + result->d_name;
                struct stat s;
                stat(fullName.AsCharPtr(), &s);
                if (!S_ISDIR(s.st_mode))
                {
                    continue;
                }
                dirList.Append(result->d_name);
            }
        } while (result != nullptr);
        closedir(dir);
    }
    return dirList;
}

//------------------------------------------------------------------------------
/**
    Returns the current user's home directory: $HOME, or the passwd entry
    if HOME is unset or empty. Returns nullptr if neither is available.
*/
static const char*
GetHomePath()
{
    const char* home = getenv("HOME");
    if (home == nullptr || home[0] == '\0')
    {
        const struct passwd* pw = getpwuid(getuid());
        home = (pw != nullptr) ? pw->pw_dir : nullptr;
    }
    return home;
}

//------------------------------------------------------------------------------
/**
    This method should return the path to the current user's home directory.
    This is the directory where application can write their data to. Under
    windows, this is the "My Files" directory.
*/
String
PosixFSWrapper::GetUserDirectory()
{
    const char* home = GetHomePath();
    if (home == nullptr)
    {
        return String();
    }
    return String("file:///") + home;
}

//------------------------------------------------------------------------------
/**
    Get path to the current user's appdata directory (for appdata: standard assign).
    Follows the XDG base directory spec: $XDG_DATA_HOME, else ~/.local/share.
    Like on Windows, this is the per-user root, not an application subfolder.
*/
String
PosixFSWrapper::GetAppDataDirectory()
{
    String result;
    const char* xdgData = getenv("XDG_DATA_HOME");
    if (xdgData != nullptr && xdgData[0] == '/')
    {
        result = xdgData;
    }
    else
    {
        const char* home = GetHomePath();
        if (home == nullptr)
        {
            return String();
        }
        result = home;
        result.AppendPath(".local/share");
    }
    return String("file:///") + result;
}

//------------------------------------------------------------------------------
/**
    This method should return a directory for temporary files with
    read/write access for the current user.
*/
String
PosixFSWrapper::GetTempDirectory()
{
    return String("file:////tmp/");
}

//------------------------------------------------------------------------------
/**
    This method sould return the directory where the application executable
    is located.
*/
String
PosixFSWrapper::GetBinDirectory()
{
    char buf[MAXPATHLEN];
#ifdef __APPLE__
    CoreFoundation::CFBundleRef mainBundle = CoreFoundation::CFBundleGetMainBundle();
    CoreFoundation::CFURLRef bundleURL = CoreFoundation::CFBundleCopyBundleURL(mainBundle);
    CoreFoundation::CFURLGetFileSystemRepresentation(bundleURL, true, (CoreFoundation::UInt8 *)buf, MAXPATHLEN);
#else    
    char szTmp[32];
    sprintf(szTmp, "/proc/%d/exe", getpid());
    int bytes = MIN(readlink(szTmp, buf, MAXPATHLEN), MAXPATHLEN / 1);
    if (bytes >= 0)
    {
    buf[bytes] = '\0';
    }
#endif /* __APPLE__ */
    
    String result = buf;
    result.ConvertBackslashes();
    result = result.ExtractDirName();
    result.TrimRight("/");
    return String("file:///") + result;
}

//------------------------------------------------------------------------------
/**
    This method should return the installation directory of the
    application. Under Nebula, this is either the directory where the
    executable is located, or 2 levels above the executable (if it is in 
    home:bin/posix).
*/
String
PosixFSWrapper::GetHomeDirectory()
{
    char buf[MAXPATHLEN];
#if !PUBLIC_BUILD
    String projectRoot = ProjectLocator::GetProjectRoot();
    if (!projectRoot.IsEmpty())
    {
        return String("file:///") + projectRoot;
    }
#endif
#ifdef __APPLE__
    CoreFoundation::CFBundleRef mainBundle = CoreFoundation::CFBundleGetMainBundle();
    CoreFoundation::CFURLRef bundleURL = CoreFoundation::CFBundleCopyBundleURL(mainBundle);
    CoreFoundation::CFURLGetFileSystemRepresentation(bundleURL, true, (CoreFoundation::UInt8 *)buf, MAXPATHLEN);
#else    
    char szTmp[32];
    sprintf(szTmp, "/proc/%d/exe", getpid());
    int bytes = MIN(readlink(szTmp, buf, MAXPATHLEN), MAXPATHLEN / 1);
    if (bytes >= 0)
    {
    buf[bytes] = '\0';
    }
#endif
    String pathToExe(buf);
    pathToExe.ConvertBackslashes();

    // check if executable resides in a posix directory
    String pathToDir = pathToExe.ExtractLastDirName();
    if (n_stricmp(pathToDir.AsCharPtr(), "posix") == 0 || n_stricmp(pathToDir.AsCharPtr(), "apple") == 0)
    {
        // normal home:bin/posix directory structure
        // strip bin/posix
        String homePath = pathToExe.ExtractDirName();
        homePath = homePath.ExtractDirName();
        homePath = homePath.ExtractDirName();
        homePath.TrimRight("/");
        return String("file:///") + homePath;
    }
    else
    {
        // not in normal home:bin/posix directory structure, 
        // use the exe's directory as home path
        String homePath = pathToExe.ExtractDirName();
        homePath.TrimRight("/");
        return String("file:///") + homePath;
    }
}

//------------------------------------------------------------------------------
/**
*/
bool
PosixFSWrapper::IsDeviceName(const Util::String& str)
{
    if (str.Length() == 1)
    {
        uchar c = str[0];
        if (((c >= 'A') && (c <= 'Z')) ||
            ((c >= 'a') && (c <= 'z')))
        {
            return true;
        }
    }
    return false;
}

} // namespace IO
