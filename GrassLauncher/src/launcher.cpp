#include "launcher.h"
#include "util.h"
#include "http.h"
#include "zip.h"
#include "java.h"

#include "nlohmann/json.hpp"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iterator>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

using nlohmann::json;

namespace {

const wchar_t* kManifestUrl = L"https://launchermeta.mojang.com/mc/game/version_manifest_v2.json";
const wchar_t* kManifestCacheName = L"version_manifest_v2.json";
const wchar_t* kLauncherName = L"GrassLauncher";
const wchar_t* kLauncherVersion = L"1.0";

struct RuleContext {
    std::wstring arch;
    std::wstring windowsVersion;
};

struct DlTask {
    std::wstring url;
    std::wstring dest;
    uint64_t size = 0;
};

struct Artifact {
    bool valid = false;
    std::wstring path;
    std::wstring url;
    uint64_t size = 0;
};

std::vector<std::wstring> Split(const std::wstring& s, wchar_t sep) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s) {
        if (c == sep) {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

std::vector<std::wstring> SplitWhitespace(const std::wstring& s) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s) {
        if (iswspace(c)) {
            if (!cur.empty()) {
                out.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::wstring HostArch() {
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) return L"arm64";
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) return L"amd64";
    return L"x86";
}

bool RulesAllow(const json& rules, const RuleContext& ctx) {
    if (!rules.is_array() || rules.empty()) return true;
    bool allowed = false;
    for (const auto& rule : rules) {
        if (!rule.is_object()) continue;
        bool matches = true;

        if (rule.contains("os")) {
            const json& os = rule["os"];
            if (os.contains("name")) {
                std::string name = os.value("name", std::string());
                if (name != "windows") matches = false;
            }
            if (matches && os.contains("arch")) {
                std::string arch = os.value("arch", std::string());
                if (ToWide(arch) != ctx.arch) matches = false;
            }
            if (matches && os.contains("version")) {
                std::string pattern = os.value("version", std::string());
                try {
                    std::regex re(pattern);
                    if (!std::regex_search(ToUtf8(ctx.windowsVersion), re)) matches = false;
                } catch (const std::regex_error&) {
                    matches = false;
                }
            }
        }

        if (matches && rule.contains("features")) {
            const json& features = rule["features"];
            if (features.is_object()) {
                for (auto it = features.begin(); it != features.end(); ++it) {
                    // The launcher never enables optional features.
                    if (it.value().is_boolean() && it.value().get<bool>()) {
                        matches = false;
                        break;
                    }
                }
            }
        }

        if (matches) {
            std::string action = rule.value("action", std::string());
            allowed = action == "allow";
        }
    }
    return allowed;
}

std::wstring ReplacePlaceholders(const std::wstring& input,
                                 const std::map<std::wstring, std::wstring>& values) {
    std::wstring out = input;
    for (const auto& kv : values) {
        out = ReplaceAll(out, L"${" + kv.first + L"}", kv.second);
    }
    return out;
}

void AppendArguments(const json& list, const RuleContext& ctx,
                     const std::map<std::wstring, std::wstring>& values,
                     std::vector<std::wstring>& out) {
    if (!list.is_array()) return;
    for (const auto& item : list) {
        if (item.is_string()) {
            out.push_back(ReplacePlaceholders(ToWide(item.get<std::string>()), values));
        } else if (item.is_object()) {
            if (!RulesAllow(item.value("rules", json::array()), ctx)) continue;
            if (!item.contains("value")) continue;
            const json& value = item["value"];
            if (value.is_string()) {
                out.push_back(ReplacePlaceholders(ToWide(value.get<std::string>()), values));
            } else if (value.is_array()) {
                for (const auto& v : value) {
                    if (v.is_string())
                        out.push_back(ReplacePlaceholders(ToWide(v.get<std::string>()), values));
                }
            }
        }
    }
}

bool NativeClassifierMatches(const std::wstring& classifier, const std::wstring& arch) {
    if (classifier.rfind(L"natives-", 0) != 0) return false;
    bool arm = classifier.find(L"arm64") != std::wstring::npos;
    bool x86 = classifier.find(L"-x86") != std::wstring::npos ||
               classifier.find(L"-32") != std::wstring::npos;
    if (arch == L"arm64") return arm;
    if (arch == L"x86") return x86;
    return !arm && !x86;
}

std::wstring MavenPath(const std::wstring& name, const std::wstring& classifier) {
    auto parts = Split(name, L':');
    if (parts.size() < 3) return {};
    std::wstring group = parts[0];
    std::replace(group.begin(), group.end(), L'.', L'/');
    const std::wstring& artifact = parts[1];
    const std::wstring& version = parts[2];
    std::wstring cls = classifier;
    if (cls.empty() && parts.size() > 3) cls = parts[3];
    std::wstring file = artifact + L"-" + version;
    if (!cls.empty()) file += L"-" + cls;
    file += L".jar";
    return group + L"/" + artifact + L"/" + version + L"/" + file;
}

Artifact GetArtifact(const json& lib, const std::wstring& classifier) {
    Artifact result;
    std::wstring name = ToWide(lib.value("name", std::string()));
    std::wstring path;
    std::wstring url;
    uint64_t size = 0;

    if (lib.contains("downloads")) {
        const json& downloads = lib["downloads"];
        const json* art = nullptr;
        if (classifier.empty()) {
            if (downloads.contains("artifact") && downloads["artifact"].is_object())
                art = &downloads["artifact"];
        } else if (downloads.contains("classifiers") && downloads["classifiers"].is_object() &&
                   downloads["classifiers"].contains(ToUtf8(classifier))) {
            art = &downloads["classifiers"][ToUtf8(classifier)];
        }
        if (art) {
            path = ToWide(art->value("path", std::string()));
            url = ToWide(art->value("url", std::string()));
            size = art->value("size", (uint64_t)0);
        }
    }

    if (path.empty()) path = MavenPath(name, classifier);
    if (url.empty() && !path.empty()) {
        std::wstring base = ToWide(lib.value("url", std::string("https://libraries.minecraft.net/")));
        if (base.empty()) base = L"https://libraries.minecraft.net/";
        if (base.back() != L'/') base += L'/';
        url = base + path;
    }
    if (path.empty() || url.empty()) return result;
    result.valid = true;
    result.path = path;
    result.url = url;
    result.size = size;
    return result;
}

std::wstring FindNativeTarget(const json& version, const std::wstring& base) {
    if (!version.contains("arguments")) return base;
    const json& args = version["arguments"];
    if (!args.contains("jvm") || !args["jvm"].is_array()) return base;
    const std::wstring prefix = L"-Djava.library.path=${natives_directory}";
    for (const auto& item : args["jvm"]) {
        if (!item.is_string()) continue;
        std::wstring s = ToWide(item.get<std::string>());
        if (s.rfind(prefix, 0) != 0) continue;
        std::wstring suffix = s.substr(prefix.size());
        if (suffix.empty()) return base;
        if (suffix[0] == L'/' || suffix[0] == L'\\') suffix = suffix.substr(1);
        while (!suffix.empty() && (suffix.back() == L'/' || suffix.back() == L'\\')) suffix.pop_back();
        if (suffix.empty()) return base;
        for (wchar_t& c : suffix) if (c == L'/') c = L'\\';
        if (suffix.find(L"..") != std::wstring::npos || suffix.find(L':') != std::wstring::npos)
            return base;
        return JoinPath(base, suffix);
    }
    return base;
}

std::string ReadTextFile(const std::wstring& path) {
    std::vector<uint8_t> data;
    if (!ReadFileBytes(path, data)) return {};
    return std::string(data.begin(), data.end());
}

json LoadJsonText(const std::string& text, const std::wstring& what) {
    try {
        return json::parse(text);
    } catch (const std::exception& e) {
        throw std::runtime_error(ToUtf8(L"Ошибка разбора " + what + L": " + ToWide(e.what())));
    }
}

void RunDownloadPool(const std::vector<DlTask>& tasks, IProgress& progress, int pctStart,
                     int pctEnd) {
    if (tasks.empty()) return;

    uint64_t totalBytes = 0;
    for (const auto& task : tasks) totalBytes += task.size;
    if (totalBytes == 0) totalBytes = 1;

    std::atomic<size_t> next{0};
    std::atomic<uint64_t> bytesDone{0};
    std::atomic<int> filesDone{0};
    std::atomic<bool> failed{false};
    std::atomic<long long> lastReport{0};
    std::mutex errorMutex;
    std::wstring firstError;

    const int totalFiles = (int)tasks.size();
    unsigned hw = std::thread::hardware_concurrency();
    int threadCount = (int)std::clamp<unsigned>(hw ? hw : 4, 4, 8);
    threadCount = std::min(threadCount, totalFiles);
    if (threadCount < 1) threadCount = 1;

    auto report = [&](bool force) {
        long long now = (long long)GetTickCount64();
        long long prev = lastReport.load(std::memory_order_relaxed);
        if (!force && now - prev < 120) return;
        if (!force && !lastReport.compare_exchange_strong(prev, now)) return;
        if (force) lastReport.store(now);

        uint64_t done = bytesDone.load();
        uint64_t capped = std::min(done, totalBytes);
        int pct = pctStart;
        if (totalBytes > 0)
            pct = pctStart + (int)((int64_t)(pctEnd - pctStart) * (int64_t)capped / (int64_t)totalBytes);
        pct = std::clamp(pct, pctStart, pctEnd);
        progress.Percent(pct);
        progress.Status(L"Загрузка файлов: " + std::to_wstring(filesDone.load()) + L" / " +
                        std::to_wstring(totalFiles) + L" · " + FormatBytes(capped) + L" из " +
                        FormatBytes(totalBytes));
    };

    auto workers = std::vector<std::thread>();
    workers.reserve(threadCount);
    for (int w = 0; w < threadCount; ++w) {
        workers.emplace_back([&]() {
            HttpClient http;
            for (;;) {
                if (failed.load()) break;
                size_t index = next.fetch_add(1);
                if (index >= tasks.size()) break;
                const DlTask& task = tasks[index];

                if (FileExists(task.dest) &&
                    (task.size == 0 || FileSize(task.dest) == task.size)) {
                    bytesDone += task.size;
                    filesDone++;
                    report(false);
                    continue;
                }

                uint64_t partial = 0;
                bool ok = false;
                std::wstring lastError;
                for (int attempt = 0; attempt < 3 && !failed.load(); ++attempt) {
                    try {
                        if (!EnsureDir(PathDir(task.dest)))
                            throw std::runtime_error(ToUtf8(L"Не удалось создать папку: " +
                                                           PathDir(task.dest)));
                        http.Download(task.url, task.dest, [&](uint64_t delta) {
                            partial += delta;
                            bytesDone += delta;
                            report(false);
                        });
                        if (task.size > 0 && FileSize(task.dest) != task.size) {
                            throw std::runtime_error(ToUtf8(
                                L"Неверный размер файла: " + FileName(task.dest)));
                        }
                        ok = true;
                        break;
                    } catch (const std::exception& e) {
                        bytesDone -= partial;
                        partial = 0;
                        lastError = ToWide(e.what());
                        if (attempt < 2) Sleep(400 * (attempt + 1));
                    }
                }
                if (!ok) {
                    {
                        std::lock_guard<std::mutex> lock(errorMutex);
                        if (firstError.empty()) firstError = lastError;
                    }
                    failed = true;
                    break;
                }
                filesDone++;
                report(false);
            }
        });
    }
    for (auto& t : workers) t.join();

    if (failed) {
        throw std::runtime_error(ToUtf8(firstError.empty() ? L"Ошибка загрузки файлов" : firstError));
    }
    progress.Percent(pctEnd);
    report(true);
}

std::vector<VersionEntry> ParseManifest(const std::string& text) {
    json doc = LoadJsonText(text, L"списка версий");
    if (!doc.contains("versions") || !doc["versions"].is_array())
        throw std::runtime_error("В манифесте нет списка версий");

    std::vector<VersionEntry> versions;
    for (const auto& item : doc["versions"]) {
        if (!item.is_object()) continue;
        std::string type = item.value("type", std::string());
        // Show the complete Mojang catalogue: releases, snapshots, beta and alpha.
        if (type != "release" && type != "snapshot" && type != "old_beta" &&
            type != "old_alpha")
            continue;
        std::string releaseTime = item.value("releaseTime", std::string());
        VersionEntry entry;
        entry.id = ToWide(item.value("id", std::string()));
        entry.type = ToWide(type);
        entry.url = ToWide(item.value("url", std::string()));
        entry.releaseTime = ToWide(releaseTime);
        if (entry.id.empty() || entry.url.empty()) continue;
        versions.push_back(std::move(entry));
    }
    std::stable_sort(versions.begin(), versions.end(),
                     [](const VersionEntry& a, const VersionEntry& b) {
                         return a.releaseTime > b.releaseTime;
                     });
    return versions;
}

std::wstring GetVersionUrl(const std::wstring& gameRoot, const std::wstring& versionId,
                           IProgress& progress) {
    auto versions = FetchVersionManifest(gameRoot, progress);
    for (const auto& v : versions) {
        if (v.id == versionId) return v.url;
    }
    throw std::runtime_error(ToUtf8(L"Версия не найдена в манифесте: " + versionId));
}

json LoadVersionJsonById(const std::wstring& root, const std::wstring& versionId, HttpClient& http,
                         IProgress& progress) {
    std::wstring versionDir = JoinPath(root, L"versions\\" + versionId);
    std::wstring jsonPath = JoinPath(versionDir, versionId + L".json");
    if (FileExists(jsonPath)) {
        std::string text = ReadTextFile(jsonPath);
        if (!text.empty()) {
            try {
                json doc = json::parse(text);
                if (doc.contains("id") && doc.contains("mainClass")) return doc;
            } catch (...) {
            }
        }
    }

    std::wstring url = GetVersionUrl(root, versionId, progress);
    progress.Status(L"Загрузка описания версии " + versionId + L"...");
    std::string body = http.Get(url);
    json doc = LoadJsonText(body, L"описания версии");
    if (!EnsureDir(versionDir))
        throw std::runtime_error(ToUtf8(L"Не удалось создать папку версии: " + versionDir));
    if (!WriteFileBytes(jsonPath, body.data(), body.size()))
        throw std::runtime_error(ToUtf8(L"Не удалось сохранить описание версии"));
    return doc;
}

// Fabric and other loaders describe themselves as a child profile with
// "inheritsFrom". The vanilla profile supplies the client jar, assets and
// game arguments; the child adds its launcher libraries and main class.
json MergeInheritedProfile(const json& parent, const json& child) {
    json merged = parent;
    for (const char* key : {"id", "mainClass", "type", "releaseTime", "time"}) {
        if (child.contains(key)) merged[key] = child[key];
    }
    if (child.contains("minecraftArguments"))
        merged["minecraftArguments"] = child["minecraftArguments"];

    json libs = parent.contains("libraries") && parent["libraries"].is_array()
                    ? parent["libraries"]
                    : json::array();
    std::set<std::string> names;
    for (const auto& lib : libs) {
        if (lib.is_object()) names.insert(lib.value("name", std::string()));
    }
    if (child.contains("libraries") && child["libraries"].is_array()) {
        for (const auto& lib : child["libraries"]) {
            if (!lib.is_object()) continue;
            std::string name = lib.value("name", std::string());
            if (!name.empty() && !names.insert(name).second) continue;
            libs.push_back(lib);
        }
    }
    merged["libraries"] = libs;

    json game = json::array();
    json jvm = json::array();
    if (parent.contains("arguments") && parent["arguments"].is_object()) {
        const json& args = parent["arguments"];
        if (args.contains("game") && args["game"].is_array()) game = args["game"];
        if (args.contains("jvm") && args["jvm"].is_array()) jvm = args["jvm"];
    }
    if (child.contains("arguments") && child["arguments"].is_object()) {
        const json& args = child["arguments"];
        if (args.contains("game") && args["game"].is_array()) {
            for (const auto& value : args["game"]) game.push_back(value);
        }
        if (args.contains("jvm") && args["jvm"].is_array()) {
            for (const auto& value : args["jvm"]) jvm.push_back(value);
        }
    }
    if (!game.empty() || !jvm.empty()) {
        merged["arguments"] = json::object();
        merged["arguments"]["game"] = game;
        merged["arguments"]["jvm"] = jvm;
    }
    return merged;
}

json LoadVersionJson(const LaunchRequest& request, HttpClient& http, IProgress& progress) {
    std::wstring root = request.gameRoot;
    std::wstring versionDir = JoinPath(root, L"versions\\" + request.versionId);
    std::wstring jsonPath = JoinPath(versionDir, request.versionId + L".json");

    if (FileExists(jsonPath)) {
        std::string text = ReadTextFile(jsonPath);
        if (!text.empty()) {
            try {
                json doc = json::parse(text);
                if (doc.contains("id") && doc.contains("mainClass")) return doc;
            } catch (...) {
            }
        }
    }

    std::wstring url = request.versionUrl;
    if (url.empty()) url = GetVersionUrl(root, request.versionId, progress);
    progress.Status(L"Загрузка описания версии " + request.versionId + L"...");
    std::string body = http.Get(url);
    json doc = LoadJsonText(body, L"описания версии");
    if (!EnsureDir(versionDir))
        throw std::runtime_error(ToUtf8(L"Не удалось создать папку версии: " + versionDir));
    if (!WriteFileBytes(jsonPath, body.data(), body.size()))
        throw std::runtime_error(ToUtf8(L"Не удалось сохранить описание версии"));
    progress.Log(L"Описание версии " + request.versionId + L" загружено");
    return doc;
}

json LoadAssetIndex(const LaunchRequest& request, const json& version, HttpClient& http,
                    IProgress& progress, std::wstring& indexPath, std::wstring& indexId,
                    std::wstring& indexUrl) {
    indexId.clear();
    indexUrl.clear();
    indexPath.clear();
    if (!version.contains("assetIndex") || !version["assetIndex"].is_object()) {
        indexId = ToWide(version.value("assets", std::string("legacy")));
        return json::object();
    }
    const json& info = version["assetIndex"];
    indexId = ToWide(info.value("id", std::string()));
    indexUrl = ToWide(info.value("url", std::string()));
    if (indexId.empty()) indexId = ToWide(version.value("assets", std::string("legacy")));

    indexPath = JoinPath(request.gameRoot, L"assets\\indexes\\" + indexId + L".json");
    if (FileExists(indexPath)) {
        std::string text = ReadTextFile(indexPath);
        if (!text.empty()) {
            try {
                json doc = json::parse(text);
                if (doc.contains("objects")) return doc;
            } catch (...) {
            }
        }
    }
    if (indexUrl.empty())
        throw std::runtime_error("В описании версии нет ссылки на индекс ресурсов");
    progress.Status(L"Загрузка индекса ресурсов...");
    std::string body = http.Get(indexUrl);
    json doc = LoadJsonText(body, L"индекса ресурсов");
    if (!EnsureDir(PathDir(indexPath)))
        throw std::runtime_error(ToUtf8(L"Не удалось создать папку ресурсов"));
    if (!WriteFileBytes(indexPath, body.data(), body.size()))
        throw std::runtime_error(ToUtf8(L"Не удалось сохранить индекс ресурсов"));
    return doc;
}

std::wstring MakeOfflineUuidImpl(const std::wstring& username) {
    std::string input = "OfflinePlayer:" + ToUtf8(username);
    unsigned char hash[16]{};
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, nullptr, 0) != 0)
        throw std::runtime_error("BCryptOpenAlgorithmProvider failed");
    NTSTATUS st = BCryptHash(alg, nullptr, 0, (PUCHAR)input.data(), (ULONG)input.size(), hash,
                             (ULONG)sizeof(hash));
    BCryptCloseAlgorithmProvider(alg, 0);
    if (st != 0) throw std::runtime_error("BCryptHash failed");
    hash[6] = (hash[6] & 0x0F) | 0x30;
    hash[8] = (hash[8] & 0x3F) | 0x80;
    wchar_t buf[40];
    swprintf_s(buf, L"%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
               hash[0], hash[1], hash[2], hash[3], hash[4], hash[5], hash[6], hash[7], hash[8],
               hash[9], hash[10], hash[11], hash[12], hash[13], hash[14], hash[15]);
    return buf;
}

}  // namespace

