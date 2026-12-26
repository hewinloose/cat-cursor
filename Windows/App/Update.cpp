#include "Update.h"
#include <CatCursorVersion.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <vector>
#include <array>
#include <charconv>
#include <fstream>
#include <memory>
#include <sstream>
#include <string_view>

namespace cat {
struct AlgorithmHandle { BCRYPT_ALG_HANDLE value; ~AlgorithmHandle() { if (value) BCryptCloseAlgorithmProvider(value, 0); } };
struct HashHandle { BCRYPT_HASH_HANDLE value; ~HashHandle() { if (value) BCryptDestroyHash(value); } };
namespace {
constexpr wchar_t releases[] = L"/hewinloose/cat-cursor/releases/";
using Version = std::array<unsigned short, 3>;

std::optional<Version> versionNumber(std::string_view text) {
    Version v{};
    for (size_t i = 0; i < v.size(); ++i) {
        auto first = text.data(), end = first + text.size();
        auto [p, ec] = std::from_chars(first, end, v[i]);
        if (ec != std::errc{} || (p-first > 1 && *first == '0')) return {};
        if (i == 2) return p == end ? std::optional{v} : std::nullopt;
        if (p == end || *p != '.') return {};
        text.remove_prefix(p-first+1);
    }
    return {};
}

enum class AssetResult { success, connectionFailed, missing, serverRejected, readFailed, saveFailed, cancelled };

AssetResult getAsset(const std::wstring& asset, std::ostream& out, size_t limit, std::stop_token stop) {
    using Http = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Http session(WinHttpOpen(L"CatCursor", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0), WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 5000, 5000, 5000, 8000)) return AssetResult::connectionFailed;
    Http connection(WinHttpConnect(session.get(), L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
    if (!connection) return AssetResult::connectionFailed;
    if (stop.stop_requested()) return AssetResult::cancelled;
    Http request(WinHttpOpenRequest(connection.get(), L"GET", (releases + asset).c_str(), nullptr,
                                    nullptr, nullptr, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    DWORD status = 0, size = sizeof(status);
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) ||
        !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0)) return AssetResult::connectionFailed;
    if (stop.stop_requested()) return AssetResult::cancelled;
    if (!WinHttpReceiveResponse(request.get(), nullptr)) return AssetResult::connectionFailed;
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &status, &size, nullptr)) return AssetResult::readFailed;
    if (status == 404) return AssetResult::missing;
    if (status != 200) return AssetResult::serverRejected;
    char buffer[32768];
    while (!stop.stop_requested()) {
        DWORD count = 0;
        if (!WinHttpReadData(request.get(), buffer, sizeof(buffer), &count) || count > limit) return AssetResult::readFailed;
        if (!count) return out.good() ? AssetResult::success : AssetResult::saveFailed;
        if (!out.write(buffer, count)) return AssetResult::saveFailed;
        limit -= count;
    }
    return AssetResult::cancelled;
}

std::wstring executablePath() {
    wchar_t path[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    return n && n < MAX_PATH ? path : L"";
}
} // namespace

UpdateManifestResult inspectUpdateManifest(const std::string& sums, const std::string& current) {
    constexpr std::string_view prefix = "CatCursor-v", suffix = "-windows-x64.exe";
    const auto installed = versionNumber(current);
    if (!installed) return {};
    std::istringstream lines(sums);
    std::string line;
    std::optional<UpdatePackage> package;
    std::optional<Version> candidateVersion;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == char(13)) line.pop_back();
        if (line.size() <= 66 || line[64] != ' ' || (line[65] != ' ' && line[65] != '*')) continue;
        auto name = std::string_view(line).substr(66);
        if (!name.starts_with(prefix) || !name.ends_with(suffix)) continue;
        name.remove_prefix(prefix.size());
        name.remove_suffix(suffix.size());
        auto candidate = versionNumber(name);
        const auto hash = line.substr(0, 64);
        if (package || !candidate || hash.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) return {};
        candidateVersion = candidate;
        package = UpdatePackage{std::string(name), hash};
    }
    if (!package || !candidateVersion) return {};
    if (*candidateVersion > *installed) return {UpdateCheckResult::available, std::move(package)};
    if (*candidateVersion == *installed) return {UpdateCheckResult::upToDate, std::nullopt};
    return {UpdateCheckResult::localNewer, std::nullopt};
}


