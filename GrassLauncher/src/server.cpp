#include "server.h"

#include "http.h"
#include "java.h"
#include "launcher.h"
#include "util.h"

#include "nlohmann/json.hpp"

#include <windows.h>
#include <iphlpapi.h>
#include <natupnp.h>
#include <oleauto.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

using nlohmann::json;

namespace {

const GUID kClsidUpnpNat = {0xAE1E00AA,
                            0x3FD5,
                            0x403C,
                            {0x8A, 0x27, 0x2B, 0xBD, 0xC3, 0x0C, 0xD0, 0xE1}};
const GUID kIidUpnpNat = {0xB171C812,
                          0xCC76,
                          0x485A,
                          {0x94, 0xD8, 0xB6, 0xB3, 0xA2, 0x79, 0x4E, 0x99}};

std::wstring SafeServerName(const std::wstring& name) {
    std::wstring result;
    for (wchar_t c : Trim(name)) {
        if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
            (c >= L'0' && c <= L'9') || c == L'-' || c == L'_')
            result.push_back(c);
        else if (c == L' ')
            result.push_back(L'-');
    }
    if (result.empty()) result = L"server";
    if (result.size() > 40) result.resize(40);
    return result;
}

json LoadVersionDoc(const ServerConfig& cfg, HttpClient& http, IProgress& progress) {
    std::wstring versionDir = JoinPath(cfg.gameRoot, L"versions\\" + cfg.versionId);
    std::wstring jsonPath = JoinPath(versionDir, cfg.versionId + L".json");
    std::vector<uint8_t> local;
    if (ReadFileBytes(jsonPath, local) && !local.empty()) {
        try {
            json doc = json::parse(std::string(local.begin(), local.end()));
            if (doc.contains("downloads")) return doc;
        } catch (...) {
        }
    }

    std::wstring url = cfg.versionUrl;
    if (url.empty()) {
        auto versions = FetchVersionManifest(cfg.gameRoot, progress);
        for (const auto& entry : versions) {
            if (entry.id == cfg.versionId) {
                url = entry.url;
                break;
            }
        }
    }
    if (url.empty())
        throw std::runtime_error(ToUtf8(L"Версия не найдена в манифесте: " + cfg.versionId));

    progress.Status(L"Загрузка описания версии " + cfg.versionId + L"...");
    std::string body = http.Get(url);
    json doc;
    try {
        doc = json::parse(body);
    } catch (const std::exception& e) {
        throw std::runtime_error(ToUtf8(L"Ошибка разбора описания версии: " + ToWide(e.what())));
    }
    EnsureDir(versionDir);
    WriteFileBytes(jsonPath, body.data(), body.size());
    return doc;
}

void WriteTextFile(const std::wstring& path, const std::string& text) {
    if (!WriteFileBytes(path, text.data(), text.size()))
        throw std::runtime_error(ToUtf8(L"Не удалось записать файл: " + path));
}

// Java .properties files are read as ISO-8859-1, so non-ASCII characters are
// written as \uXXXX escapes to keep Russian MOTD text intact.
std::string PropertyValue(const std::wstring& value) {
    std::string out;
    out.reserve(value.size());
    for (wchar_t c : value) {
        if (c == L'\\') {
            out += "\\\\";
        } else if (c >= 0x20 && c <= 0x7E) {
            out.push_back((char)c);
        } else {
            wchar_t buf[8];
            swprintf_s(buf, L"\\u%04X", (unsigned)c);
            out += ToUtf8(buf);
        }
    }
    return out;
}

