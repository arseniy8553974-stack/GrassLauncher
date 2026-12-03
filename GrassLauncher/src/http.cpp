#include "http.h"
#include "util.h"

#include <stdexcept>
#include <vector>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

namespace {
std::string HttpError(const wchar_t* what) {
    std::wstring msg = std::wstring(what) + L": " + Win32ErrorText(GetLastError());
    return ToUtf8(msg);
}

struct UrlParts {
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 0;
    bool secure = false;
};

UrlParts ParseUrl(const std::wstring& url) {
    UrlParts parts;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) {
        throw std::runtime_error(HttpError(L"Некорректный URL"));
    }
    parts.host.assign(uc.lpszHostName, uc.dwHostNameLength);
    parts.path.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0 && uc.lpszExtraInfo)
        parts.path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    parts.port = uc.nPort;
    parts.secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    return parts;
}
}  // namespace

HttpClient::HttpClient() {
    DWORD accessType = WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;
    session_ = WinHttpOpen(L"GrassLauncher/1.0", accessType, WINHTTP_NO_PROXY_NAME,
                           WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session_) {
        accessType = WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
        session_ = WinHttpOpen(L"GrassLauncher/1.0", accessType, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session_) throw std::runtime_error(HttpError(L"WinHttpOpen"));
    WinHttpSetTimeouts(session_, 15000, 15000, 30000, 60000);
}

HttpClient::~HttpClient() {
    for (auto& kv : connects_) {
        if (kv.second) WinHttpCloseHandle(kv.second);
    }
    if (session_) WinHttpCloseHandle(session_);
}

HINTERNET HttpClient::Connect(const std::wstring& host, INTERNET_PORT port, bool secure) {
    std::wstring key = (secure ? L"https://" : L"http://") + host + L":" + std::to_wstring(port);
    auto it = connects_.find(key);
    if (it != connects_.end()) return it->second;

    HINTERNET conn = WinHttpConnect(session_, host.c_str(), port, 0);
    if (!conn) throw std::runtime_error(HttpError(L"WinHttpConnect"));
    connects_[key] = conn;
    return conn;
}

HINTERNET HttpClient::OpenRequest(const std::wstring& url, bool& secureOut) {
    UrlParts parts = ParseUrl(url);
    secureOut = parts.secure;
    HINTERNET conn = Connect(parts.host, parts.port, parts.secure);

    DWORD flags = parts.secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET req = WinHttpOpenRequest(conn, L"GET", parts.path.c_str(), nullptr,
                                       WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!req) throw std::runtime_error(HttpError(L"WinHttpOpenRequest"));

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    WinHttpAddRequestHeaders(req,
                             L"User-Agent: GrassLauncher/1.0\r\n"
                             L"Accept: */*\r\n"
                             L"Cache-Control: no-cache\r\n",
                             (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);

    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(req);
        SetLastError(err);
        throw std::runtime_error(HttpError(L"WinHttpSendRequest"));
    }
    if (!WinHttpReceiveResponse(req, nullptr)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(req);
        SetLastError(err);
        throw std::runtime_error(HttpError(L"WinHttpReceiveResponse"));
    }

    DWORD status = 0;
    DWORD len = sizeof(status);
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(req);
        SetLastError(err);
        throw std::runtime_error(HttpError(L"WinHttpQueryHeaders"));
    }
    if (status != 200 && status != 206) {
        WinHttpCloseHandle(req);
        throw std::runtime_error("HTTP " + std::to_string(status) + ": " + ToUtf8(url));
    }
    return req;
}

void HttpClient::ReadResponse(HINTERNET request,
                              const std::function<void(const uint8_t*, DWORD)>& sink) {
    std::vector<uint8_t> buffer(64 * 1024);
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            throw std::runtime_error(HttpError(L"WinHttpQueryDataAvailable"));
        }
        if (available == 0) break;
        while (available > 0) {
            DWORD toRead = (DWORD)std::min<size_t>(available, buffer.size());
            DWORD read = 0;
            if (!WinHttpReadData(request, buffer.data(), toRead, &read)) {
                throw std::runtime_error(HttpError(L"WinHttpReadData"));
            }
            if (read == 0) break;
            sink(buffer.data(), read);
            available -= read;
        }
    }
}

std::string HttpClient::Get(const std::wstring& url) {
    bool secure = false;
    HINTERNET req = OpenRequest(url, secure);
    std::string body;
    try {
        ReadResponse(req, [&](const uint8_t* data, DWORD size) {
            body.append(reinterpret_cast<const char*>(data), size);
        });
    } catch (...) {
        WinHttpCloseHandle(req);
        throw;
    }
    WinHttpCloseHandle(req);
    return body;
}

uint64_t HttpClient::Download(const std::wstring& url, const std::wstring& destPath,
                              const std::function<void(uint64_t)>& onBytes) {
    std::wstring partPath = destPath + L".part";
    HANDLE file = CreateFileW(partPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        throw std::runtime_error(ToUtf8(L"Не удалось создать файл: " + partPath + L" (" +
                                       Win32ErrorText(GetLastError()) + L")"));
    }

    uint64_t total = 0;
    bool secure = false;
    HINTERNET req = nullptr;
    try {
        req = OpenRequest(url, secure);
        ReadResponse(req, [&](const uint8_t* data, DWORD size) {
            DWORD written = 0;
            if (!WriteFile(file, data, size, &written, nullptr) || written != size) {
                throw std::runtime_error(HttpError(L"Запись файла"));
            }
            total += size;
            if (onBytes) onBytes(size);
        });
    } catch (...) {
        if (req) WinHttpCloseHandle(req);
        CloseHandle(file);
        DeleteFileW(partPath.c_str());
        throw;
    }
    if (req) WinHttpCloseHandle(req);
    CloseHandle(file);

    if (!MoveFileExW(partPath.c_str(), destPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD err = GetLastError();
        DeleteFileW(partPath.c_str());
        throw std::runtime_error(ToUtf8(L"Не удалось переименовать файл: " +
                                       Win32ErrorText(err)));
    }
    return total;
}
