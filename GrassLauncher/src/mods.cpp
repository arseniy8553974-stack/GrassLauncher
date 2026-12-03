#include "mods.h"

#include "http.h"
#include "util.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <functional>
#include <set>
#include <stdexcept>

using nlohmann::json;

namespace {

const wchar_t* kModrinthApi = L"https://api.modrinth.com/v2";
const wchar_t* kFabricMeta = L"https://meta.fabricmc.net/v2";

std::wstring UrlEncode(const std::wstring& value) {
    static const char* hex = "0123456789ABCDEF";
    std::string utf8 = ToUtf8(value);
    std::string out;
    out.reserve(utf8.size() * 3);
    for (unsigned char c : utf8) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back((char)c);
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return ToWide(out);
}

json GetJson(HttpClient& http, const std::wstring& url, const wchar_t* what) {
    std::string body = http.Get(url);
    try {
        return json::parse(body);
    } catch (const std::exception& e) {
        throw std::runtime_error(ToUtf8(L"Ошибка разбора ответа " + std::wstring(what) + L": " +
                                       ToWide(e.what())));
    }
}

std::wstring JsonText(const json& doc, const char* key) {
    if (!doc.contains(key) || !doc[key].is_string()) return {};
    return ToWide(doc[key].get<std::string>());
}

struct FileChoice {
    std::wstring url;
    std::wstring filename;
    uint64_t size = 0;
};

struct VersionChoice {
    bool found = false;
    std::wstring id;
    std::vector<FileChoice> files;
    std::vector<std::wstring> requiredProjects;
};

VersionChoice FetchVersionChoice(HttpClient& http, const std::wstring& projectId,
                                 const std::wstring& gameVersion) {
    std::wstring url = std::wstring(kModrinthApi) + L"/project/" + UrlEncode(projectId) +
                       L"/version";
    if (!gameVersion.empty()) {
        url += L"?game_versions=" + UrlEncode(L"[\"" + gameVersion + L"\"]") +
               L"&loaders=" + UrlEncode(L"[\"fabric\"]");
    }
    json list = GetJson(http, url, L"Modrinth");
    VersionChoice choice;
    if (!list.is_array() || list.empty()) return choice;

    for (const auto& item : list) {
        if (!item.is_object()) continue;
        if (!item.contains("files") || !item["files"].is_array()) continue;
        const json* selected = nullptr;
        for (const auto& file : item["files"]) {
            if (!file.is_object()) continue;
            if (!selected) selected = &file;
            if (file.value("primary", false)) {
                selected = &file;
                break;
            }
        }
        if (!selected) continue;
        FileChoice file;
        file.url = JsonText(*selected, "url");
        file.filename = FileName(JsonText(*selected, "filename"));
        file.size = selected->value("size", (uint64_t)0);
        if (file.url.empty() || file.filename.empty()) continue;
        choice.found = true;
        choice.id = JsonText(item, "id");
        choice.files.push_back(std::move(file));

        if (item.contains("dependencies") && item["dependencies"].is_array()) {
            for (const auto& dep : item["dependencies"]) {
                if (!dep.is_object()) continue;
                if (dep.value("dependency_type", std::string()) != "required") continue;
                std::wstring depProject = JsonText(dep, "project_id");
                if (!depProject.empty()) choice.requiredProjects.push_back(depProject);
            }
        }
        break;
    }
    return choice;
}

}  // namespace

