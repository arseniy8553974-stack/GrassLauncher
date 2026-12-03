#include "java.h"
#include "util.h"
#include "http.h"
#include "zip.h"

#include "nlohmann/json.hpp"

#include <windows.h>
#include <shlwapi.h>
#include <vector>
#include <map>
#include <set>
#include <regex>
#include <iterator>
#include <stdexcept>
#include <algorithm>

using nlohmann::json;

namespace {

std::vector<std::wstring> ListSubdirs(const std::wstring& dir) {
    std::vector<std::wstring> result;
    if (!DirExists(dir)) return result;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return result;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        result.push_back(JoinPath(dir, fd.cFileName));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return result;
}

void AddCandidate(std::vector<std::wstring>& out, std::set<std::wstring>& seen,
                  const std::wstring& path) {
    if (path.empty() || !FileExists(path)) return;
    std::wstring key = ToLower(path);
    if (seen.insert(key).second) out.push_back(path);
}

void ScanRegistryKey(HKEY root, const wchar_t* subkey, std::vector<std::wstring>& out,
                     std::set<std::wstring>& seen) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return;
    wchar_t name[256];
    DWORD index = 0;
    for (;;) {
        DWORD len = (DWORD)std::size(name);
        LSTATUS st = RegEnumKeyExW(key, index++, name, &len, nullptr, nullptr, nullptr, nullptr);
        if (st != ERROR_SUCCESS) break;
        HKEY ver = nullptr;
        if (RegOpenKeyExW(key, name, 0, KEY_READ | KEY_WOW64_64KEY, &ver) == ERROR_SUCCESS) {
            wchar_t home[MAX_PATH * 2];
            DWORD size = sizeof(home);
            DWORD type = 0;
            if (RegQueryValueExW(ver, L"JavaHome", nullptr, &type, (LPBYTE)home, &size) ==
                    ERROR_SUCCESS &&
                (type == REG_SZ || type == REG_EXPAND_SZ)) {
                AddCandidate(out, seen, JoinPath(home, L"bin\\javaw.exe"));
            }
            RegCloseKey(ver);
        }
    }
    RegCloseKey(key);
}

void ScanRuntimeRoot(const std::wstring& base, std::vector<std::wstring>& out,
                     std::set<std::wstring>& seen) {
    for (const auto& component : ListSubdirs(base)) {
        std::wstring found = FindFileRecursive(component, L"javaw.exe", 4);
        if (!found.empty()) AddCandidate(out, seen, found);
    }
}

void ScanVendorBase(const std::wstring& base, bool jetbrains, std::vector<std::wstring>& out,
                    std::set<std::wstring>& seen) {
    for (const auto& sub : ListSubdirs(base)) {
        if (jetbrains) {
            AddCandidate(out, seen, JoinPath(sub, L"jbr\\bin\\javaw.exe"));
        } else {
            AddCandidate(out, seen, JoinPath(sub, L"bin\\javaw.exe"));
        }
    }
}

std::vector<std::wstring> ScanCandidates(const std::wstring& gameRoot) {
    std::vector<std::wstring> out;
    std::set<std::wstring> seen;

    // Runtimes downloaded by this launcher.
    for (const auto& sub : ListSubdirs(JoinPath(gameRoot, L"runtime"))) {
        std::wstring found = FindFileRecursive(sub, L"javaw.exe", 4);
        if (!found.empty()) AddCandidate(out, seen, found);
    }

    std::wstring javaHome = GetEnvVar(L"JAVA_HOME");
    if (!javaHome.empty()) {
        AddCandidate(out, seen, JoinPath(javaHome, L"bin\\javaw.exe"));
        AddCandidate(out, seen, JoinPath(javaHome, L"bin\\java.exe"));
    }

    wchar_t pathBuf[32768];
    DWORD n = SearchPathW(nullptr, L"javaw.exe", nullptr, (DWORD)std::size(pathBuf), pathBuf, nullptr);
    if (n > 0 && n < std::size(pathBuf)) AddCandidate(out, seen, pathBuf);

    ScanRegistryKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\JavaSoft\\Java Runtime Environment", out, seen);
    ScanRegistryKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\JavaSoft\\Java Development Kit", out, seen);
    ScanRegistryKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\JavaSoft\\JRE", out, seen);
    ScanRegistryKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\JavaSoft\\JDK", out, seen);

    std::wstring pf = GetEnvVar(L"ProgramFiles");
    std::wstring pf86 = GetEnvVar(L"ProgramFiles(x86)");
    std::wstring lad = LocalAppDataDir();

    if (!pf.empty()) {
        ScanVendorBase(JoinPath(pf, L"Java"), false, out, seen);
        ScanVendorBase(JoinPath(pf, L"Eclipse Adoptium"), false, out, seen);
        ScanVendorBase(JoinPath(pf, L"Microsoft"), false, out, seen);
        ScanVendorBase(JoinPath(pf, L"Amazon Corretto"), false, out, seen);
        ScanVendorBase(JoinPath(pf, L"Zulu"), false, out, seen);
        ScanVendorBase(JoinPath(pf, L"BellSoft"), false, out, seen);
        ScanVendorBase(JoinPath(pf, L"Semeru"), false, out, seen);
        ScanVendorBase(JoinPath(pf, L"JetBrains"), true, out, seen);
        AddCandidate(out, seen, JoinPath(pf, L"Android\\Android Studio\\jbr\\bin\\javaw.exe"));
    }
    if (!lad.empty()) {
        ScanVendorBase(JoinPath(lad, L"Programs\\Eclipse Adoptium"), false, out, seen);
    }
    if (!pf86.empty()) {
        ScanRuntimeRoot(JoinPath(pf86, L"Minecraft Launcher\\runtime"), out, seen);
    }
    if (!lad.empty()) {
        ScanRuntimeRoot(JoinPath(lad, L"Packages\\Microsoft.4297127D64EC6_8wekyb3d8bbwe\\"
                                      L"LocalCache\\Local\\runtime"),
                        out, seen);
    }
    ScanRuntimeRoot(JoinPath(AppDataDir(), L".minecraft\\runtime"), out, seen);
    return out;
}

