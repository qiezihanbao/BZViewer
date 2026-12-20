#pragma once
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")
// Only the UI thread owns the current snapshot. Repeated opens of the same folder
// still get distinct tickets so a late scan cannot replace a newer ordering.
class Album {
    struct Entry {
        fs::path path;
        uint64_t modified, bytes{};
    };
    struct Request {
        HWND window;
        fs::path folder;
        unsigned epoch;
        int sort;
        int crossDir = 0; // 0 = scan current folder, -1 / +1 = find adjacent folder image
    };
    struct Snapshot {
        Request request;
        std::vector<Entry> files;
        fs::path crossed;
        bool failed = false;
    };
    std::mutex mutex;
    std::condition_variable wake;
    std::optional<Request> wanted;
    std::optional<Snapshot> completed;
    std::optional<Snapshot> completedCross;
    std::atomic<unsigned> epoch{};
    std::jthread thread;
    std::vector<Entry> files;
    fs::path folder;
    int delta{}, jump{}, sort{};
    size_t cursor{};
    bool found{}, crossing{}, refreshing{};
    static bool less(const Entry &a, const Entry &b, int order) {
        if (order & 1) return less(b, a, order - 1);
        if (order >= 2 && a.modified != b.modified) return a.modified < b.modified;
        // All entries have the same parent. Compare just the leaf names, never the full path.
        auto leaf = [](const fs::path &p) {
            auto q = wcsrchr(p.c_str(), L'\\');
            return q ? q + 1 : p.c_str();
        };
        auto x = leaf(a.path), y = leaf(b.path);
        int n = StrCmpLogicalW(x, y);
        return n ? n < 0 : _wcsicmp(x, y) < 0;
    }
    static bool skipDir(const WIN32_FIND_DATAW &data, const fs::path &parent) {
        const wchar_t *name = data.cFileName;
        if (name[0] == L'.' && (name[1] == 0 || (name[1] == L'.' && name[2] == 0))) return true;
        if (data.dwFileAttributes &
            (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT))
            return true;
        // Guard against crawling OS directories if traversal climbs to a drive root.
        if (parent == parent.root_path()) {
            for (const wchar_t *sys :
                 {L"Windows", L"Program Files", L"Program Files (x86)", L"ProgramData", L"Recovery",
                  L"PerfLogs", L"$Recycle.Bin", L"System Volume Information"}) {
                if (!_wcsicmp(name, sys)) return true;
            }
        }
        return false;
    }
    static bool listFolder(const fs::path &dir, int order, std::vector<Entry> &imgs, std::vector<Entry> *subs,
                           std::atomic<unsigned> *ep, unsigned ticket) {
        imgs.clear();
        if (subs) subs->clear();
        WIN32_FIND_DATAW data{};
        HANDLE handle = FindFirstFileExW((dir / L"*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch,
                                         nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (handle == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
        do {
            if (ep && *ep != ticket) break;
            auto t = data.ftLastWriteTime;
            uint64_t stamp = (uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (subs && !skipDir(data, dir)) subs->push_back({dir / data.cFileName, stamp});
            } else if (Formats::supported(data.cFileName)) {
                imgs.push_back(
                    {dir / data.cFileName, stamp, (uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow});
            }
        } while (FindNextFileW(handle, &data));
        bool ok = GetLastError() == ERROR_NO_MORE_FILES;
        FindClose(handle);
        if (!ep || *ep == ticket) {
            auto cmp = [&](const Entry &a, const Entry &b) { return less(a, b, order); };
            std::sort(imgs.begin(), imgs.end(), cmp);
            if (subs) std::sort(subs->begin(), subs->end(), cmp);
        }
        return ok;
    }
    static fs::path findImageInTree(const fs::path &dir, bool forward, int order, int depth, int &budget,
                                    std::atomic<unsigned> *ep, unsigned ticket) {
        if (depth > 16 || budget <= 0 || (ep && *ep != ticket)) return {};
        --budget;
        std::vector<Entry> imgs, subs;
        listFolder(dir, order, imgs, &subs, ep, ticket);
        if (ep && *ep != ticket) return {};
        if (forward) {
            if (!imgs.empty()) return imgs.front().path;
            for (auto &sub : subs) {
                if (auto hit = findImageInTree(sub.path, true, order, depth + 1, budget, ep, ticket);
                    !hit.empty())
                    return hit;
            }
        } else {
            for (size_t i = subs.size(); i > 0; --i) {
                if (auto hit = findImageInTree(subs[i - 1].path, false, order, depth + 1, budget, ep, ticket);
                    !hit.empty())
                    return hit;
            }
            if (!imgs.empty()) return imgs.back().path;
        }
        return {};
    }
    static fs::path adjacentFolderImage(const fs::path &startDir, int sign, int order,
                                        std::atomic<unsigned> *ep, unsigned ticket) {
        if (startDir.empty()) return {};
        bool forward = sign > 0;
        int budget = 256;
        // Pre-order DFS: a folder's images precede its child folders.
        if (forward) {
            std::vector<Entry> unused, subs;
            listFolder(startDir, order, unused, &subs, ep, ticket);
            for (auto &sub : subs) {
                if (ep && *ep != ticket) return {};
                if (auto hit = findImageInTree(sub.path, true, order, 1, budget, ep, ticket); !hit.empty())
                    return hit;
            }
        }
        fs::path child = startDir;
        fs::path parent = child.parent_path();
        while (!parent.empty() && parent != child && budget > 0) {
            if (ep && *ep != ticket) return {};
            --budget;
            std::vector<Entry> imgs, subs;
            listFolder(parent, order, imgs, &subs, ep, ticket);
            size_t idx = subs.size();
            for (size_t i = 0; i < subs.size(); ++i) {
                if (!_wcsicmp(subs[i].path.c_str(), child.c_str())) {
                    idx = i;
                    break;
                }
            }
            if (idx == subs.size()) break;
            if (forward) {
                for (size_t i = idx + 1; i < subs.size(); ++i) {
                    if (auto hit = findImageInTree(subs[i].path, true, order, 1, budget, ep, ticket);
                        !hit.empty())
                        return hit;
                }
            } else {
                for (size_t i = idx; i > 0; --i) {
                    if (auto hit = findImageInTree(subs[i - 1].path, false, order, 1, budget, ep, ticket);
                        !hit.empty())
                        return hit;
                }
                if (!imgs.empty()) return imgs.back().path;
            }
            child = parent;
            parent = parent.parent_path();
        }
        return {};
    }
    void scan(std::stop_token token) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::unique_lock guard(mutex);
        while (!token.stop_requested()) {
            wake.wait(guard, [&] { return token.stop_requested() || wanted; });
            if (token.stop_requested()) break;
            Snapshot snap{std::move(*wanted), {}, {}, false};
            wanted.reset();
            guard.unlock();
            auto &r = snap.request;
            if (r.crossDir != 0) {
                snap.crossed = adjacentFolderImage(r.folder, r.crossDir, r.sort, &epoch, r.epoch);
                guard.lock();
                if (epoch == r.epoch) {
                    auto window = r.window;
                    completedCross = std::move(snap);
                    PostMessageW(window, AlbumReady, 1, 0);
                }
            } else {
                snap.failed = !listFolder(r.folder, r.sort, snap.files, nullptr, &epoch, r.epoch);
                guard.lock();
                if (epoch == r.epoch) {
                    auto window = r.window;
                    completed = std::move(snap);
                    PostMessageW(window, AlbumReady, 0, 0);
                }
            }
        }
    }

  public:
    enum class State { Idle, Scanning, Ready, Empty, Failed };
    State state = State::Idle;
    ~Album() {
        if (thread.joinable()) {
            {
                std::lock_guard guard(mutex);
                ++epoch;
                thread.request_stop();
            }
            wake.notify_all();
            thread.join();
        }
    }
    void invalidate() {
        ++epoch;
        folder.clear();
        files.clear();
        delta = jump = 0;
        cursor = 0;
        found = crossing = refreshing = false;
        state = State::Idle;
    }
    void begin(HWND window, const fs::path &file, int order) {
        if (file.empty()) return;
        if (folder == file.parent_path() && sort == order && state != State::Idle) return;
        invalidate();
        folder = file.parent_path();
        sort = order;
        state = State::Scanning;
        std::lock_guard guard(mutex);
        wanted = Request{window, folder, epoch.load(), sort, 0};
        completed.reset();
        completedCross.reset();
        if (!thread.joinable()) thread = std::jthread([this](std::stop_token t) { scan(t); });
        wake.notify_one();
    }
    // Keep the displayed snapshot usable while rescanning. Never replace pending navigation.
    bool refresh(HWND window) {
        if (state == State::Idle || state == State::Scanning || crossing || refreshing) return false;
        std::lock_guard guard(mutex);
        refreshing = true;
        wanted = Request{window, folder, ++epoch, sort, 0};
        completed.reset();
        wake.notify_one();
        return true;
    }
    bool updating() const { return refreshing; }
    bool containsCurrent() const { return state == State::Ready && found; }
    bool changed(uint64_t time, uint64_t bytes) const {
        return containsCurrent() && (files[cursor].modified != time || files[cursor].bytes != bytes);
    }
    fs::path neighbor() const {
        if (state != State::Ready || found) return {};
        return files[std::min(cursor, files.size() - 1)].path;
    }
    void requestCross(HWND window, const fs::path &file, int dir, int order) {
        if (file.empty() || crossing || !dir) return;
        if (refreshing) {
            ++epoch;
            refreshing = false;
        }
        crossing = true;
        folder = file.parent_path();
        sort = order;
        std::lock_guard guard(mutex);
        wanted = Request{window, folder, epoch.load(), sort, dir < 0 ? -1 : 1};
        completedCross.reset();
        if (!thread.joinable()) thread = std::jthread([this](std::stop_token t) { scan(t); });
        wake.notify_one();
    }
    std::optional<std::pair<fs::path, int>> takeCross() {
        std::lock_guard guard(mutex);
        if (!completedCross || completedCross->request.epoch != epoch) return std::nullopt;
        auto res = std::pair{std::move(completedCross->crossed), completedCross->request.crossDir};
        completedCross.reset();
        crossing = false;
        return res;
    }
    void anchor(const fs::path &file, uint64_t time) {
        if (state != State::Ready) return;
        Entry key{file, time};
        auto it = std::lower_bound(files.begin(), files.end(), key,
                                   [&](auto &a, auto &b) { return less(a, b, sort); });
        auto matches = [&](const Entry &e) { return !_wcsicmp(e.path.c_str(), file.c_str()); };
        if (sort >= 2 && (it == files.end() || !matches(*it))) {
            auto exact = std::find_if(files.begin(), files.end(), matches);
            if (exact != files.end()) it = exact;
        }
        cursor = it - files.begin();
        found = it != files.end() && matches(*it);
    }
    bool accept(const fs::path &file, uint64_t time) {
        std::lock_guard guard(mutex);
        if (!completed || completed->request.epoch != epoch ||
            completed->request.folder != file.parent_path() || completed->request.sort != sort)
            return false;
        refreshing = false;
        files = std::move(completed->files);
        state = completed->failed ? State::Failed : files.empty() ? State::Empty : State::Ready;
        completed.reset();
        anchor(file, time);
        return true;
    }
    std::wstring position() const {
        if (state == State::Failed) return L"目录不可读";
        if (state == State::Empty) return L"空目录";
        if (state != State::Ready) return L"…";
        return (found ? std::to_wstring(cursor + 1) : L"—") + L" / " + std::to_wstring(files.size());
    }
    bool can(int dir, bool loop, bool across = false) const {
        if (state == State::Idle || state == State::Scanning) return true;
        if (across && abs(dir) == 1) return true;
        if (state != State::Ready || files.size() <= size_t(found)) return false;
        if (dir == -2) return !found || cursor != 0;
        if (dir == 2) return !found || cursor + 1 != files.size();
        return loop || (dir < 0 ? cursor > 0 : cursor + size_t(found) < files.size());
    }
    bool atBoundary(int dir) const {
        if (state == State::Empty || state == State::Failed) return abs(dir) == 1;
        if (state != State::Ready || !abs(dir) || abs(dir) != 1) return false;
        if (files.empty()) return true;
        if (!found) return false;
        return dir < 0 ? cursor == 0 : cursor + 1 >= files.size();
    }
    std::pair<fs::path, fs::path> move(int dir, bool loop, int *overflow = nullptr) {
        if (overflow) *overflow = 0;
        if (abs(dir) == 2) {
            jump = dir;
            delta = 0;
        } else
            delta += dir;
        if (state != State::Ready) return {};
        int n = int(files.size()), d = std::exchange(delta, 0), j = std::exchange(jump, 0);
        if (!j && !d) return {};
        int start = j ? (j < 0 ? 0 : n - 1) : int(cursor) - int(!found && d > 0);
        int pos = loop ? ((start + d) % n + n) % n : std::clamp(start + d, 0, n - 1);
        if (found && int(cursor) == pos) {
            if (overflow && !j && d && !loop) *overflow = d < 0 ? -1 : 1;
            return {};
        }
        cursor = pos;
        found = true;
        int next = pos + ((d ? d : j) < 0 ? -1 : 1);
        return {files[pos].path,
                n > 1 && (loop || (next >= 0 && next < n)) ? files[(next + n) % n].path : fs::path{}};
    }
};