void WriteServerProperties(const ServerConfig& cfg, const std::wstring& serverDir) {
    std::wstring motd = cfg.motd;
    for (wchar_t& c : motd)
        if (c == L'\r' || c == L'\n') c = L' ';

    std::string text;
    auto line = [&](const std::string& key, const std::string& value) {
        text += key + "=" + value + "\r\n";
    };
    line("server-ip", "");
    line("server-port", std::to_string(std::clamp(cfg.port, 1, 65535)));
    line("max-players", std::to_string(std::clamp(cfg.maxPlayers, 1, 100)));
    line("motd", PropertyValue(motd));
    line("online-mode", cfg.onlineMode ? "true" : "false");
    line("enforce-secure-profile", "false");
    line("level-name", "world");
    line("level-seed", "");
    line("level-type", "default");
    line("gamemode", "survival");
    line("force-gamemode", "false");
    line("difficulty", "normal");
    line("hardcore", "false");
    line("pvp", "true");
    line("allow-flight", "false");
    line("allow-nether", "true");
    line("spawn-monsters", "true");
    line("generate-structures", "true");
    line("spawn-protection", "0");
    line("view-distance", "10");
    line("simulation-distance", "10");
    line("max-world-size", "29999984");
    line("network-compression-threshold", "256");
    line("enable-status", "true");
    line("hide-online-players", "false");
    line("enable-query", "false");
    line("enable-rcon", "false");
    line("white-list", "false");
    line("enforce-whitelist", "false");
    line("op-permission-level", "4");
    line("function-permission-level", "2");
    line("prevent-proxy-connections", "false");
    line("require-resource-pack", "false");
    line("resource-pack", "");
    WriteTextFile(JoinPath(serverDir, L"server.properties"), text);
    WriteTextFile(JoinPath(serverDir, L"eula.txt"),
                  "# Generated by GrassLauncher\r\neula=true\r\n");
}

}  // namespace

PreparedServer PrepareServer(const ServerConfig& cfg, IProgress& progress) {
    progress.Percent(0);
    progress.Status(L"Подготовка сервера...");

    std::wstring serversRoot = JoinPath(cfg.gameRoot, L"servers");
    std::wstring serverDir = JoinPath(serversRoot, SafeServerName(cfg.name));
    if (!EnsureDir(serverDir))
        throw std::runtime_error(ToUtf8(L"Не удалось создать папку сервера: " + serverDir));

    HttpClient http;
    json version = LoadVersionDoc(cfg, http, progress);
    progress.Percent(8);

    if (!version.contains("downloads") || !version["downloads"].is_object() ||
        !version["downloads"].contains("server") || !version["downloads"]["server"].is_object())
        throw std::runtime_error(ToUtf8(L"Для версии " + cfg.versionId +
                                       L" Mojang не публикует серверный файл"));

    const json& serverInfo = version["downloads"]["server"];
    std::wstring serverUrl = ToWide(serverInfo.value("url", std::string()));
    uint64_t serverSize = serverInfo.value("size", (uint64_t)0);
    if (serverUrl.empty())
        throw std::runtime_error("В описании версии нет ссылки на server.jar");

    std::wstring jarPath = JoinPath(serverDir, L"server.jar");
    bool needDownload = !FileExists(jarPath) ||
                        (serverSize > 0 && FileSize(jarPath) != serverSize);
    if (needDownload) {
        progress.Status(L"Скачивание server.jar...");
        uint64_t downloaded = 0;
        http.Download(serverUrl, jarPath, [&](uint64_t delta) {
            downloaded += delta;
            if (serverSize > 0) {
                int pct = 8 + (int)((int64_t)45 * (int64_t)std::min(downloaded, serverSize) /
                                    (int64_t)serverSize);
                progress.Percent(std::min(53, pct));
            }
        });
        if (serverSize > 0 && FileSize(jarPath) != serverSize)
            throw std::runtime_error("Размер server.jar не совпадает с ожидаемым");
        progress.Log(L"server.jar загружен (" + FormatBytes(FileSize(jarPath)) + L")");
    } else {
        progress.Log(L"server.jar уже загружен");
    }
    progress.Percent(55);

    int requiredMajor = 8;
    if (version.contains("javaVersion") && version["javaVersion"].is_object())
        requiredMajor = version["javaVersion"].value("majorVersion", 8);
    if (requiredMajor <= 0) requiredMajor = 8;
    std::wstring javaExe = EnsureJava(cfg.gameRoot, requiredMajor, progress, 55, 94);
    if (javaExe.empty()) throw std::runtime_error("Не удалось найти или скачать Java");

    progress.Status(L"Запись настроек сервера...");
    WriteServerProperties(cfg, serverDir);
    progress.Percent(100);
    progress.Status(L"Сервер готов к запуску");
    progress.Log(L"Папка сервера: " + serverDir);

    PreparedServer result;
    result.serverDir = serverDir;
    result.javaExe = javaExe;
    result.versionId = cfg.versionId;
    return result;
}

