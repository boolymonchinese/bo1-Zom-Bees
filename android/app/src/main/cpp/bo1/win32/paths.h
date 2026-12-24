// How Windows paths used by the engine reach Android storage.
//
// Two layers, like a Windows install directory but split so the user's game folder is never written to:
//   * game files  - read-only: the folder the user picked (Storage Access Framework) or a real directory
//   * writable    - app-private directory for configs, saves and logs; it shadows the game files
// Relative paths and paths under kVirtualRoot go to these layers. '\' and '/' are equivalent and names are matched
// case-insensitively. Other absolute paths are used as they are (the Android sandbox still applies).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bo1 {
class GameFileSystem;
}

namespace bo1::win32 {

// What GetModuleFileNameA and GetCurrentDirectoryA report as the install directory.
inline constexpr const char* kVirtualRoot = "/bo1";

struct FileInfo {
    bool directory = false;
    uint64_t size = 0;
};

class GameFiles {
public:
    virtual ~GameFiles() = default;
    // `rel` uses '/' separators, has no "." or ".." and may differ from the stored name in case.
    virtual bool stat(const std::string& rel, FileInfo* out) = 0;
    virtual int openRead(const std::string& rel) = 0;  // a descriptor the caller closes, or -errno
    virtual std::vector<std::string> list(const std::string& dirRel) = 0;
};

std::shared_ptr<GameFiles> MakeDirectoryGameFiles(const std::string& root);
std::shared_ptr<GameFiles> MakeVfsGameFiles(GameFileSystem& vfs);  // vfs must outlive the mount

void MountFiles(std::shared_ptr<GameFiles> game, const std::string& writableDir);

// All of these take the engine's Windows-style path. Failures return -1/false with errno set.
int OpenPath(const char* path, int posixFlags);
bool StatPath(const char* path, FileInfo* out);
bool ListPath(const char* dir, std::vector<std::string>* names);
bool MakeDirectory(const char* path);
bool RemoveFile(const char* path);  // writable layer only: game data is never deleted
// Writable layer only, and like MSVC's rename() it fails (EEXIST) if the new name already exists.
bool RenamePath(const char* from, const char* to);

}  // namespace bo1::win32