std::vector<ModSearchHit> SearchMods(const std::wstring& query, const std::wstring& gameVersion,
                                     int limit, IProgress& progress) {
    progress.Status(L"Поиск модов на Modrinth...");
    std::wstring facets = L"[[\"project_type:mod\"]";
    if (!gameVersion.empty())
        facets += L",[\"versions:" + gameVersion + L"\"]";
    facets += L",[\"categories:fabric\"]]";

    std::wstring url = std::wstring(kModrinthApi) + L"/search?query=" + UrlEncode(query) +
                       L"&facets=" + UrlEncode(facets) +
                       L"&limit=" + std::to_wstring(std::clamp(limit, 1, 50)) +
                       L"&index=" + (query.empty() ? L"downloads" : L"relevance");
    HttpClient http;
    json doc = GetJson(http, url, L"Modrinth");
    std::vector<ModSearchHit> hits;
    if (!doc.contains("hits") || !doc["hits"].is_array()) return hits;

    for (const auto& item : doc["hits"]) {
        if (!item.is_object()) continue;
        ModSearchHit hit;
        hit.projectId = JsonText(item, "project_id");
        hit.slug = JsonText(item, "slug");
        hit.title = JsonText(item, "title");
        hit.description = JsonText(item, "description");
        hit.author = JsonText(item, "author");
        hit.iconUrl = JsonText(item, "icon_url");
        hit.downloads = item.value("downloads", (uint64_t)0);
        if (item.contains("categories") && item["categories"].is_array()) {
            for (const auto& cat : item["categories"])
                if (cat.is_string()) hit.categories.push_back(ToWide(cat.get<std::string>()));
        }
        if (hit.projectId.empty() || hit.title.empty()) continue;
        hits.push_back(std::move(hit));
    }
    progress.Status(L"Найдено модов: " + std::to_wstring(hits.size()));
    return hits;
}

std::vector<std::wstring> InstallMod(const std::wstring& gameRoot, const std::wstring& projectId,
                                     const std::wstring& gameVersion, IProgress& progress) {
    std::wstring modsDir = JoinPath(gameRoot, L"mods");
    if (!EnsureDir(modsDir))
        throw std::runtime_error(ToUtf8(L"Не удалось создать папку модов: " + modsDir));

    HttpClient http;
    std::set<std::wstring> visitedProjects;
    std::set<std::wstring> installedFiles;
    std::vector<std::wstring> result;
    int fileCounter = 0;

    std::function<void(const std::wstring&, int, bool)> install =
        [&](const std::wstring& id, int depth, bool required) {
            std::wstring key = ToLower(id);
            if (key.empty() || !visitedProjects.insert(key).second) return;
            if (depth > 3) return;

            progress.Status(L"Получение списка файлов мода...");
            VersionChoice choice;
            try {
                choice = FetchVersionChoice(http, id, gameVersion);
            } catch (const std::exception& e) {
                if (required) throw;
                progress.Log(L"Не удалось проверить зависимость: " + ToWide(e.what()));
                return;
            }
            if (!choice.found) {
                if (required)
                    throw std::runtime_error(ToUtf8(
                        L"Для этой версии игры нет совместимого Fabric-мода (проект " + id + L")"));
                progress.Log(L"Зависимость недоступна для этой версии: " + id);
                return;
            }

            for (const auto& file : choice.files) {
                std::wstring dest = JoinPath(modsDir, file.filename);
                std::wstring lower = ToLower(file.filename);
                if (!installedFiles.insert(lower).second) continue;
                if (!FileExists(dest) || (file.size > 0 && FileSize(dest) != file.size)) {
                    progress.Status(L"Скачивание " + file.filename + L"...");
                    uint64_t downloaded = 0;
                    uint64_t total = file.size;
                    http.Download(file.url, dest, [&](uint64_t delta) {
                        downloaded += delta;
                        if (total > 0) {
                            int pct = (int)std::min<uint64_t>(100, downloaded * 100 / total);
                            progress.Percent(std::min(95, 10 + pct * 80 / 100));
                        }
                    });
                    if (file.size > 0 && FileSize(dest) != file.size)
                        throw std::runtime_error(
                            ToUtf8(L"Неверный размер скачанного файла: " + file.filename));
                }
                ++fileCounter;
                result.push_back(file.filename);
                progress.Log(L"Мод установлен: " + file.filename);
                progress.Percent(std::min(95, 10 + fileCounter * 15));
            }

            for (const auto& dep : choice.requiredProjects)
                install(dep, depth + 1, false);
        };

    install(projectId, 0, true);
    progress.Percent(100);
    progress.Status(L"Готово: установлено файлов " + std::to_wstring(result.size()));
    return result;
}