std::wstring DefaultGameDir() {
    return JoinPath(AppDataDir(), L".grasslauncher");
}

std::wstring OfflineUuid(const std::wstring& username) {
    return MakeOfflineUuidImpl(username);
}

bool IsVersionInstalled(const std::wstring& gameRoot, const std::wstring& versionId) {
    std::wstring dir = JoinPath(gameRoot, L"versions\\" + versionId);
    std::wstring jsonPath = JoinPath(dir, versionId + L".json");
    if (!FileExists(jsonPath)) return false;
    if (FileExists(JoinPath(dir, versionId + L".jar"))) return true;

    // Loader profiles do not have their own client jar; they inherit the
    // vanilla version's jar.
    std::string text = ReadTextFile(jsonPath);
    if (text.empty()) return false;
    try {
        json doc = json::parse(text);
        if (doc.contains("inheritsFrom") && doc["inheritsFrom"].is_string()) {
            std::wstring parentId = ToWide(doc["inheritsFrom"].get<std::string>());
            if (!parentId.empty() && parentId != versionId)
                return IsVersionInstalled(gameRoot, parentId);
        }
    } catch (...) {
    }
    return false;
}

std::vector<VersionEntry> FetchVersionManifest(const std::wstring& gameRoot, IProgress& progress) {
    progress.Status(L"Загрузка списка версий...");
    std::wstring cachePath = JoinPath(gameRoot, kManifestCacheName);
    EnsureDir(gameRoot);

    std::string body;
    bool fromCache = false;
    try {
        HttpClient http;
        body = http.Get(kManifestUrl);
        if (!body.empty() && WriteFileBytes(cachePath, body.data(), body.size()))
            progress.Log(L"Список версий обновлён");
    } catch (const std::exception& e) {
        if (FileExists(cachePath)) {
            body = ReadTextFile(cachePath);
            fromCache = true;
            progress.Log(L"Нет доступа к Mojang, использую сохранённый список версий");
        } else {
            throw std::runtime_error(ToUtf8(L"Не удалось получить список версий: " +
                                           ToWide(e.what())));
        }
    }

    auto versions = ParseManifest(body);
    if (versions.empty()) throw std::runtime_error("Список версий пуст");
    progress.Log((fromCache ? L"Версий в кэше: " : L"Доступно версий: ") +
                 std::to_wstring(versions.size()));
    return versions;
}

