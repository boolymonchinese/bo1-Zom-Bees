#include "paths.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <mutex>
#include <set>

#include "../game_fs.h"

namespace bo1::win32 {
namespace {

std::mutex g_mountLock;
std::shared_ptr<GameFiles> g_game;
std::string g_writable;

struct Parsed {
    bool real = false;        // an ordinary absolute path outside the virtual root
    std::string path;         // real: the path itself; else: relative to the root ("" = root)
};

// false (errno = ENOENT) when the path tries to climb above the root.
bool Parse(const char* windowsPath, Parsed* out) {
    std::string p = windowsPath ? windowsPath : "";
    std::replace(p.begin(), p.end(), '\\', '/');
    if (p.size() >= 2 && p[1] == ':' && ((p[0] | 0x20) >= 'a' && (p[0] | 0x20) <= 'z'))
        p.erase(0, 2);  // drive letter
    const size_t rootLen = strlen(kVirtualRoot);
    if (!p.empty() && p[0] == '/') {
        if (strncasecmp(p.c_str(), kVirtualRoot, rootLen) == 0 && (p.size() == rootLen || p[rootLen] == '/')) {
            p.erase(0, rootLen);
        } else {
            out->real = true;
            out->path = p;
            return true;
        }
    }
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= p.size()) {
        size_t slash = p.find('/', i);
        if (slash == std::string::npos)
            slash = p.size();
        const std::string part = p.substr(i, slash - i);
        if (part == "..") {
            if (parts.empty()) {
                errno = ENOENT;
                return false;
            }
            parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        i = slash + 1;
    }
    out->path.clear();
    for (const std::string& part : parts)
        out->path += out->path.empty() ? part : "/" + part;
    return true;
}

// The on-disk spelling of `name` inside `dir`, or "" if there is none.
std::string MatchName(const std::string& dir, const std::string& name) {
    struct stat st;
    if (::stat((dir + "/" + name).c_str(), &st) == 0)
        return name;
    std::string found;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            if (strcasecmp(e->d_name, name.c_str()) == 0) {
                found = e->d_name;
                break;
            }
        }
        closedir(d);
    }
    return found;
}

// Maps root/rel to the existing spelling. Components that do not exist are kept as given.
std::string ResolveIn(const std::string& root, const std::string& rel, bool* exists) {
    std::string cur = root;
    bool ok = true;
    size_t i = 0;
    while (i < rel.size()) {
        size_t slash = rel.find('/', i);
        if (slash == std::string::npos)
            slash = rel.size();
        const std::string part = rel.substr(i, slash - i);
        const std::string found = ok ? MatchName(cur, part) : std::string();
        ok = !found.empty();
        cur += "/" + (ok ? found : part);
        i = slash + 1;
    }
    if (exists)
        *exists = ok;
    return cur;
}

bool StatReal(const std::string& path, FileInfo* out) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0)
        return false;
    out->directory = S_ISDIR(st.st_mode);
    out->size = out->directory ? 0 : static_cast<uint64_t>(st.st_size);
    return true;
}

std::vector<std::string> ListReal(const std::string& dir) {
    std::vector<std::string> names;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d))
            if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0)
                names.push_back(e->d_name);
        closedir(d);
    }
    return names;
}

class DirectoryGameFiles : public GameFiles {
public:
    explicit DirectoryGameFiles(std::string root) : root_(std::move(root)) {}
    bool stat(const std::string& rel, FileInfo* out) override {
        bool exists = false;
        const std::string p = ResolveIn(root_, rel, &exists);
        return exists && StatReal(p, out);
    }
    int openRead(const std::string& rel) override {
        bool exists = false;
        const std::string p = ResolveIn(root_, rel, &exists);
        if (!exists)
            return -ENOENT;
        const int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
        return fd < 0 ? -errno : fd;
    }
    std::vector<std::string> list(const std::string& dirRel) override {
        bool exists = false;
        const std::string p = ResolveIn(root_, dirRel, &exists);
        return exists ? ListReal(p) : std::vector<std::string>();
    }

private:
    std::string root_;
};