bool RunCapture(const std::wstring& exe, const std::wstring& args, std::string& output,
                DWORD timeoutMs) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return false;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                             OPEN_EXISTING, 0, nullptr);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.hStdInput = nul;

    std::wstring cmd = QuoteArg(exe) + (args.empty() ? L"" : L" " + args);
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    PROCESS_INFORMATION pi{};
    BOOL created = CreateProcessW(exe.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(writePipe);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!created) {
        CloseHandle(readPipe);
        return false;
    }

    DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (wait == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
    }

    char buf[4096];
    DWORD read = 0;
    while (ReadFile(readPipe, buf, sizeof(buf), &read, nullptr) && read > 0) {
        output.append(buf, read);
    }

    CloseHandle(readPipe);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return wait != WAIT_FAILED;
}

int ParseMajor(const std::string& version) {
    if (version.empty()) return 0;
    int major = 0;
    if (version.rfind("1.", 0) == 0) {
        major = atoi(version.c_str() + 2);
    } else {
        major = atoi(version.c_str());
    }
    return major;
}

int DesiredJavaMajor(int required) {
    if (required <= 8) return 8;
    if (required <= 17) return 17;
    if (required <= 21) return 21;
    return required;
}

std::wstring JavaExeForVersion(const std::wstring& path) {
    std::wstring name = ToLower(FileName(path));
    if (name == L"javaw.exe") {
        std::wstring java = JoinPath(PathDir(path), L"java.exe");
        if (FileExists(java)) return java;
    }
    return path;
}

}  // namespace

std::wstring NormalizeJavaPath(const std::wstring& path) {
    std::wstring p = Trim(path);
    if (p.empty()) return {};
    if (DirExists(p)) {
        std::wstring javaw = JoinPath(p, L"bin\\javaw.exe");
        if (FileExists(javaw)) return javaw;
        std::wstring java = JoinPath(p, L"bin\\java.exe");
        if (FileExists(java)) return java;
        javaw = JoinPath(p, L"javaw.exe");
        if (FileExists(javaw)) return javaw;
        return {};
    }
    if (FileExists(p)) return p;
    return {};
}

int GetJavaMajorVersion(const std::wstring& javaExe) {
    static std::map<std::wstring, int> cache;
    std::wstring key = ToLower(javaExe);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;

    std::wstring exe = JavaExeForVersion(javaExe);
    std::string output;
    int major = 0;
    if (RunCapture(exe, L"-version", output, 8000)) {
        std::smatch match;
        std::regex re("version\\s+\"([^\"]+)\"");
        if (std::regex_search(output, match, re) && match.size() > 1) {
            major = ParseMajor(match[1].str());
        } else {
            std::regex re2("openjdk\\s+([0-9][0-9._]*)");
            if (std::regex_search(output, match, re2) && match.size() > 1)
                major = ParseMajor(match[1].str());
        }
    }
    cache[key] = major;
    return major;
}

