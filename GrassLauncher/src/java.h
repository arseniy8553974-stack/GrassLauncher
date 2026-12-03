#pragma once

#include <string>
#include "progress.h"

// Normalizes a user supplied Java path (file or directory) to an executable.
std::wstring NormalizeJavaPath(const std::wstring& path);

// Returns the major Java version (8, 17, 21, 25...) or 0 if unknown.
int GetJavaMajorVersion(const std::wstring& javaExe);

// Finds a suitable local Java or downloads a Temurin JRE from Adoptium.
// Progress is reported in the [pctStart, pctEnd] range.
std::wstring EnsureJava(const std::wstring& gameRoot, int requiredMajor, IProgress& progress,
                        int pctStart, int pctEnd);