class VfsGameFiles : public GameFiles {
public:
    explicit VfsGameFiles(GameFileSystem& vfs) : vfs_(vfs) {}
    bool stat(const std::string& rel, FileInfo* out) override {
        if (rel.empty() || vfs_.isDirectory(rel)) {
            out->directory = true;
            out->size = 0;
            return true;
        }
        if (!vfs_.isFile(rel))
            return false;
        int64_t size = vfs_.size(rel);
        if (size < 0) {  // the listing did not report it
            const int h = vfs_.open(rel);
            if (h > 0) {
                size = vfs_.handleSize(h);
                vfs_.close(h);
            }
        }
        out->directory = false;
        out->size = size < 0 ? 0 : static_cast<uint64_t>(size);
        return true;
    }
    int openRead(const std::string& rel) override {
        const int h = vfs_.open(rel);
        if (h < 0)
            return h == -2 ? -ENOENT : -EIO;
        const int fd = vfs_.duplicateDescriptor(h);
        vfs_.close(h);
        return fd < 0 ? -EIO : fd;
    }
    std::vector<std::string> list(const std::string& dirRel) override { return vfs_.list(dirRel); }

private:
    GameFileSystem& vfs_;
};

struct Mount {
    std::shared_ptr<GameFiles> game;
    std::string writable;
};

Mount CurrentMount() {
    std::lock_guard<std::mutex> g(g_mountLock);
    return Mount{g_game, g_writable};
}

std::string ParentOf(const std::string& rel) {
    const size_t slash = rel.rfind('/');
    return slash == std::string::npos ? std::string() : rel.substr(0, slash);
}

bool DirectoryExists(const Mount& m, const std::string& rel) {
    if (rel.empty())
        return true;
    FileInfo info;
    bool exists = false;
    const std::string p = ResolveIn(m.writable, rel, &exists);
    if (exists && StatReal(p, &info))
        return info.directory;
    return m.game && m.game->stat(rel, &info) && info.directory;
}

// Creates writable/<dir> for a directory that already exists in either layer.
bool Materialise(const Mount& m, const std::string& dirRel) {
    if (dirRel.empty()) {
        return ::mkdir(m.writable.c_str(), 0700) == 0 || errno == EEXIST;
    }
    if (!Materialise(m, ParentOf(dirRel)))
        return false;
    const std::string p = ResolveIn(m.writable, dirRel, nullptr);
    return ::mkdir(p.c_str(), 0700) == 0 || errno == EEXIST;
}

bool CopyInto(int from, const std::string& to) {
    const int out = ::open(to.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0)
        return false;
    char buf[1 << 16];
    bool ok = true;
    for (;;) {
        const ssize_t n = ::read(from, buf, sizeof(buf));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            ok = n == 0;
            break;
        }
        for (ssize_t done = 0; ok && done < n;) {
            const ssize_t w = ::write(out, buf + done, static_cast<size_t>(n - done));
            if (w < 0 && errno != EINTR)
                ok = false;
            else if (w > 0)
                done += w;
        }
        if (!ok)
            break;
    }
    ::close(out);
    if (!ok)
        ::unlink(to.c_str());
    return ok;
}

}  // namespace

std::shared_ptr<GameFiles> MakeDirectoryGameFiles(const std::string& root) {
    return std::make_shared<DirectoryGameFiles>(root);
}

std::shared_ptr<GameFiles> MakeVfsGameFiles(GameFileSystem& vfs) { return std::make_shared<VfsGameFiles>(vfs); }

void MountFiles(std::shared_ptr<GameFiles> game, const std::string& writableDir) {
    std::lock_guard<std::mutex> g(g_mountLock);
    g_game = std::move(game);
    g_writable = writableDir;
}

int OpenPath(const char* path, int flags) {
    Parsed p;
    if (!Parse(path, &p))
        return -1;
    if (p.real)
        return ::open(p.path.c_str(), flags | O_CLOEXEC, 0600);
    const Mount m = CurrentMount();
    const bool writing = (flags & O_ACCMODE) != O_RDONLY || (flags & (O_CREAT | O_TRUNC)) != 0;
    bool inWritable = false;
    const std::string overlay = m.writable.empty() ? std::string() : ResolveIn(m.writable, p.path, &inWritable);

    if (!writing) {
        if (inWritable)
            return ::open(overlay.c_str(), flags | O_CLOEXEC);
        const int fd = m.game ? m.game->openRead(p.path) : -ENOENT;
        if (fd < 0) {
            errno = -fd;
            return -1;
        }
        return fd;
    }

    if (m.writable.empty()) {
        errno = EROFS;
        return -1;
    }
    FileInfo info;
    const bool inGame = m.game && m.game->stat(p.path, &info);
    if ((flags & O_EXCL) && (inWritable || inGame)) {
        errno = EEXIST;
        return -1;
    }
    if (!inWritable && !inGame && !(flags & O_CREAT)) {
        errno = ENOENT;
        return -1;
    }
    if (!DirectoryExists(m, ParentOf(p.path))) {
        errno = ENOTDIR;
        return -1;
    }
    if (!Materialise(m, ParentOf(p.path)))
        return -1;
    const std::string target = ResolveIn(m.writable, p.path, nullptr);
    if (!inWritable && inGame && !(flags & O_TRUNC)) {  // modifying a game file: work on a copy
        const int from = m.game->openRead(p.path);
        if (from < 0) {
            errno = -from;
            return -1;
        }
        const bool copied = CopyInto(from, target);
        ::close(from);
        if (!copied)
            return -1;
    }
    return ::open(target.c_str(), flags | O_CREAT | O_CLOEXEC, 0600);
}

