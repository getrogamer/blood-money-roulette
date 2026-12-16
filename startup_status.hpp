#pragma once
#include <windows.h>
#include <string>

// Keep the result available if the launcher is reopened for the same game.
struct RouletteStartupStatus {
    HANDLE ready;
    HANDLE failed;

    explicit RouletteStartupStatus(DWORD pid) {
        const auto prefix = L"Local\\BloodMoneyRoulette.0.3.11." + std::to_wstring(pid);
        ready = CreateEventW(nullptr, TRUE, FALSE, (prefix + L".Ready").c_str());
        failed = CreateEventW(nullptr, TRUE, FALSE, (prefix + L".Failed").c_str());
    }
    RouletteStartupStatus(const RouletteStartupStatus&) = delete;
    RouletteStartupStatus& operator=(const RouletteStartupStatus&) = delete;
    ~RouletteStartupStatus() {
        if (ready) CloseHandle(ready);
        if (failed) CloseHandle(failed);
    }
};
