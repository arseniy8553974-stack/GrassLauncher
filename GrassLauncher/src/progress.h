#pragma once

#include <string>

// Abstraction used by the launcher core to report progress to the UI.
class IProgress {
public:
    virtual ~IProgress() = default;
    virtual void Log(const std::wstring& line) = 0;
    virtual void Status(const std::wstring& text) = 0;
    virtual void Percent(int percent) = 0;
};
