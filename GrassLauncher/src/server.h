#pragma once

#include <windows.h>
#include <string>

#include "progress.h"

struct ServerConfig {
    std::wstring gameRoot;
    std::wstring versionId;
    std::wstring versionUrl;
    std::wstring name = L"server";
    int port = 25565;
    int maxPlayers = 10;
    int ramMb = 2048;
    std::wstring motd = L"GrassLauncher Server";
    bool onlineMode = false;
};

struct PreparedServer {
    std::wstring serverDir;
    std::wstring javaExe;
    std::wstring versionId;
};

struct ServerProcess {
    PROCESS_INFORMATION pi{};
    HANDLE stdinWrite = nullptr;
    std::wstring logPath;
    bool running = false;
};

// Downloads server.jar for cfg.versionId, writes eula.txt/server.properties and
// resolves a suitable Java runtime.
PreparedServer PrepareServer(const ServerConfig& cfg, IProgress& progress);

// Starts the prepared server with its console redirected to logs/server_console.txt.
ServerProcess StartServer(const PreparedServer& server, const ServerConfig& cfg,
                          IProgress& progress);

// Sends the vanilla "stop" command and waits for a graceful shutdown.
void StopServer(ServerProcess& proc);

bool IsServerRunning(const ServerProcess& proc);

std::wstring GetLocalIPv4();

// Best-effort public address lookup (api.ipify.org).
std::wstring GetPublicIPv4();

// Tries to add a TCP port mapping through the router's UPnP/NAT-PMP service.
bool TryOpenUpnpPort(int port, std::wstring& message);
