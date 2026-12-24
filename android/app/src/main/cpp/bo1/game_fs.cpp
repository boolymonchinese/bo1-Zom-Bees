#include "game_fs.h"

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>

namespace bo1 {

GameFileSystem::~GameFileSystem() {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& kv : handles_) ::close(kv.second.fd);
    handles_.clear();
}

std::string GameFileSystem::lower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string GameFileSystem::normalizeLocked(std::string_view path) const {
    // Split on both separators, resolve "." and "..", rebuild with '/'.
    std::vector<std::string> parts;
    std::string cur;
    auto flush = [&]() {
        if (cur.empty() || cur == ".") {
            cur.clear();
            return;
        }
        if (cur == "..") {
            if (!parts.empty()) parts.pop_back();
        } else {
            parts.push_back(cur);
        }
        cur.clear();
    };
    for (char c : path) {
        if (c == '/' || c == '\\') {
            flush();
        } else {
            cur.push_back(c);
        }
    }
    flush();
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) out.push_back('/');
        out += parts[i];
    }
    if (!rootPrefix_.empty()) {
        std::string lo = lower(out);
        if (lo == rootPrefix_) {
            out.clear();
        } else if (lo.size() > rootPrefix_.size() && lo.compare(0, rootPrefix_.size(), rootPrefix_) == 0 &&
                   lo[rootPrefix_.size()] == '/') {
            out = out.substr(rootPrefix_.size() + 1);
        }
    }
    return out;
}

std::string GameFileSystem::normalize(std::string_view path) const {
    std::lock_guard<std::mutex> lock(mu_);
    return normalizeLocked(path);
}

void GameFileSystem::setRootPrefix(std::string_view prefix) {
    std::lock_guard<std::mutex> lock(mu_);
    rootPrefix_.clear();  // normalise the prefix itself without any prefix stripping
    rootPrefix_ = lower(normalizeLocked(prefix));
}

void GameFileSystem::setOpener(FdOpener opener) {
    std::lock_guard<std::mutex> lock(mu_);
    opener_ = std::move(opener);
}

void GameFileSystem::setEntries(const std::vector<Entry>& entries) {
    std::lock_guard<std::mutex> lock(mu_);
    files_.clear();
    dirs_.clear();
    children_.clear();
    for (const Entry& e : entries) {
        std::string norm = normalizeLocked(e.path);
        if (norm.empty()) continue;
        Entry stored{norm, e.size};
        files_[lower(norm)] = stored;
        // register every parent directory and the child links
        std::string dirPath;
        size_t start = 0;
        while (true) {
            size_t slash = norm.find('/', start);
            std::string name = norm.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
            std::string parentKey = lower(dirPath);
            children_[parentKey].insert(name);
            if (slash == std::string::npos) break;
            if (!dirPath.empty()) dirPath.push_back('/');
            dirPath += name;
            dirs_[lower(dirPath)] = dirPath;
            start = slash + 1;
        }
    }
}

bool GameFileSystem::exists(std::string_view path) const {
    std::lock_guard<std::mutex> lock(mu_);
    std::string key = lower(normalizeLocked(path));
    if (key.empty()) return !files_.empty();
    return files_.count(key) || dirs_.count(key);
}

bool GameFileSystem::isFile(std::string_view path) const {
    std::lock_guard<std::mutex> lock(mu_);
    return files_.count(lower(normalizeLocked(path))) > 0;
}

bool GameFileSystem::isDirectory(std::string_view path) const {
    std::lock_guard<std::mutex> lock(mu_);
    std::string key = lower(normalizeLocked(path));
    if (key.empty()) return !files_.empty();
    return dirs_.count(key) > 0;
}

int64_t GameFileSystem::size(std::string_view path) const {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = files_.find(lower(normalizeLocked(path)));
    return it == files_.end() ? -1 : it->second.size;
}

std::vector<std::string> GameFileSystem::list(std::string_view dir) const {
    std::lock_guard<std::mutex> lock(mu_);
    std::string key = lower(normalizeLocked(dir));
    auto it = children_.find(key);
    if (it == children_.end()) return {};
    return std::vector<std::string>(it->second.begin(), it->second.end());
}

size_t GameFileSystem::fileCount() const {
    std::lock_guard<std::mutex> lock(mu_);
    return files_.size();
}

int GameFileSystem::open(std::string_view path) {
    Entry entry;
    FdOpener opener;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = files_.find(lower(normalizeLocked(path)));
        if (it == files_.end()) return -2;
        entry = it->second;
        opener = opener_;
    }
    if (!opener) return -5;
    int fd = opener(entry.path);  // outside the lock: may call into Java
    if (fd < 0) return -5;
    int64_t sz = entry.size;
    if (sz < 0) {
        off_t end = ::lseek(fd, 0, SEEK_END);
        sz = end < 0 ? -1 : static_cast<int64_t>(end);
    }
    std::lock_guard<std::mutex> lock(mu_);
    int h = nextHandle_++;
    handles_[h] = Handle{fd, sz};
    return h;
}

int64_t GameFileSystem::read(int handle, void* buf, size_t count, int64_t offset) {
    int fd;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = handles_.find(handle);
        if (it == handles_.end()) return -9;
        fd = it->second.fd;
    }
    size_t done = 0;
    char* out = static_cast<char*>(buf);
    while (done < count) {
        ssize_t n = ::pread(fd, out + done, count - done, static_cast<off_t>(offset + static_cast<int64_t>(done)));
        if (n < 0) {
            if (errno == EINTR) continue;
            return -5;
        }
        if (n == 0) break;
        done += static_cast<size_t>(n);
    }
    return static_cast<int64_t>(done);
}

int64_t GameFileSystem::handleSize(int handle) const {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = handles_.find(handle);
    return it == handles_.end() ? -1 : it->second.size;
}

int GameFileSystem::duplicateDescriptor(int handle) const {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = handles_.find(handle);
    return it == handles_.end() ? -1 : ::fcntl(it->second.fd, F_DUPFD_CLOEXEC, 0);
}

void GameFileSystem::close(int handle) {
    int fd = -1;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = handles_.find(handle);
        if (it == handles_.end()) return;
        fd = it->second.fd;
        handles_.erase(it);
    }
    ::close(fd);
}

size_t GameFileSystem::openHandleCount() const {
    std::lock_guard<std::mutex> lock(mu_);
    return handles_.size();
}

}  // namespace bo1
