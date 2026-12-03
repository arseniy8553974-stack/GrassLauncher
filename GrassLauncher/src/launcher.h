#pragma once

#include <string>
#include <vector>
#include "progress.h"

struct VersionEntry {
    std::wstring id;
    std::wstring type;
    std::wstring url;
    std::wstring releaseTime;
};

struct LaunchRequest {
    std::wstring gameRoot;
    std::wstring versionId;
    std::wstring versionUrl;
    std::wstring username;
    std::wstring javaPath;
    int ramMb = 4096;
};

std::vector<VersionEntry> FetchVersionManifest(const std::wstring& gameRoot, IProgress& progress);
bool IsVersionInstalled(const std::wstring& gameRoot, const std::wstring& versionId);
std::wstring OfflineUuid(const std::wstring& username);
std::wstring DefaultGameDir();
void InstallAndLaunch(const LaunchRequest& request, IProgress& progress);