ServerProcess StartServer(const PreparedServer& server, const ServerConfig& cfg,
                          IProgress& progress) {
    progress.Percent(0);
    progress.Status(L"Запуск сервера...");

    std::wstring logsDir = JoinPath(server.serverDir, L"logs");
    EnsureDir(logsDir);
    std::wstring logPath = JoinPath(logsDir, L"server_console.txt");

    int ram = std::clamp(cfg.ramMb, 512, 65536);
    std::wstring command = QuoteArg(server.javaExe);
    command += L" -Xms" + std::to_wstring(std::min(ram, 1024)) + L"M";
    command += L" -Xmx" + std::to_wstring(ram) + L"M";
    command += L" -Dfile.encoding=UTF-8";
    command += L" -jar " + QuoteArg(JoinPath(server.serverDir, L"server.jar")) + L" nogui";

    std::string commandUtf8 = ToUtf8(command);
    WriteFileBytes(JoinPath(logsDir, L"server_command.txt"), commandUtf8.data(),
                   commandUtf8.size());

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0))
        throw std::runtime_error(ToUtf8(L"CreatePipe: " + Win32ErrorText(GetLastError())));
    SetHandleInformation(writePipe, HANDLE_FLAG_INHERIT, 0);

    HANDLE logFile = CreateFileW(logPath.c_str(), GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (logFile == INVALID_HANDLE_VALUE) {
        CloseHandle(readPipe);
        CloseHandle(writePipe);
        throw std::runtime_error(ToUtf8(L"Не удалось открыть лог сервера: " +
                                       Win32ErrorText(GetLastError())));
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = readPipe;
    si.hStdOutput = logFile;
    si.hStdError = logFile;

    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmdBuf(command.begin(), command.end());
    cmdBuf.push_back(L'\0');
    BOOL created = CreateProcessW(server.javaExe.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW, nullptr, server.serverDir.c_str(), &si, &pi);
    DWORD createError = created ? 0 : GetLastError();
    CloseHandle(readPipe);
    CloseHandle(logFile);
    if (!created) {
        CloseHandle(writePipe);
        throw std::runtime_error(
            ToUtf8(L"Не удалось запустить сервер: " + Win32ErrorText(createError)));
    }

    ServerProcess proc;
    proc.pi = pi;
    proc.stdinWrite = writePipe;
    proc.logPath = logPath;
    proc.running = true;

    progress.Log(L"Сервер запущен (PID " + std::to_wstring(pi.dwProcessId) + L")");
    progress.Status(L"Сервер запущен");
    progress.Percent(100);
    return proc;
}

void StopServer(ServerProcess& proc) {
    if (!proc.running) return;
    if (proc.stdinWrite) {
        const char stop[] = "stop\r\n";
        DWORD written = 0;
        WriteFile(proc.stdinWrite, stop, (DWORD)strlen(stop), &written, nullptr);
        FlushFileBuffers(proc.stdinWrite);
    }
    if (proc.pi.hProcess) {
        if (WaitForSingleObject(proc.pi.hProcess, 20000) == WAIT_TIMEOUT)
            TerminateProcess(proc.pi.hProcess, 0);
    }
    if (proc.stdinWrite) CloseHandle(proc.stdinWrite);
    if (proc.pi.hThread) CloseHandle(proc.pi.hThread);
    if (proc.pi.hProcess) CloseHandle(proc.pi.hProcess);
    proc = ServerProcess{};
}

bool IsServerRunning(const ServerProcess& proc) {
    if (!proc.running || !proc.pi.hProcess) return false;
    return WaitForSingleObject(proc.pi.hProcess, 0) == WAIT_TIMEOUT;
}

std::wstring GetLocalIPv4() {
    ULONG size = 0;
    if (GetAdaptersInfo(nullptr, &size) != ERROR_BUFFER_OVERFLOW || size == 0) return {};
    std::vector<BYTE> buffer(size);
    auto* info = reinterpret_cast<IP_ADAPTER_INFO*>(buffer.data());
    if (GetAdaptersInfo(info, &size) != NO_ERROR) return {};

    for (auto* adapter = info; adapter; adapter = adapter->Next) {
        if (adapter->Type == MIB_IF_TYPE_LOOPBACK) continue;
        for (auto* addr = &adapter->IpAddressList; addr; addr = addr->Next) {
            std::string ip = addr->IpAddress.String;
            if (ip.empty() || ip == "0.0.0.0") continue;
            if (ip.rfind("169.254.", 0) == 0) continue;
            return ToWide(ip);
        }
    }
    return {};
}

std::wstring GetPublicIPv4() {
    try {
        HttpClient http;
        std::string body = http.Get(L"https://api.ipify.org");
        std::wstring text = Trim(ToWide(body));
        if (text.empty() || text.size() > 15) return {};
        int dots = 0;
        for (wchar_t c : text) {
            if (c == L'.')
                ++dots;
            else if (c < L'0' || c > L'9')
                return {};
        }
        return dots == 3 ? text : std::wstring();
    } catch (...) {
        return {};
    }
}

bool TryOpenUpnpPort(int port, std::wstring& message) {
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool uninit = SUCCEEDED(init);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) {
        message = L"COM/UPnP недоступен";
        return false;
    }

    IUPnPNAT* nat = nullptr;
    HRESULT hr = CoCreateInstance(kClsidUpnpNat, nullptr, CLSCTX_INPROC_SERVER, kIidUpnpNat,
                                  reinterpret_cast<void**>(&nat));
    if (FAILED(hr) || !nat) {
        if (uninit) CoUninitialize();
        message = L"Служба UPnP не найдена. Включите UPnP в роутере или пробросьте порт вручную.";
        return false;
    }

    IStaticPortMappingCollection* mappings = nullptr;
    hr = nat->get_StaticPortMappingCollection(&mappings);
    if (FAILED(hr) || !mappings) {
        nat->Release();
        if (uninit) CoUninitialize();
        message = L"Роутер не предоставляет UPnP-сопоставления портов.";
        return false;
    }

    BSTR protocol = SysAllocString(L"TCP");
    IStaticPortMapping* existing = nullptr;
    if (protocol &&
        SUCCEEDED(mappings->get_Item(port, protocol, &existing)) && existing) {
        existing->Release();
        SysFreeString(protocol);
        mappings->Release();
        nat->Release();
        if (uninit) CoUninitialize();
        message = L"Порт уже открыт через UPnP.";
        return true;
    }

    std::wstring localIp = GetLocalIPv4();
    if (localIp.empty()) {
        if (protocol) SysFreeString(protocol);
        mappings->Release();
        nat->Release();
        if (uninit) CoUninitialize();
        message = L"Не удалось определить локальный IPv4-адрес.";
        return false;
    }

    BSTR client = SysAllocString(localIp.c_str());
    BSTR description = SysAllocString(L"GrassLauncher Minecraft server");
    IStaticPortMapping* mapping = nullptr;
    hr = mappings->Add(port, protocol, port, client, VARIANT_TRUE, description, &mapping);
    if (protocol) SysFreeString(protocol);
    if (client) SysFreeString(client);
    if (description) SysFreeString(description);
    if (mapping) mapping->Release();
    mappings->Release();
    nat->Release();
    if (uninit) CoUninitialize();

    if (SUCCEEDED(hr)) {
        message = L"Порт " + std::to_wstring(port) + L" открыт через UPnP.";
        return true;
    }
    message = L"Не удалось открыть порт через UPnP. Пробросьте порт вручную или используйте Radmin VPN.";
    return false;
}
