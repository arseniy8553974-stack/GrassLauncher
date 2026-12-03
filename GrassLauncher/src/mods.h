#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "progress.h"

struct ModSearchHit {
    std::wstring projectId;
    std::wstring slug;
    std::wstring title;
    std::wstring description;
    std::wstring author;
    std::wstring iconUrl;
    uint64_t downloads = 0;
    std::vector<std::wstring> categories;
};

// Searches Modrinth for Fabric mods compatible with gameVersion.
std::vector<ModSearchHit> SearchMods(const std::wstring& query, const std::wstring& gameVersion,
                                     int limit, IProgress& progress);

// Downloads the newest compatible Fabric build of a project and all required
// dependencies into <gameRoot>\mods. Returns the installed file names.
std::vector<std::wstring> InstallMod(const std::wstring& gameRoot, const std::wstring& projectId,
                                     const std::wstring& gameVersion, IProgress& progress);

// Returns the id of an installed Fabric profile for gameVersion, or an empty
// string when Fabric is not installed.
std::wstring FindFabricProfile(const std::wstring& gameRoot, const std::wstring& gameVersion);

// Installs the newest stable Fabric loader profile for gameVersion and returns
// its version id. If a suitable profile already exists it is reused.
std::wstring EnsureFabric(const std::wstring& gameRoot, const std::wstring& gameVersion,
                          IProgress& progress);
