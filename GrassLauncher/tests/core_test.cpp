#include "../src/launcher.h"
#include "../src/util.h"

#include <windows.h>
#include <cstdio>
#include <string>

struct ConsoleProgress : IProgress {
    void Log(const std::wstring& line) override {
        std::wstring s = L"[log] " + line + L"\n";
        WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE), s.c_str(), (DWORD)s.size(), nullptr, nullptr);
    }
    void Status(const std::wstring& text) override {
        std::wstring s = L"[status] " + text + L"\n";
        WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE), s.c_str(), (DWORD)s.size(), nullptr, nullptr);
    }
    void Percent(int percent) override {
        wchar_t buf[64];
        swprintf_s(buf, L"\rprogress: %d%%   ", percent);
        WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE), buf, (DWORD)wcslen(buf), nullptr, nullptr);
    }
};

int wmain(int argc, wchar_t** argv) {
    ConsoleProgress progress;
    if (argc < 2) {
        wprintf(L"usage: core_test manifest | install <version> [gameDir] [username]\n");
        return 1;
    }
    std::wstring command = argv[1];
    std::wstring root = (argc >= 4) ? argv[3] : DefaultGameDir();
    try {
        if (command == L"manifest") {
            auto versions = FetchVersionManifest(root, progress);
            wprintf(L"\nversions: %zu\n", versions.size());
            for (size_t i = 0; i < versions.size() && i < 15; ++i)
                wprintf(L"%s  %s  %s\n", versions[i].id.c_str(), versions[i].type.c_str(),
                        versions[i].releaseTime.c_str());
            return 0;
        }
        if (command == L"install") {
            if (argc < 3) return 1;
            LaunchRequest req;
            req.gameRoot = root;
            req.versionId = argv[2];
            req.username = (argc >= 5) ? argv[4] : L"TestPlayer";
            req.ramMb = 4096;
            InstallAndLaunch(req, progress);
            wprintf(L"\nlaunched\n");
            return 0;
        }
        wprintf(L"unknown command\n");
    } catch (const std::exception& e) {
        std::wstring msg = ToWide(e.what());
        wprintf(L"\nERROR: %s\n", msg.c_str());
        return 2;
    }
    return 1;
}
