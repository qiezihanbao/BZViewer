#pragma once

constexpr UINT GpuReady = WM_APP + 23;

// A single producer. The UI reads device data only after joining the worker.
// The notification carries neither pointers nor ownership across HWND lifetimes.
struct Startup {
    std::thread worker;
    std::mutex lock;
    std::atomic<bool> completed{};
    HWND target{};
    bool hybrid{}, requested{}, ready{}, firstSoftware{};
    void *candidate{};
    UINT vendor{};
    HRESULT result = S_FALSE;
    long long started{}, prepared{}, transfer{}, presented{}, switched{}, retired{};
    static bool flag(const wchar_t *name) {
        wchar_t value[8]{};
        return GetEnvironmentVariableW(name, value, 8) == 1 && value[0] == '1';
    }
    void launch(HWND hwnd, bool testing) {
        if (!hybrid || requested) return;
        requested = true;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        UINT dpi = GetDpiForWindow(hwnd);
        target = hwnd;
        try {
            worker = std::thread([this, rc, dpi, testing] {
                started = tick();
                if (testing && flag(L"BZ_TEST_DELAY")) Sleep(900);
                {
                    std::lock_guard guard(lock);
                    if (!target) return;
                }
                HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                result = com;
                if (SUCCEEDED(com)) {
                    result = testing && flag(L"BZ_TEST_NO_GPU")
                                 ? DXGI_ERROR_UNSUPPORTED
                                 : bz_prepare_gpu(std::max(1L, rc.right), std::max(1L, rc.bottom), dpi,
                                                  &candidate, &vendor);
                    CoUninitialize();
                }
                prepared = tick();
                std::lock_guard guard(lock);
                completed = true;
                if (target) PostMessageW(target, GpuReady, 0, 0);
            });
        } catch (const std::system_error &) {
            started = prepared = tick();
            result = E_OUTOFMEMORY;
            ready = true;
            bz_request();
        }
    }
    void close() {
        std::lock_guard guard(lock);
        target = nullptr;
    }
    void retire() {
        bz_discard_gpu(std::exchange(candidate, nullptr));
        hybrid = ready = false;
    }
    ~Startup() {
        close();
        if (worker.joinable()) worker.join();
        retire();
    }
};
