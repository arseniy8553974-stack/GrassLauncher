#include "util.h"

#include <shlobj.h>
#include <vector>
#include <cwchar>
#include <algorithm>

std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out((size_t)len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), len);
    return out;
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    std::wstring out = a;
    if (out.back() != L'\\' && out.back() != L'/') out += L'\\';
    if (b.front() == L'\\' || b.front() == L'/') out += b.substr(1);
    else out += b;
    return out;
}

std::wstring PathDir(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return {};
    if (pos == 2 && path.size() > 2 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, pos);
}

std::wstring FileName(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return path;
    return path.substr(pos + 1);
}

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    if (n == 0) return L".";
    return PathDir(std::wstring(buf, n));
}

std::wstring AppDataDir() {
    wchar_t buf[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf)))
        return buf;
    return GetEnvVar(L"APPDATA");
}

std::wstring LocalAppDataDir() {
    wchar_t buf[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf)))
        return buf;
    return GetEnvVar(L"LOCALAPPDATA");
}

std::wstring GetEnvVar(const wchar_t* name) {
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0) return {};
    std::wstring out(n, L'\0');
    GetEnvironmentVariableW(name, out.data(), n);
    if (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

bool FileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

uint64_t FileSize(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    return ((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
}

bool EnsureDir(const std::wstring& path) {
    if (path.empty()) return false;
    std::wstring p = path;
    for (wchar_t& c : p) if (c == L'/') c = L'\\';
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    DWORD attr = GetFileAttributesW(p.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    std::wstring parent = PathDir(p);
    if (!parent.empty() && parent != p) {
        if (!EnsureDir(parent)) return false;
    }
    if (!CreateDirectoryW(p.c_str(), nullptr)) {
        DWORD err = GetLastError();
        if (err == ERROR_ALREADY_EXISTS) return true;
        return false;
    }
    return true;
}

bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 0 || size.QuadPart > (LONGLONG)1 << 31) {
        CloseHandle(h);
        return false;
    }
    out.resize((size_t)size.QuadPart);
    DWORD total = 0;
    while (total < out.size()) {
        DWORD read = 0;
        if (!ReadFile(h, out.data() + total, (DWORD)(out.size() - total), &read, nullptr) || read == 0) {
            CloseHandle(h);
            return false;
        }
        total += read;
    }
    CloseHandle(h);
    return true;
}

bool WriteFileBytes(const std::wstring& path, const void* data, size_t size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    size_t total = 0;
    while (total < size) {
        DWORD written = 0;
        DWORD chunk = (DWORD)std::min<size_t>(size - total, 1u << 24);
        if (!WriteFile(h, p + total, chunk, &written, nullptr) || written == 0) {
            CloseHandle(h);
            return false;
        }
        total += written;
    }
    CloseHandle(h);
    return true;
}

std::wstring FormatInt(uint64_t value) {
    return std::to_wstring(value);
}

std::wstring FormatBytes(uint64_t bytes) {
    wchar_t buf[64];
    if (bytes >= (uint64_t)1 << 30) {
        swprintf_s(buf, L"%.1f ГБ", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= (uint64_t)1 << 20) {
        swprintf_s(buf, L"%.1f МБ", (double)bytes / (1024.0 * 1024.0));
    } else if (bytes >= 1024) {
        swprintf_s(buf, L"%.0f КБ", (double)bytes / 1024.0);
    } else {
        swprintf_s(buf, L"%llu Б", (unsigned long long)bytes);
    }
    std::wstring s(buf);
    std::replace(s.begin(), s.end(), L'.', L',');
    return s;
}

std::wstring QuoteArg(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    bool needQuotes = arg.find_first_of(L" \t\n\v\"") != std::wstring::npos;
    if (!needQuotes) return arg;

    std::wstring out;
    out.push_back(L'"');
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

std::wstring Win32ErrorText(DWORD code) {
    wchar_t* buf = nullptr;
    DWORD len = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                   FORMAT_MESSAGE_IGNORE_INSERTS,
                               nullptr, code, 0, (LPWSTR)&buf, 0, nullptr);
    std::wstring out;
    if (len && buf) out.assign(buf, len);
    if (buf) LocalFree(buf);
    while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n' || out.back() == L' ')) out.pop_back();
    if (out.empty()) out = L"код " + std::to_wstring(code);
    return out;
}

std::wstring ToLower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(s.data(), (DWORD)s.size());
    return s;
}

bool ContainsNoCase(const std::wstring& haystack, const std::wstring& needle) {
    if (needle.empty()) return true;
    return ToLower(haystack).find(ToLower(needle)) != std::wstring::npos;
}

std::wstring ReplaceAll(std::wstring s, const std::wstring& from, const std::wstring& to) {
    if (from.empty()) return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::wstring::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

std::wstring Trim(const std::wstring& s) {
    size_t b = 0, e = s.size();
    while (b < e && iswspace(s[b])) ++b;
    while (e > b && iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring FormatRuDate(const std::string& iso) {
    static const wchar_t* months[] = {L"янв", L"фев", L"мар", L"апр", L"мая", L"июн",
                                      L"июл", L"авг", L"сен", L"окт", L"ноя", L"дек"};
    if (iso.size() < 10) return ToWide(iso);
    int y = 0, m = 0, d = 0;
    if (swscanf_s(ToWide(iso.substr(0, 10)).c_str(), L"%d-%d-%d", &y, &m, &d) != 3) return ToWide(iso);
    if (m < 1 || m > 12) return ToWide(iso);
    wchar_t buf[64];
    swprintf_s(buf, L"%d %s %d", d, months[m - 1], y);
    return buf;
}

std::wstring NowTimeString() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[16];
    swprintf_s(buf, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
    return buf;
}

static std::wstring FindFileRecursiveImpl(const std::wstring& dir, const wchar_t* fileName, int depth) {
    if (depth < 0) return {};
    std::wstring pattern = JoinPath(dir, L"*");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::wstring found;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring full = JoinPath(dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            found = FindFileRecursiveImpl(full, fileName, depth - 1);
        } else if (_wcsicmp(fd.cFileName, fileName) == 0) {
            found = full;
        }
        if (!found.empty()) break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

std::wstring FindFileRecursive(const std::wstring& root, const wchar_t* fileName, int maxDepth) {
    if (!DirExists(root)) return {};
    return FindFileRecursiveImpl(root, fileName, maxDepth);
}

std::wstring GetWindowsVersionString() {
    typedef LONG(WINAPI * RtlGetVersionFn)(PRTL_OSVERSIONINFOW);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto fn = ntdll ? (RtlGetVersionFn)GetProcAddress(ntdll, "RtlGetVersion") : nullptr;
    if (fn) {
        RTL_OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof(info);
        if (fn(&info) == 0) {
            wchar_t buf[64];
            swprintf_s(buf, L"%lu.%lu.%lu", info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber);
            return buf;
        }
    }
    return L"10.0.0";
}

bool IsHost64Bit() {
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    return si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
           si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64;
}