bool StatPath(const char* path, FileInfo* out) {
    Parsed p;
    if (!Parse(path, &p))
        return false;
    if (p.real)
        return StatReal(p.path, out);
    const Mount m = CurrentMount();
    if (!m.writable.empty()) {
        bool exists = false;
        const std::string overlay = ResolveIn(m.writable, p.path, &exists);
        if (exists && StatReal(overlay, out))
            return true;
    }
    if (m.game && m.game->stat(p.path, out))
        return true;
    errno = ENOENT;
    return false;
}

bool ListPath(const char* dir, std::vector<std::string>* names) {
    Parsed p;
    FileInfo info;
    if (!Parse(dir, &p) || !StatPath(dir, &info))
        return false;
    if (!info.directory) {
        errno = ENOTDIR;
        return false;
    }
    if (p.real) {
        *names = ListReal(p.path);
        return true;
    }
    const Mount m = CurrentMount();
    std::set<std::string> lower;
    names->clear();
    auto add = [&](const std::vector<std::string>& from) {
        for (const std::string& n : from) {
            std::string key = n;
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return tolower(c); });
            if (lower.insert(key).second)
                names->push_back(n);
        }
    };
    if (!m.writable.empty()) {
        bool exists = false;
        const std::string overlay = ResolveIn(m.writable, p.path, &exists);
        if (exists)
            add(ListReal(overlay));
    }
    if (m.game)
        add(m.game->list(p.path));
    std::sort(names->begin(), names->end(),
              [](const std::string& a, const std::string& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
    return true;
}

bool MakeDirectory(const char* path) {
    Parsed p;
    if (!Parse(path, &p))
        return false;
    if (p.real)
        return ::mkdir(p.path.c_str(), 0700) == 0;
    FileInfo info;
    if (StatPath(path, &info)) {
        errno = EEXIST;
        return false;
    }
    const Mount m = CurrentMount();
    if (m.writable.empty()) {
        errno = EROFS;
        return false;
    }
    if (!DirectoryExists(m, ParentOf(p.path))) {
        errno = ENOTDIR;
        return false;
    }
    return Materialise(m, ParentOf(p.path)) && ::mkdir(ResolveIn(m.writable, p.path, nullptr).c_str(), 0700) == 0;
}

bool RemoveFile(const char* path) {
    Parsed p;
    if (!Parse(path, &p))
        return false;
    if (p.real)
        return ::unlink(p.path.c_str()) == 0;
    const Mount m = CurrentMount();
    bool exists = false;
    if (!m.writable.empty()) {
        const std::string overlay = ResolveIn(m.writable, p.path, &exists);
        if (exists)
            return ::unlink(overlay.c_str()) == 0;
    }
    FileInfo info;
    errno = m.game && m.game->stat(p.path, &info) ? EACCES : ENOENT;
    return false;
}

bool RenamePath(const char* from, const char* to) {
    Parsed a, b;
    if (!Parse(from, &a) || !Parse(to, &b))
        return false;
    const Mount m = CurrentMount();
    FileInfo info;
    if (StatPath(to, &info)) {
        errno = EEXIST;
        return false;
    }
    std::string source = a.path, target = b.path;
    if (!a.real) {
        bool exists = false;
        source = m.writable.empty() ? std::string() : ResolveIn(m.writable, a.path, &exists);
        if (!exists) {
            errno = m.game && m.game->stat(a.path, &info) ? EACCES : ENOENT;
            return false;
        }
    }
    if (!b.real) {
        if (m.writable.empty() || !DirectoryExists(m, ParentOf(b.path))) {
            errno = ENOENT;
            return false;
        }
        if (!Materialise(m, ParentOf(b.path)))
            return false;
        target = ResolveIn(m.writable, b.path, nullptr);
    }
    // renameat, not rename(): that one is wrapped in the engine library (wrap.cpp).
    return ::renameat(AT_FDCWD, source.c_str(), AT_FDCWD, target.c_str()) == 0;
}

}  // namespace bo1::win32