std::wstring FindFabricProfile(const std::wstring& gameRoot, const std::wstring& gameVersion) {
    std::wstring versionsDir = JoinPath(gameRoot, L"versions");
    if (!DirExists(versionsDir)) return {};
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(JoinPath(versionsDir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::wstring found;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring id = fd.cFileName;
        std::wstring jsonPath = JoinPath(versionsDir, id + L"\\" + id + L".json");
        std::vector<uint8_t> data;
        if (!ReadFileBytes(jsonPath, data) || data.empty()) continue;
        try {
            json doc = json::parse(std::string(data.begin(), data.end()));
            std::wstring parent = JsonText(doc, "inheritsFrom");
            std::wstring mainClass = JsonText(doc, "mainClass");
            if (parent == gameVersion && ContainsNoCase(mainClass, L"fabric")) {
                found = id;
                break;
            }
        } catch (...) {
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

std::wstring EnsureFabric(const std::wstring& gameRoot, const std::wstring& gameVersion,
                          IProgress& progress) {
    if (gameVersion.empty()) throw std::runtime_error("Не выбрана версия игры");
    std::wstring existing = FindFabricProfile(gameRoot, gameVersion);
    if (!existing.empty()) {
        progress.Log(L"Fabric уже установлен: " + existing);
        progress.Percent(100);
        return existing;
    }

    HttpClient http;
    progress.Status(L"Получение версий Fabric...");
    progress.Percent(5);
    std::wstring loaderUrl =
        std::wstring(kFabricMeta) + L"/versions/loader/" + UrlEncode(gameVersion);
    json loaders = GetJson(http, loaderUrl, L"Fabric");
    if (!loaders.is_array() || loaders.empty())
        throw std::runtime_error(ToUtf8(L"Fabric не поддерживает версию " + gameVersion));

    std::wstring loaderVersion;
    for (const auto& item : loaders) {
        if (!item.is_object() || !item.contains("loader") || !item["loader"].is_object()) continue;
        const json& loader = item["loader"];
        std::wstring version = JsonText(loader, "version");
        if (version.empty()) continue;
        if (loader.value("stable", false)) {
            loaderVersion = version;
            break;
        }
        if (loaderVersion.empty()) loaderVersion = version;
    }
    if (loaderVersion.empty())
        throw std::runtime_error("Не удалось определить версию Fabric");

    progress.Status(L"Загрузка профиля Fabric " + loaderVersion + L"...");
    progress.Percent(35);
    std::wstring profileUrl = std::wstring(kFabricMeta) + L"/versions/loader/" +
                              UrlEncode(gameVersion) + L"/" + UrlEncode(loaderVersion) +
                              L"/profile/json";
    json profile = GetJson(http, profileUrl, L"Fabric");
    std::wstring id = JsonText(profile, "id");
    std::wstring parent = JsonText(profile, "inheritsFrom");
    if (id.empty() || parent != gameVersion)
        throw std::runtime_error("Fabric вернул некорректный профиль версии");

    std::wstring dir = JoinPath(gameRoot, L"versions\\" + id);
    if (!EnsureDir(dir))
        throw std::runtime_error(ToUtf8(L"Не удалось создать папку Fabric: " + dir));
    std::string body = profile.dump();
    if (!WriteFileBytes(JoinPath(dir, id + L".json"), body.data(), body.size()))
        throw std::runtime_error("Не удалось сохранить профиль Fabric");

    progress.Log(L"Fabric установлен: " + id);
    progress.Percent(100);
    progress.Status(L"Fabric готов");
    return id;
}
