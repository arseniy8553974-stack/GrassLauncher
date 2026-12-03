#pragma once

#include <windows.h>
#include <winhttp.h>
#include <string>
#include <functional>
#include <map>
#include <cstdint>

// Small WinHTTP wrapper. One instance per thread (it caches connections).
class HttpClient {
public:
    HttpClient();
    ~HttpClient();

    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    // Returns the response body as a byte string (UTF-8 for JSON endpoints).
    std::string Get(const std::wstring& url);

    // Downloads url into destPath. Data is written to a .part file first.
    // onBytes receives the size of every received chunk.
    uint64_t Download(const std::wstring& url, const std::wstring& destPath,
                      const std::function<void(uint64_t)>& onBytes = {});

private:
    HINTERNET Connect(const std::wstring& host, INTERNET_PORT port, bool secure);
    HINTERNET OpenRequest(const std::wstring& url, bool& secureOut);
    void ReadResponse(HINTERNET request, const std::function<void(const uint8_t*, DWORD)>& sink);

    HINTERNET session_ = nullptr;
    std::map<std::wstring, HINTERNET> connects_;
};
