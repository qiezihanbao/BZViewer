#pragma once
// One cancellable, non-recursive directory read. No file handles on the UI thread.
constexpr UINT FolderDirty = WM_APP + 24, FolderArmed = WM_APP + 25;
class FolderWatch {
    using Rename = std::pair<fs::path, fs::path>;
    Extra::Handle change{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    std::mutex lock;
    std::jthread worker;
    HWND window{};
    fs::path dir;
    unsigned ticket{};
    bool posted{};
    std::vector<Rename> renames;
    std::vector<fs::path> writes;
    bool overflow{};
    void publish(unsigned id, const std::vector<Rename> &moves = {},
                 const std::vector<fs::path> &changed = {}, bool lost = false) {
        std::lock_guard g(lock);
        if (id != ticket || !window) return;
        if (renames.size() + moves.size() <= 2048) renames.insert(renames.end(), moves.begin(), moves.end());
        if (writes.size() + changed.size() <= 2048)
            writes.insert(writes.end(), changed.begin(), changed.end());
        else
            overflow = true;
        overflow |= lost;
        if (!posted) posted = PostMessageW(window, FolderDirty, ticket, 0) != FALSE;
    }
    void monitor(const fs::path &folder, unsigned id) {
        Extra::Handle root(CreateFileW(
            folder.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr));
        if (root.h == INVALID_HANDLE_VALUE) return;
        Extra::Handle ready(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!ready.h) return;
        HANDLE events[] = {change.h, ready.h};
        alignas(DWORD) BYTE data[32768];
        fs::path oldName;
        bool first = true;
        for (;;) {
            OVERLAPPED io{};
            io.hEvent = ready.h;
            ResetEvent(ready.h);
            constexpr DWORD mask =
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
            if (!ReadDirectoryChangesW(root.h, data, sizeof(data), FALSE, mask, nullptr, &io, nullptr))
                return;
            // Enumerate only once the first read is pending, so changes during a scan are queued.
            if (first) {
                std::lock_guard g(lock);
                if (id == ticket && window) PostMessageW(window, FolderArmed, id, 0);
                first = false;
            }
            DWORD count = 0;
            if (WaitForMultipleObjects(2, events, FALSE, INFINITE) != WAIT_OBJECT_0 + 1) {
                CancelIoEx(root.h, &io);
                GetOverlappedResult(root.h, &io, &count, TRUE);
                return;
            }
            if (!GetOverlappedResult(root.h, &io, &count, FALSE)) {
                publish(id, {});
                return;
            }
            bool affects = count == 0;
            if (!count) oldName.clear();
            std::vector<Rename> moves;
            std::vector<fs::path> changed;
            constexpr auto header = offsetof(FILE_NOTIFY_INFORMATION, FileName);
            for (DWORD offset = 0; offset + header <= count;) {
                auto info = reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(data + offset);
                if (info->FileNameLength > count - offset - header) break;
                fs::path name(std::wstring(info->FileName, info->FileNameLength / sizeof(wchar_t)));
                if (Formats::supported(name)) {
                    affects = true;
                    if (info->Action == FILE_ACTION_MODIFIED || info->Action == FILE_ACTION_ADDED)
                        changed.push_back(name);
                }
                if (info->Action == FILE_ACTION_RENAMED_NEW_NAME && !oldName.empty())
                    moves.emplace_back(oldName, name);
                oldName = info->Action == FILE_ACTION_RENAMED_OLD_NAME ? name : fs::path{};
                if (!info->NextEntryOffset || info->NextEntryOffset >= count - offset) break;
                offset += info->NextEntryOffset;
            }
            if (affects) publish(id, moves, changed, count == 0);
        }
    }
    void run(std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        while (!stop.stop_requested()) {
            std::unique_lock guard(lock);
            if (stop.stop_requested()) break;
            auto folder = dir;
            auto id = ticket;
            ResetEvent(change.h);
            guard.unlock();
            if (folder.empty())
                WaitForSingleObject(change.h, INFINITE);
            else {
                monitor(folder, id);
                guard.lock();
                bool stale = id != ticket;
                guard.unlock();
                if (!stale && !stop.stop_requested()) WaitForSingleObject(change.h, INFINITE);
            }
        }
    }

  public:
    ~FolderWatch() {
        if (worker.joinable()) {
            {
                std::lock_guard guard(lock);
                worker.request_stop();
                SetEvent(change.h);
            }
            worker.join();
        }
    }
    bool set(HWND h, const fs::path &folder) {
        std::lock_guard guard(lock);
        if (!change.h || (dir == folder && window == h)) return false;
        dir = folder;
        window = h;
        ++ticket;
        posted = false;
        renames.clear();
        writes.clear();
        overflow = false;
        if (!folder.empty() && !worker.joinable())
            worker = std::jthread([this](std::stop_token s) { run(s); });
        SetEvent(change.h);
        return true;
    }
    bool active(WPARAM id) {
        std::lock_guard guard(lock);
        return id == ticket && window;
    }
    bool follow(fs::path &file) {
        std::lock_guard guard(lock);
        bool modified = overflow;
        if (file.parent_path() == dir) {
            const auto original = file.filename();
            auto name = original;
            for (const auto &[from, to] : renames)
                if (!_wcsicmp(from.c_str(), name.c_str())) name = to;
            for (const auto &written : writes)
                if (!_wcsicmp(written.c_str(), name.c_str()) ||
                    !_wcsicmp(written.c_str(), original.c_str())) {
                    modified = true;
                    break;
                }
            if (Formats::supported(name)) file = dir / name;
        }
        posted = false;
        renames.clear();
        writes.clear();
        overflow = false;
        return modified;
    }
};
