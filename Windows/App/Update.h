#pragma once
#include <functional>
#include <iosfwd>
#include <optional>
#include <stop_token>
#include <string>

namespace cat {
struct UpdatePackage {
    std::string version;
    std::string sha256;
};

enum class UpdateCheckResult {
    available, upToDate, localNewer, connectionFailed, missingManifest, missingPackage, manifestReadFailed,
    serverRejected, invalidManifest, downloadFailed, saveFailed, verificationFailed, failed, cancelled
};
enum class UpdateInstallResult { declined, verificationFailed, failed, installed };

struct UpdateManifestResult {
    UpdateCheckResult result = UpdateCheckResult::invalidManifest;
    std::optional<UpdatePackage> package;
};

UpdateManifestResult inspectUpdateManifest(const std::string& sums, const std::string& current);
std::string currentVersion();
bool verifyUpdate(const std::wstring& path, const std::string& expected);

struct HttpResponse {
    unsigned status = 0; // No response received.
    bool readFailed = false;
    bool saveFailed = false;
};
using FetchAsset = std::function<HttpResponse(const std::wstring&, std::ostream&, size_t, std::stop_token)>;
using LaunchUpdate = std::function<bool(const std::wstring&, const std::wstring&)>;

// Own the staged file until it is installed or discarded.
struct PendingUpdate {
    PendingUpdate();
    PendingUpdate(std::wstring executable, LaunchUpdate launch);
    PendingUpdate(const PendingUpdate&) = delete;
    PendingUpdate& operator=(const PendingUpdate&) = delete;
    ~PendingUpdate();
    UpdateCheckResult download(std::stop_token stop);
    UpdateCheckResult download(std::stop_token stop, const std::string& current, const FetchAsset& fetch);
    UpdateInstallResult install(bool confirmed, bool manual, bool automaticEnabled);
    UpdatePackage package;
    std::wstring path;
private:
    std::wstring executable_;
    LaunchUpdate launch_;
};
void finishUpdate(const wchar_t* previousPid);
} // namespace cat