std::wstring EnsureJava(const std::wstring& gameRoot, int requiredMajor, IProgress& progress,
                        int pctStart, int pctEnd) {
    if (requiredMajor <= 0) requiredMajor = 8;
    if (pctEnd <= pctStart) pctEnd = pctStart + 1;

    int downloadMajor = DesiredJavaMajor(requiredMajor);
    auto candidates = ScanCandidates(gameRoot);
    std::wstring best;
    int bestMajor = 0;
    for (const auto& candidate : candidates) {
        int major = GetJavaMajorVersion(candidate);
        // Prefer the exact major version Minecraft was built for. Newer Java
        // versions often break old Minecraft releases.
        if (major == downloadMajor) {
            best = candidate;
            bestMajor = major;
            break;
        }
    }
    if (!best.empty()) {
        progress.Log(L"Найдена Java " + std::to_wstring(bestMajor) + L": " + best);
        return best;
    }

    std::wstring runtimeRoot = JoinPath(gameRoot, L"runtime");
    std::wstring runtimeDir = JoinPath(runtimeRoot, L"jre-" + std::to_wstring(downloadMajor));
    std::wstring existing = FindFileRecursive(runtimeDir, L"javaw.exe", 4);
    if (!existing.empty()) {
        int major = GetJavaMajorVersion(existing);
        if (major == downloadMajor) {
            progress.Log(L"Использую ранее скачанную Java " + std::to_wstring(major) + L": " + existing);
            return existing;
        }
    }

    progress.Status(L"Поиск Java " + std::to_wstring(downloadMajor) + L"...");
    std::wstring apiUrl =
        L"https://api.adoptium.net/v3/assets/latest/" + std::to_wstring(downloadMajor) +
        L"/hotspot?architecture=x64&image_type=jre&os=windows&vendor=eclipse";

    HttpClient http;
    std::string body = http.Get(apiUrl);
    json doc = json::parse(body);
    if (!doc.is_array() || doc.empty()) throw std::runtime_error("Не удалось найти Java для загрузки");
    const json& asset = doc[0];
    if (!asset.contains("binary") || !asset["binary"].contains("package"))
        throw std::runtime_error("Неожиданный ответ Adoptium API");
    const json& pkg = asset["binary"]["package"];
    std::wstring link = ToWide(pkg.value("link", std::string()));
    uint64_t expectedSize = pkg.value("size", (uint64_t)0);
    std::wstring versionName = ToWide(asset.value("version", json::object()).value("openjdk_version", std::string()));
    if (link.empty()) throw std::runtime_error("Adoptium API не вернул ссылку на JRE");

    progress.Log(L"Java " + std::to_wstring(downloadMajor) + L" не найдена. Скачиваю Temurin" +
                 (versionName.empty() ? L"" : L" " + versionName) +
                 (expectedSize ? L" (" + FormatBytes(expectedSize) + L")" : L"") + L"...");

    EnsureDir(runtimeRoot);
    std::wstring zipPath = runtimeDir + L".zip";
    if (!(FileExists(zipPath) && expectedSize > 0 && FileSize(zipPath) == expectedSize)) {
        int lastPct = -1;
        uint64_t totalBytes = expectedSize;
        if (totalBytes == 0) totalBytes = 1;
        uint64_t downloaded = 0;
        http.Download(link, zipPath, [&](uint64_t delta) {
            downloaded += delta;
            int pct = pctStart + (int)((pctEnd - pctStart) * 0.8 * std::min(1.0, (double)downloaded / totalBytes));
            if (pct != lastPct) {
                lastPct = pct;
                progress.Percent(pct);
                progress.Status(L"Скачивание Java " + std::to_wstring(downloadMajor) + L": " +
                                FormatBytes(downloaded) +
                                (expectedSize ? L" из " + FormatBytes(expectedSize) : L""));
            }
        });
    }

    progress.Status(L"Распаковка Java " + std::to_wstring(downloadMajor) + L"...");
    EnsureDir(runtimeDir);
    int lastPct = -1;
    int extractStart = pctStart + (int)((pctEnd - pctStart) * 0.8);
    std::wstring err;
    bool ok = ExtractZip(zipPath, runtimeDir, false, false, [&](int cur, int total) {
        if (total <= 0) return;
        int pct = extractStart + (pctEnd - extractStart) * cur / total;
        if (pct != lastPct) {
            lastPct = pct;
            progress.Percent(pct);
        }
    }, err);
    if (!ok) throw std::runtime_error(ToUtf8(err));

    std::wstring javaw = FindFileRecursive(runtimeDir, L"javaw.exe", 5);
    if (javaw.empty()) throw std::runtime_error("В скачанной Java не найден javaw.exe");
    int major = GetJavaMajorVersion(javaw);
    if (major < requiredMajor) {
        throw std::runtime_error("Скачанная Java не подходит: нужна " + std::to_string(requiredMajor) +
                                 "+, получена " + std::to_string(major));
    }
    DeleteFileW(zipPath.c_str());
    progress.Percent(pctEnd);
    progress.Log(L"Java " + std::to_wstring(major) + L" готова: " + javaw);
    return javaw;
}
