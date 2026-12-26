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

// GitHub redirects release assets to its HTTPS storage service. Never accept a downgrade.
bool getAsset(const std::wstring& asset, std::ostream& out, size_t limit, std::stop_token stop) {
    using Http = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Http session(WinHttpOpen(L"CatCursor", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0), WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 5000, 5000, 5000, 8000)) return false;
    Http connection(WinHttpConnect(session.get(), L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
    if (!connection || stop.stop_requested()) return false;
    Http request(WinHttpOpenRequest(connection.get(), L"GET", (releases + asset).c_str(), nullptr,
                                    nullptr, nullptr, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    DWORD status = 0, size = sizeof(status);
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) ||
        !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) || stop.stop_requested() ||
        !WinHttpReceiveResponse(request.get(), nullptr) ||
        !WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &status, &size, nullptr) || status != 200) return false;
    char buffer[32768];
    while (!stop.stop_requested()) {
        DWORD count = 0;
        if (!WinHttpReadData(request.get(), buffer, sizeof(buffer), &count) || count > limit) return false;
        if (!count) return out.good();
        if (!out.write(buffer, count)) return false;
        limit -= count;
    }
    return false;
}

std::wstring executablePath() {
    wchar_t path[MAX_PATH]{};
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    return n && n < MAX_PATH ? path : L"";
}
} // namespace

std::optional<UpdatePackage> parseUpdate(const std::string& sums, const std::string& current) {
    constexpr std::string_view prefix = "CatCursor-v", suffix = "-windows-x64.exe";
    const auto installed = versionNumber(current);
    if (!installed) return {};
    std::istringstream lines(sums);
    std::string line;
    std::optional<UpdatePackage> result;
    while (std::getline(lines, line)) {
        if (line.ends_with('\r')) line.pop_back();
        if (line.size() <= 66 || line[64] != ' ' || (line[65] != ' ' && line[65] != '*')) continue;
        auto name = std::string_view(line).substr(66);
        if (!name.starts_with(prefix) || !name.ends_with(suffix)) continue;
        name.remove_prefix(prefix.size());
        name.remove_suffix(suffix.size());
        auto candidate = versionNumber(name);
        auto hash = line.substr(0, 64);
        if (result || !candidate || *candidate <= *installed ||
            hash.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) return {};
        result = UpdatePackage{std::string(name), hash};
    }
    return result;
}
bool hasCurrentUpdate(const std::string& sums, const std::string& current) {
    constexpr std::string_view prefix = "CatCursor-v", suffix = "-windows-x64.exe";
    const auto installed = versionNumber(current);
    if (!installed) return false;
    std::istringstream lines(sums);
    std::string line;
    bool found = false;
    while (std::getline(lines, line)) {
        if (line.ends_with('\r')) line.pop_back();
        if (line.size() <= 66 || line[64] != ' ' || (line[65] != ' ' && line[65] != '*')) continue;
        auto name = std::string_view(line).substr(66);
        if (!name.starts_with(prefix) || !name.ends_with(suffix)) continue;
        name.remove_prefix(prefix.size());
        name.remove_suffix(suffix.size());
        auto candidate = versionNumber(name);
        const auto hash = line.substr(0, 64);
        if (found || !candidate || *candidate != *installed ||
            hash.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) return false;
        found = true;
    }
    return found;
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

PendingUpdate::~PendingUpdate() {
    if (!path.empty()) DeleteFileW(path.c_str());
}

UpdateCheckResult PendingUpdate::download(std::stop_token stop) {
    std::ostringstream sums;
    if (!getAsset(L"latest/download/SHA256SUMS.txt", sums, 65536, stop))
        return stop.stop_requested() ? UpdateCheckResult::cancelled : UpdateCheckResult::failed;
    auto latest = parseUpdate(sums.str(), CATCURSOR_VERSION);
    if (!latest) return hasCurrentUpdate(sums.str(), CATCURSOR_VERSION) ? UpdateCheckResult::upToDate : UpdateCheckResult::failed;
    if (stop.stop_requested()) return UpdateCheckResult::cancelled;
    package = *latest;
    const std::wstring version(package.version.begin(), package.version.end());
    const auto asset = L"download/v" + version + L"/CatCursor-v" + version + L"-windows-x64.exe";
    const auto exe = executablePath();
    if (exe.empty()) return UpdateCheckResult::failed;
    auto folder = exe.substr(0, exe.find_last_of(L'\\') + 1);
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(folder.c_str(), L"Cat", 0, temp)) return UpdateCheckResult::failed;
    path = temp;
    std::ofstream out(temp, std::ios::binary);
    if (!out || !getAsset(asset, out, 64u << 20, stop))
        return stop.stop_requested() ? UpdateCheckResult::cancelled : UpdateCheckResult::failed;
    out.close();
    if (stop.stop_requested()) return UpdateCheckResult::cancelled;
    return out.good() && verifyUpdate(path, package.sha256) ? UpdateCheckResult::available : UpdateCheckResult::failed;
}

bool PendingUpdate::install() {
    const auto exe = executablePath();
    if (exe.empty() || !verifyUpdate(path, package.sha256)) return false;
    // Windows allows renaming the running image. Keep it until the replacement starts.
    const auto pid = std::to_wstring(GetCurrentProcessId());
    const auto backup = exe + L".previous-" + pid;
    auto command = L"\"" + exe + L"\" --updated " + pid;
    if (!MoveFileW(exe.c_str(), backup.c_str())) return false;
    if (MoveFileW(path.c_str(), exe.c_str())) {
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION child{};
        if (CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child)) {
            CloseHandle(child.hThread);
            CloseHandle(child.hProcess);
            path.clear();
            return true;
        }
        MoveFileW(exe.c_str(), path.c_str());
    }
    MoveFileExW(backup.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING);
    return false;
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
