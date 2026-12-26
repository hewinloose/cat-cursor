#pragma once
#include <optional>
#include <stop_token>
#include <string>

namespace cat {
struct UpdatePackage {
    std::string version;
    std::string sha256;
};

enum class UpdateCheckResult { available, upToDate, failed, cancelled };

std::optional<UpdatePackage> parseUpdate(const std::string& sums, const std::string& current);
bool hasCurrentUpdate(const std::string& sums, const std::string& current);
std::string currentVersion();
bool verifyUpdate(const std::wstring& path, const std::string& expected);

// Own the staged file until it is installed or discarded.
struct PendingUpdate {
    UpdatePackage package;
    std::wstring path;
    ~PendingUpdate();
    UpdateCheckResult download(std::stop_token stop);
    bool install();
};
void finishUpdate(const wchar_t* previousPid);
} // namespace cat
