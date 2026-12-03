#pragma once

#include <string>
#include <functional>

// Extracts a zip archive. If flatten is true, all files are written directly
// into destDir using only their base name (used for native jars).
// Returns false and fills error on failure.
bool ExtractZip(const std::wstring& zipPath, const std::wstring& destDir, bool flatten,
                bool skipMetaInf, const std::function<void(int, int)>& onProgress,
                std::wstring& error);
