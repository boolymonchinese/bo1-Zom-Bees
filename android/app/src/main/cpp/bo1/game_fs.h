// Read-only virtual file system over the user's game folder.
//
// The Windows engine opens files by path ("zone\Common\ui_mp.ff") and expects Windows semantics: backslashes and
// case-insensitive names. On Android the user's game folder is reached through the Storage Access Framework, which
// only hands out content:// URIs, not paths. The launcher lists the granted folder once and passes the entries here;
// when the engine opens a file, an FdOpener callback (JNI -> ContentResolver.openFileDescriptor) supplies a real
// file descriptor, and reads use pread() so large fastfiles can be read at arbitrary offsets without copying them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bo1 {

class GameFileSystem {
public:
    struct Entry {
        std::string path;   // relative to the game root, '/' separators, original case
        int64_t size = -1;  // -1 = unknown
    };
    // Returns an owned file descriptor for the given entry path (the VFS closes it), or -1.
    using FdOpener = std::function<int(const std::string& entryPath)>;

    void setEntries(const std::vector<Entry>& entries);
    void setOpener(FdOpener opener);
    // Paths given to the VFS that start with this prefix (after normalisation) have it removed. Lets the engine keep
    // building "<install path>/zone/..." strings while the VFS stays relative.
    void setRootPrefix(std::string_view prefix);

    // '\' -> '/', removes "." and resolves "..", collapses repeated and trailing '/', strips the root prefix.
    std::string normalize(std::string_view path) const;

    bool exists(std::string_view path) const;       // file or directory
    bool isFile(std::string_view path) const;
    bool isDirectory(std::string_view path) const;
    int64_t size(std::string_view path) const;      // -1 when missing or unknown
    std::vector<std::string> list(std::string_view dir) const;  // child names, original case, sorted
    size_t fileCount() const;

    // Returns a handle > 0, or a negative errno-style value (-2 not found, -5 I/O error / no opener).
    int open(std::string_view path);
    // pread semantics. Returns bytes read (0 at EOF) or a negative value on error.
    int64_t read(int handle, void* buf, size_t count, int64_t offset);
    int64_t handleSize(int handle) const;
    // A second descriptor for an open handle; the caller closes it. -1 if the handle is unknown.
    int duplicateDescriptor(int handle) const;
    void close(int handle);
    size_t openHandleCount() const;

    ~GameFileSystem();

private:
    struct Handle {
        int fd;
        int64_t size;
    };
    static std::string lower(std::string s);
    std::string normalizeLocked(std::string_view path) const;

    mutable std::mutex mu_;
    std::unordered_map<std::string, Entry> files_;                  // key: lower-case normalised path
    std::unordered_map<std::string, std::string> dirs_;             // key: lower-case dir path -> original dir path
    std::unordered_map<std::string, std::set<std::string>> children_;  // key: lower-case dir ("" = root) -> child names
    std::string rootPrefix_;                                        // lower-case, no trailing '/'
    FdOpener opener_;
    std::map<int, Handle> handles_;
    int nextHandle_ = 1;
};

}  // namespace bo1
