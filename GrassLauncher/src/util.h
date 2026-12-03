#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <string>
#include <vector>
#include <cstdint>

std::string ToUtf8(const std::wstring& w);
std::wstring ToWide(const std::string& s);

std::wstring JoinPath(const std::wstring& a, const std::wstring& b);
std::wstring PathDir(const std::wstring& path);
std::wstring FileName(const std::wstring& path);
std::wstring ExeDir();
std::wstring AppDataDir();
std::wstring LocalAppDataDir();
std::wstring GetEnvVar(const wchar_t* name);

bool FileExists(const std::wstring& path);
bool DirExists(const std::wstring& path);
uint64_t FileSize(const std::wstring& path);
bool EnsureDir(const std::wstring& path);

bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out);
bool WriteFileBytes(const std::wstring& path, const void* data, size_t size);

std::wstring FormatBytes(uint64_t bytes);
std::wstring FormatInt(uint64_t value);
std::wstring QuoteArg(const std::wstring& arg);
std::wstring Win32ErrorText(DWORD code);
std::wstring ToLower(std::wstring s);
bool ContainsNoCase(const std::wstring& haystack, const std::wstring& needle);
std::wstring ReplaceAll(std::wstring s, const std::wstring& from, const std::wstring& to);
std::wstring Trim(const std::wstring& s);
std::wstring FormatRuDate(const std::string& iso);
std::wstring NowTimeString();
std::wstring FindFileRecursive(const std::wstring& root, const wchar_t* fileName, int maxDepth);
std::wstring GetWindowsVersionString();
bool IsHost64Bit();