bool verifyUpdate(const std::wstring& path, const std::string& expected) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in || expected.size() != 64) return false;
    AlgorithmHandle algorithm{nullptr};
    if (BCryptOpenAlgorithmProvider(&algorithm.value, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    DWORD objectSize = 0, received = 0;
    if (BCryptGetProperty(algorithm.value, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &received, 0) != 0) return false;
    std::vector<UCHAR> object(objectSize);
    HashHandle hash{nullptr};
    if (BCryptCreateHash(algorithm.value, &hash.value, object.data(), objectSize, nullptr, 0, 0) != 0) return false;
    unsigned char buffer[32768], digest[32];
    while (in) {
        in.read(reinterpret_cast<char*>(buffer), sizeof(buffer));
        if (in.gcount() && BCryptHashData(hash.value, buffer, static_cast<ULONG>(in.gcount()), 0) != 0) return false;
    }
    if (!in.eof() || in.bad() || BCryptFinishHash(hash.value, digest, sizeof(digest), 0) != 0) return false;
    constexpr char hex[] = "0123456789abcdef";
    std::string actual;
    for (auto byte : digest) {
        actual += hex[byte >> 4];
        actual += hex[byte & 15];
    }
    for (size_t i = 0; i < actual.size(); ++i) {
        char a = actual[i], b = expected[i];
        if (a >= 'A' && a <= 'F') a += 'a' - 'A';
        if (b >= 'A' && b <= 'F') b += 'a' - 'A';
        if (a != b) return false;
    }
    return true;
}

std::string currentVersion() { return CATCURSOR_VERSION; }

PendingUpdate::PendingUpdate() : executable_(executablePath()) {}
PendingUpdate::PendingUpdate(std::wstring executable, LaunchUpdate launch)
    : executable_(std::move(executable)), launch_(std::move(launch)) {}

PendingUpdate::~PendingUpdate() {
    if (!path.empty()) DeleteFileW(path.c_str());
}

UpdateCheckResult PendingUpdate::download(std::stop_token stop) {
    const FetchAsset fetch = [](const auto& asset, auto& out, size_t limit, auto token) {
        const auto result = getAsset(asset, out, limit, token);
        switch (result) {
        case AssetResult::success: return HttpResponse{200};
        case AssetResult::connectionFailed: return HttpResponse{};
        case AssetResult::missing: return HttpResponse{404};
        case AssetResult::serverRejected: return HttpResponse{500};
        case AssetResult::readFailed: return HttpResponse{200, true};
        case AssetResult::saveFailed: return HttpResponse{200, false, true};
        case AssetResult::cancelled: return HttpResponse{0, true};
        }
        return HttpResponse{};
    };
    return download(stop, CATCURSOR_VERSION, fetch);
}

UpdateCheckResult PendingUpdate::download(std::stop_token stop, const std::string& current, const FetchAsset& fetch) {
    const auto load = [&](const std::wstring& asset, std::ostream& out, size_t limit) {
        if (stop.stop_requested()) return UpdateCheckResult::cancelled;
        const auto response = fetch(asset, out, limit, stop);
        if (stop.stop_requested()) return UpdateCheckResult::cancelled;
        if (!response.status) return UpdateCheckResult::connectionFailed;
        if (response.saveFailed) return UpdateCheckResult::saveFailed;
        if (response.readFailed) return UpdateCheckResult::downloadFailed;
        if (response.status == 404) return UpdateCheckResult::missingManifest;
        if (response.status != 200) return UpdateCheckResult::serverRejected;
        return UpdateCheckResult::available;
    };
    std::ostringstream sums;
    const auto manifestResult = load(L"latest/download/SHA256SUMS.txt", sums, 65536);
    if (manifestResult == UpdateCheckResult::downloadFailed) return UpdateCheckResult::manifestReadFailed;
    if (manifestResult != UpdateCheckResult::available) return manifestResult;
    auto manifest = inspectUpdateManifest(sums.str(), current);
    if (manifest.result != UpdateCheckResult::available) return manifest.result;
    package = *manifest.package;
    const std::wstring version(package.version.begin(), package.version.end());
    const auto asset = L"download/v" + version + L"/CatCursor-v" + version + L"-windows-x64.exe";
    if (executable_.empty()) return UpdateCheckResult::failed;
    const auto folder = executable_.substr(0, executable_.find_last_of(L"\\/") + 1);
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(folder.c_str(), L"Cat", 0, temp)) return UpdateCheckResult::saveFailed;
    path = temp;
    std::ofstream out(temp, std::ios::binary);
    if (!out) return UpdateCheckResult::saveFailed;
    const auto result = load(asset, out, 64u << 20);
    out.close();
    if (result != UpdateCheckResult::available)
        return result == UpdateCheckResult::missingManifest ? UpdateCheckResult::missingPackage : result;
    if (!out.good()) return UpdateCheckResult::saveFailed;
    if (stop.stop_requested()) return UpdateCheckResult::cancelled;
    return verifyUpdate(path, package.sha256) ? UpdateCheckResult::available : UpdateCheckResult::verificationFailed;
}

UpdateInstallResult PendingUpdate::install(bool confirmed, bool manual, bool automaticEnabled) {
    if (!confirmed || (!manual && !automaticEnabled)) return UpdateInstallResult::declined;
    if (path.empty() || !verifyUpdate(path, package.sha256)) return UpdateInstallResult::verificationFailed;
    const auto pid = std::to_wstring(GetCurrentProcessId());
    const auto backup = executable_ + L".previous-" + pid;
    const auto command = L"\"" + executable_ + L"\" --updated " + pid;
    if (!MoveFileW(executable_.c_str(), backup.c_str())) return UpdateInstallResult::failed;
    if (MoveFileW(path.c_str(), executable_.c_str())) {
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION child{};
        const bool started = launch_
            ? launch_(executable_, command)
            : CreateProcessW(executable_.c_str(), const_cast<wchar_t*>(command.c_str()), nullptr, nullptr,
                             FALSE, 0, nullptr, nullptr, &startup, &child) != FALSE;
        if (started) {
            if (!launch_) { CloseHandle(child.hThread); CloseHandle(child.hProcess); }
            path.clear();
            return UpdateInstallResult::installed;
        }
        MoveFileW(executable_.c_str(), path.c_str());
    }
    MoveFileExW(backup.c_str(), executable_.c_str(), MOVEFILE_REPLACE_EXISTING);
    return UpdateInstallResult::failed;
}

void finishUpdate(const wchar_t* previousPid) {
    const auto exe = executablePath();
    const auto pid = wcstoul(previousPid, nullptr, 10);
    if (!pid || exe.empty() || std::to_wstring(pid) != previousPid) return;
    const auto backup = exe + L".previous-" + previousPid;
    if (GetFileAttributesW(backup.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    if (HANDLE previous = OpenProcess(SYNCHRONIZE, FALSE, pid)) {
        const auto result = WaitForSingleObject(previous, 15000);
        CloseHandle(previous);
        if (result != WAIT_OBJECT_0) return;
    }
    DeleteFileW(backup.c_str());
}
} // namespace cat