void InstallAndLaunch(const LaunchRequest& request, IProgress& progress) {
    progress.Percent(0);
    progress.Status(L"Подготовка...");

    std::wstring root = request.gameRoot;
    if (root.empty()) root = DefaultGameDir();
    if (!EnsureDir(root))
        throw std::runtime_error(ToUtf8(L"Не удалось создать папку игры: " + root));

    HttpClient http;
    json version = LoadVersionJson(request, http, progress);
    progress.Percent(1);

    std::wstring versionId = request.versionId;
    if (version.contains("inheritsFrom") && version["inheritsFrom"].is_string()) {
        std::wstring parentId = ToWide(version["inheritsFrom"].get<std::string>());
        if (parentId.empty() || parentId == versionId)
            throw std::runtime_error("Некорректный родительский профиль версии");
        progress.Status(L"Загрузка базовой версии " + parentId + L"...");
        json parent = LoadVersionJsonById(root, parentId, http, progress);
        version = MergeInheritedProfile(parent, version);
        progress.Log(L"Профиль " + versionId + L" использует базовую версию " + parentId);
    }

    std::wstring type = ToWide(version.value("type", std::string("release")));
    std::wstring mainClass = ToWide(version.value("mainClass", std::string()));
    if (mainClass.empty()) throw std::runtime_error("В описании версии нет mainClass");

    std::wstring versionDir = JoinPath(root, L"versions\\" + versionId);
    std::wstring clientJar = JoinPath(versionDir, versionId + L".jar");
    std::wstring librariesRoot = JoinPath(root, L"libraries");
    std::wstring assetsRoot = JoinPath(root, L"assets");
    std::wstring nativesBase = JoinPath(versionDir, L"natives");
    std::wstring nativesTarget = FindNativeTarget(version, nativesBase);
    std::wstring virtualAssets;

    std::wstring assetIndexPath;
    std::wstring assetIndexId;
    std::wstring assetIndexUrl;
    json assetIndex = LoadAssetIndex(request, version, http, progress, assetIndexPath,
                                     assetIndexId, assetIndexUrl);
    progress.Percent(2);

    std::vector<DlTask> tasks;
    std::set<std::wstring> seenDests;
    auto addTask = [&](const std::wstring& url, const std::wstring& dest, uint64_t size) {
        if (url.empty() || dest.empty()) return;
        if (!seenDests.insert(ToLower(dest)).second) return;
        tasks.push_back({url, dest, size});
    };

    // Client jar.
    bool hasClientInfo = false;
    if (version.contains("downloads") && version["downloads"].contains("client") &&
        version["downloads"]["client"].is_object()) {
        const json& client = version["downloads"]["client"];
        std::wstring url = ToWide(client.value("url", std::string()));
        if (!url.empty()) {
            addTask(url, clientJar, client.value("size", (uint64_t)0));
            hasClientInfo = true;
        }
    }
    if (!hasClientInfo && !FileExists(clientJar))
        throw std::runtime_error("В описании версии нет файла клиента");

    RuleContext ctx;
    ctx.arch = HostArch();
    ctx.windowsVersion = GetWindowsVersionString();

    std::vector<std::wstring> classpathJars;
    std::vector<std::wstring> nativeJars;
    std::set<std::wstring> classpathSeen;

    if (version.contains("libraries") && version["libraries"].is_array()) {
        for (const auto& lib : version["libraries"]) {
            if (!lib.is_object()) continue;
            if (!RulesAllow(lib.value("rules", json::array()), ctx)) continue;

            std::wstring name = ToWide(lib.value("name", std::string()));
            auto parts = Split(name, L':');
            std::wstring classifier = parts.size() > 3 ? parts[3] : L"";

            bool modernNative = classifier.rfind(L"natives-", 0) == 0;
            if (modernNative) {
                if (!NativeClassifierMatches(classifier, ctx.arch)) continue;
                Artifact art = GetArtifact(lib, L"");
                if (!art.valid) continue;
                std::wstring dest = JoinPath(librariesRoot, art.path);
                addTask(art.url, dest, art.size);
                nativeJars.push_back(dest);
                if (classpathSeen.insert(ToLower(dest)).second) classpathJars.push_back(dest);
                continue;
            }

            if (lib.contains("natives") && lib["natives"].is_object()) {
                std::wstring key = ToWide(lib["natives"].value("windows", std::string()));
                if (!key.empty()) {
                    key = ReplaceAll(key, L"${arch}", ctx.arch == L"x86" ? L"32" : L"64");
                    Artifact art = GetArtifact(lib, key);
                    if (art.valid) {
                        std::wstring dest = JoinPath(librariesRoot, art.path);
                        addTask(art.url, dest, art.size);
                        nativeJars.push_back(dest);
                    }
                }
                continue;
            }

            Artifact art = GetArtifact(lib, L"");
            if (!art.valid) continue;
            std::wstring dest = JoinPath(librariesRoot, art.path);
            addTask(art.url, dest, art.size);
            if (classpathSeen.insert(ToLower(dest)).second) classpathJars.push_back(dest);
        }
    }

    // Logging configuration.
    std::wstring logConfigPath;
    if (version.contains("logging") && version["logging"].is_object() &&
        version["logging"].contains("client")) {
        const json& logging = version["logging"]["client"];
        if (logging.contains("file") && logging["file"].is_object()) {
            const json& file = logging["file"];
            std::wstring id = ToWide(file.value("id", std::string()));
            std::wstring url = ToWide(file.value("url", std::string()));
            if (!id.empty() && !url.empty()) {
                logConfigPath = JoinPath(assetsRoot, L"log_configs\\" + id);
                addTask(url, logConfigPath, file.value("size", (uint64_t)0));
            }
        }
    }

    // Asset objects.
    std::vector<std::pair<std::wstring, std::wstring>> assetMap;
    if (assetIndex.contains("objects") && assetIndex["objects"].is_object()) {
        for (auto it = assetIndex["objects"].begin(); it != assetIndex["objects"].end(); ++it) {
            if (!it.value().is_object()) continue;
            std::string hash = it.value().value("hash", std::string());
            uint64_t size = it.value().value("size", (uint64_t)0);
            if (hash.size() < 2) continue;
            std::wstring hashW = ToWide(hash);
            std::wstring dir = JoinPath(assetsRoot, L"objects\\" + hashW.substr(0, 2));
            std::wstring dest = JoinPath(dir, hashW);
            std::wstring url = L"https://resources.download.minecraft.net/" + hashW.substr(0, 2) +
                               L"/" + hashW;
            addTask(url, dest, size);
            if (assetIndex.value("virtual", false))
                assetMap.emplace_back(ToWide(it.key()), dest);
        }
    }

    uint64_t totalDownload = 0;
    for (const auto& t : tasks) totalDownload += t.size;
    progress.Log(L"Файлов к загрузке: " + std::to_wstring(tasks.size()) + L" (" +
                 FormatBytes(totalDownload) + L")");
    RunDownloadPool(tasks, progress, 2, 62);

    // Extract native libraries.
    progress.Status(L"Распаковка нативных библиотек...");
    progress.Percent(62);
    if (!nativeJars.empty()) {
        if (!EnsureDir(nativesTarget))
            throw std::runtime_error(ToUtf8(L"Не удалось создать папку нативных библиотек"));
        int idx = 0;
        for (const auto& jar : nativeJars) {
            ++idx;
            std::wstring err;
            int start = 62 + (int)((int64_t)2 * (idx - 1) / (int64_t)nativeJars.size());
            int end = 62 + (int)((int64_t)2 * idx / (int64_t)nativeJars.size());
            bool ok = ExtractZip(jar, nativesTarget, true, true,
                                 [&](int cur, int total) {
                                     if (total <= 0) return;
                                     progress.Percent(start + (end - start) * cur / total);
                                 },
                                 err);
            if (!ok) throw std::runtime_error(ToUtf8(err));
        }
        progress.Log(L"Распаковано нативных библиотек: " + std::to_wstring(nativeJars.size()));
    }

    // Legacy virtual assets (pre-1.7 versions; kept for compatibility).
    std::wstring gameAssets = assetsRoot;
    if (!assetMap.empty()) {
        progress.Status(L"Подготовка ресурсов...");
        virtualAssets = JoinPath(assetsRoot, L"virtual\\" + assetIndexId);
        gameAssets = virtualAssets;
        if (!EnsureDir(virtualAssets))
            throw std::runtime_error(ToUtf8(L"Не удалось создать папку виртуальных ресурсов"));
        int done = 0;
        for (const auto& entry : assetMap) {
            std::wstring relative = entry.first;
            for (wchar_t& c : relative) if (c == L'/') c = L'\\';
            std::wstring dest = JoinPath(virtualAssets, relative);
            EnsureDir(PathDir(dest));
            if (!FileExists(dest)) CopyFileW(entry.second.c_str(), dest.c_str(), FALSE);
            ++done;
            if ((done & 63) == 0)
                progress.Percent(64 + 2 * done / (int)assetMap.size());
        }
        progress.Percent(66);
    }

    // Java.
    int requiredMajor = 8;
    if (version.contains("javaVersion") && version["javaVersion"].is_object())
        requiredMajor = version["javaVersion"].value("majorVersion", 8);
    if (requiredMajor <= 0) requiredMajor = 8;

    std::wstring javaExe;
    int javaMajor = 0;
    if (!request.javaPath.empty()) {
        javaExe = NormalizeJavaPath(request.javaPath);
        if (javaExe.empty())
            throw std::runtime_error(ToUtf8(L"Указанный путь к Java не найден: " + request.javaPath));
        javaMajor = GetJavaMajorVersion(javaExe);
        if (javaMajor > 0 && javaMajor < requiredMajor)
            throw std::runtime_error(ToUtf8(L"Java " + std::to_wstring(javaMajor) +
                                           L" не подходит: версии нужна Java " +
                                           std::to_wstring(requiredMajor) + L"+"));
        progress.Log(L"Использую Java " + (javaMajor ? std::to_wstring(javaMajor) : L"(версия неизвестна)") +
                     L": " + javaExe);
    } else {
        javaExe = EnsureJava(root, requiredMajor, progress, 66, 94);
        javaMajor = GetJavaMajorVersion(javaExe);
    }
    if (javaExe.empty()) throw std::runtime_error("Не удалось найти или скачать Java");

    // Build launch arguments.
    progress.Status(L"Формирование аргументов запуска...");
    progress.Percent(95);

    std::wstring classpath;
    for (const auto& jar : classpathJars) {
        classpath += jar;
        classpath += L';';
    }
    classpath += clientJar;

    std::map<std::wstring, std::wstring> ph;
    ph[L"auth_player_name"] = request.username;
    ph[L"version_name"] = versionId;
    ph[L"game_directory"] = root;
    ph[L"assets_root"] = assetsRoot;
    ph[L"game_assets"] = gameAssets;
    ph[L"assets_index_name"] = assetIndexId.empty() ? L"legacy" : assetIndexId;
    ph[L"auth_uuid"] = OfflineUuid(request.username);
    ph[L"auth_access_token"] = L"0";
    ph[L"auth_session"] = L"-";
    ph[L"user_type"] = L"legacy";
    ph[L"version_type"] = type;
    ph[L"user_properties"] = L"{}";
    ph[L"profile_properties"] = L"{}";
    ph[L"clientid"] = L"";
    ph[L"auth_xuid"] = L"";
    ph[L"launcher_name"] = kLauncherName;
    ph[L"launcher_version"] = kLauncherVersion;
    ph[L"natives_directory"] = nativesBase;
    ph[L"classpath"] = classpath;
    ph[L"classpath_separator"] = L";";
    ph[L"library_directory"] = librariesRoot;
    ph[L"resolution_width"] = L"854";
    ph[L"resolution_height"] = L"480";
    ph[L"quickPlayPath"] = L"";
    ph[L"quickPlaySingleplayer"] = L"";
    ph[L"quickPlayMultiplayer"] = L"";
    ph[L"quickPlayRealms"] = L"";

    std::vector<std::wstring> jvmArgs;
    jvmArgs.push_back(L"-Xms" + std::to_wstring(std::min(request.ramMb, 1024)) + L"M");
    jvmArgs.push_back(L"-Xmx" + std::to_wstring(request.ramMb) + L"M");
    jvmArgs.push_back(L"-XX:+UseG1GC");
    jvmArgs.push_back(L"-XX:MaxGCPauseMillis=50");
    jvmArgs.push_back(L"-Dfile.encoding=UTF-8");
    jvmArgs.push_back(L"-Dminecraft.launcher.brand=" + std::wstring(kLauncherName));
    jvmArgs.push_back(L"-Dminecraft.launcher.version=" + std::wstring(kLauncherVersion));

    bool hasClasspathArg = false;
    if (version.contains("arguments") && version["arguments"].is_object() &&
        version["arguments"].contains("jvm")) {
        AppendArguments(version["arguments"]["jvm"], ctx, ph, jvmArgs);
        for (const auto& arg : jvmArgs) {
            if (arg == L"-cp" || arg == L"-classpath" || arg == L"--classpath") {
                hasClasspathArg = true;
                break;
            }
        }
    }
    if (!hasClasspathArg) {
        jvmArgs.push_back(L"-Djava.library.path=" + nativesTarget);
        jvmArgs.push_back(L"-cp");
        jvmArgs.push_back(classpath);
    }
    if (!logConfigPath.empty() && FileExists(logConfigPath))
        jvmArgs.push_back(L"-Dlog4j.configurationFile=" + logConfigPath);

    std::vector<std::wstring> gameArgs;
    if (version.contains("arguments") && version["arguments"].is_object() &&
        version["arguments"].contains("game")) {
        AppendArguments(version["arguments"]["game"], ctx, ph, gameArgs);
    } else if (version.contains("minecraftArguments")) {
        auto legacy = SplitWhitespace(ToWide(version.value("minecraftArguments", std::string())));
        for (const auto& arg : legacy)
            gameArgs.push_back(ReplacePlaceholders(arg, ph));
    }

    std::wstring command = QuoteArg(javaExe);
    for (const auto& arg : jvmArgs) command += L" " + QuoteArg(arg);
    command += L" " + QuoteArg(mainClass);
    for (const auto& arg : gameArgs) command += L" " + QuoteArg(arg);

    std::wstring logsDir = JoinPath(root, L"logs");
    EnsureDir(logsDir);
    std::string commandUtf8 = ToUtf8(command);
    WriteFileBytes(JoinPath(logsDir, L"launcher_last_command.txt"), commandUtf8.data(),
                   commandUtf8.size());

    // Redirect the game's console output to files. Minecraft keeps its own
    // log4j files, but early JVM/DLL failures only appear on stderr.
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    std::wstring outPath = JoinPath(logsDir, L"game_stdout.txt");
    std::wstring errPath = JoinPath(logsDir, L"game_stderr.txt");
    HANDLE hOut = CreateFileW(outPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE hErr = CreateFileW(errPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE hNul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                              OPEN_EXISTING, 0, nullptr);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    bool redirect = hOut != INVALID_HANDLE_VALUE && hErr != INVALID_HANDLE_VALUE &&
                    hNul != INVALID_HANDLE_VALUE;
    if (redirect) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = hOut;
        si.hStdError = hErr;
        si.hStdInput = hNul;
    }
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmdBuf(command.begin(), command.end());
    cmdBuf.push_back(L'\0');
    BOOL created = CreateProcessW(javaExe.c_str(), cmdBuf.data(), nullptr, nullptr,
                                  redirect ? TRUE : FALSE, CREATE_NO_WINDOW, nullptr,
                                  root.c_str(), &si, &pi);
    DWORD createError = created ? 0 : GetLastError();
    if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
    if (hErr != INVALID_HANDLE_VALUE) CloseHandle(hErr);
    if (hNul != INVALID_HANDLE_VALUE) CloseHandle(hNul);
    if (!created) {
        throw std::runtime_error(ToUtf8(L"Не удалось запустить игру: " + Win32ErrorText(createError)));
    }
    DWORD pid = pi.dwProcessId;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    progress.Log(L"Игра запущена (PID " + std::to_wstring(pid) + L")");
    progress.Status(L"Игра запущена");
    progress.Percent(100);
}
