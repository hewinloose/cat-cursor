// Native settings persistence for Cat Cursor (Windows).
// Stores settings under %LOCALAPPDATA%\CatCursor\settings.ini.
// On first run (no INI), safely imports the known fields from the legacy
// C# XmlSerializer file %LOCALAPPDATA%\CatCursor\settings.xml using plain
// bounded text scanning (no XML parser, no DTD/entity resolution).
#include "Settings.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <shlobj.h>
#include "YarnShortcut.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>

namespace cat {
const YarnShortcut defaultYarnShortcut{MOD_ALT, 'M'};

std::wstring YarnShortcut::label() const {
    for (auto choice : yarnModifiers) {
        if (choice.flags == modifiers) return std::wstring(choice.label) + L"+" + wchar_t(key);
    }
    return {};
}

namespace {

constexpr int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
int clampCoat(int v) { return clampInt(v, 0, coatCount - 1); }
int clampSize(int v) { return clampInt(v, 60, 160); }
int clampDot(int v) { return clampInt(v, 0, 2); }
int clampVolume(int v) { return clampInt(v, 0, 100); }

std::wstring joinPath(const std::wstring& dir, const wchar_t* name) {
    if (dir.empty()) return name;
    wchar_t back = dir.back();
    if (back == L'\\' || back == L'/') return dir + name;
    return dir + L"\\" + name;
}

std::wstring localAppData() {
    // Prefer the environment variable so the location follows %LOCALAPPDATA%.
    DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (needed > 1) {
        std::wstring value(needed, L'\0');
        DWORD got = GetEnvironmentVariableW(L"LOCALAPPDATA", value.data(), needed);
        if (got > 0 && got < needed) {
            value.resize(got);
            while (!value.empty() && (value.back() == L'\\' || value.back() == L'/')) value.pop_back();
            if (!value.empty()) return value;
        }
    }
    wchar_t buffer[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, nullptr, 0, buffer)) && buffer[0])
        return buffer;
    return L".";
}

std::wstring folderPath() { return joinPath(localAppData(), L"CatCursor"); }

bool fileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool readSmallFile(const std::wstring& path, std::string& out, size_t maxBytes) {
    out.clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > static_cast<LONGLONG>(maxBytes)) {
        CloseHandle(file);
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    size_t got = 0;
    bool ok = true;
    while (got < out.size()) {
        DWORD chunk = 0;
        DWORD want = static_cast<DWORD>(std::min<size_t>(out.size() - got, 1u << 16));
        if (!ReadFile(file, out.data() + got, want, &chunk, nullptr) || chunk == 0) {
            ok = false;
            break;
        }
        got += chunk;
    }
    CloseHandle(file);
    out.resize(got);
    return ok;
}

bool ensureDirectory(const std::wstring& dir) {
    if (dir.empty()) return false;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    size_t start = 0;
    if (dir.size() >= 2 && dir[1] == L':') start = 2;
    for (size_t i = start + 1; i <= dir.size(); ++i) {
        if (i == dir.size() || dir[i] == L'\\' || dir[i] == L'/') {
            std::wstring part = dir.substr(0, i);
            if (part.empty() || (part.size() == 2 && part[1] == L':')) continue;
            if (!CreateDirectoryW(part.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
        }
    }
    attr = GetFileAttributesW(dir.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool writeFileAtomic(const std::wstring& path, std::string_view bytes) {
    size_t sep = path.find_last_of(L"\\/");
    if (sep == std::wstring::npos) return false;
    if (!ensureDirectory(path.substr(0, sep))) return false;
    std::wstring temp = path + L".new";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    size_t sent = 0;
    bool ok = true;
    while (sent < bytes.size()) {
        DWORD chunk = 0;
        DWORD want = static_cast<DWORD>(std::min<size_t>(bytes.size() - sent, 1u << 16));
        if (!WriteFile(file, bytes.data() + sent, want, &chunk, nullptr) || chunk == 0) {
            ok = false;
            break;
        }
        sent += chunk;
    }
    if (ok) ok = FlushFileBuffers(file) != 0;
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(temp.c_str());
        return false;
    }
    if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    // Some filesystems refuse MOVEFILE_REPLACE_EXISTING; fall back to delete + move.
    if (DeleteFileW(path.c_str()) &&
        MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(temp.c_str());
    return false;
}

std::string_view trimView(std::string_view s) {
    while (!s.empty()) {
        char c = s.front();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') s.remove_prefix(1);
        else break;
    }
    while (!s.empty()) {
        char c = s.back();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') s.remove_suffix(1);
        else break;
    }
    return s;
}

void stripUtf8Bom(std::string_view& s) {
    if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF)
        s.remove_prefix(3);
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

bool parseIntStrict(std::string_view s, int& out) {
    s = trimView(s);
    if (s.empty() || s.size() > 10) return false;
    bool negative = false;
    size_t i = 0;
    if (s[0] == '+' || s[0] == '-') {
        negative = s[0] == '-';
        i = 1;
    }
    if (i >= s.size()) return false;
    long long value = 0;
    for (; i < s.size(); ++i) {
        char c = s[i];
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
        if (value > 1000000) return false;
    }
    out = static_cast<int>(negative ? -value : value);
    return true;
}

bool parseBoolStrict(std::string_view s, bool& out) {
    s = trimView(s);
    if (equalsIgnoreCase(s, "true") || s == "1") { out = true; return true; }
    if (equalsIgnoreCase(s, "false") || s == "0") { out = false; return true; }
    return false;
}

void parseIni(std::string_view text, Settings& settings) {
    stripUtf8Bom(text);
    std::optional<int> yarnX, yarnY;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = trimView(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line.front() == ';' || line.front() == '#' || line.front() == '[') continue;
        size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string_view key = trimView(line.substr(0, eq));
        std::string_view value = trimView(line.substr(eq + 1));
        int number = 0;
        bool flag = false;
        if (equalsIgnoreCase(key, "coat")) {
            if (parseIntStrict(value, number)) settings.coat = clampCoat(number);
        } else if (equalsIgnoreCase(key, "size")) {
            if (parseIntStrict(value, number)) settings.size = clampSize(number);
        } else if (equalsIgnoreCase(key, "dot")) {
            if (parseIntStrict(value, number)) settings.dot = clampDot(number);
        } else if (equalsIgnoreCase(key, "volume")) {
            if (parseIntStrict(value, number)) settings.volume = clampVolume(number);
        } else if (equalsIgnoreCase(key, "companion")) {
            if (parseBoolStrict(value, flag)) settings.companion = flag;
        } else if (equalsIgnoreCase(key, "audio")) {
            if (parseBoolStrict(value, flag)) settings.audio = flag;
        } else if (equalsIgnoreCase(key, "shake")) {
            if (parseBoolStrict(value, flag)) settings.shake = flag;
        } else if (equalsIgnoreCase(key, "wheel")) {
            if (parseBoolStrict(value, flag)) settings.wheel = flag;
        } else if (equalsIgnoreCase(key, "reactToVolume")) {
            if (parseBoolStrict(value, flag)) settings.reactToVolume = flag;
        } else if (equalsIgnoreCase(key, "rest")) {
            if (parseBoolStrict(value, flag)) settings.rest = flag;
        } else if (equalsIgnoreCase(key, "autoUpdate")) {
            if (parseBoolStrict(value, flag)) settings.autoUpdate = flag;
        } else if (equalsIgnoreCase(key, "yarnX")) {
            if (parseIntStrict(value, number)) yarnX = number;
        } else if (equalsIgnoreCase(key, "yarnY")) {
            if (parseIntStrict(value, number)) yarnY = number;
        } else if (equalsIgnoreCase(key, "yarnHotkey") && !value.empty()) {
            const char letter = value.back();
            if (yarnKeys.find(letter) == std::string_view::npos) continue;
            for (auto choice : yarnModifiers) {
                const YarnShortcut candidate{choice.flags, letter};
                const auto label = candidate.label();
                if (std::equal(value.begin(), value.end(), label.begin(), label.end())) {
                    settings.yarnShortcut = candidate;
                    break;
                }
            }
        }
    }
    if (yarnX && yarnY) settings.yarnSpot = Point{double(*yarnX), double(*yarnY)};
}

std::string serialize(const Settings& settings) {
    auto boolText = [](bool value) { return value ? "true" : "false"; };
    std::string out;
    out.reserve(220);
    out += "; Cat Cursor settings\n";
    out += "coat=" + std::to_string(clampCoat(settings.coat)) + "\n";
    out += "size=" + std::to_string(clampSize(settings.size)) + "\n";
    out += "dot=" + std::to_string(clampDot(settings.dot)) + "\n";
    out += "volume=" + std::to_string(clampVolume(settings.volume)) + "\n";
    out += "companion=" + std::string(boolText(settings.companion)) + "\n";
    out += "audio=" + std::string(boolText(settings.audio)) + "\n";
    out += "shake=" + std::string(boolText(settings.shake)) + "\n";
    out += "wheel=" + std::string(boolText(settings.wheel)) + "\n";
    out += "reactToVolume=" + std::string(boolText(settings.reactToVolume)) + "\n";
    out += "rest=" + std::string(boolText(settings.rest)) + "\n";
    out += "autoUpdate=" + std::string(boolText(settings.autoUpdate)) + "\n";
    const auto shortcut = settings.yarnShortcut.label();
    out += "yarnHotkey=" + std::string(shortcut.begin(), shortcut.end()) + "\n";
    if (settings.yarnSpot) {
        out += "yarnX=" + std::to_string(std::lround(settings.yarnSpot->x)) + "\n";
        out += "yarnY=" + std::to_string(std::lround(settings.yarnSpot->y)) + "\n";
    }
    return out;
}

// Finds the text content of the first plain <Tag>...</Tag> element.
// Any markup inside the value is rejected; nothing is expanded or resolved.
bool extractTagValue(std::string_view xml, std::string_view tag, std::string_view& value) {
    std::string open;
    open.reserve(tag.size() + 2);
    open += '<';
    open.append(tag);
    open += '>';
    std::string close;
    close.reserve(tag.size() + 3);
    close += "</";
    close.append(tag);
    close += '>';
    size_t start = xml.find(open);
    if (start == std::string_view::npos) return false;
    start += open.size();
    size_t end = xml.find(close, start);
    if (end == std::string_view::npos || end < start) return false;
    value = trimView(xml.substr(start, end - start));
    if (value.find('<') != std::string_view::npos || value.find('&') != std::string_view::npos) return false;
    return true;
}

// Imports the known Preferences fields from the legacy C# XmlSerializer file.
// Returns true when at least one known field was read.
bool parseLegacyXml(std::string_view xml, Settings& settings) {
    stripUtf8Bom(xml);
    int found = 0;
    std::string_view value;
    int number = 0;
    bool flag = false;
    if (extractTagValue(xml, "Coat", value) && parseIntStrict(value, number)) { settings.coat = clampCoat(number); ++found; }
    if (extractTagValue(xml, "Size", value) && parseIntStrict(value, number)) { settings.size = clampSize(number); ++found; }
    if (extractTagValue(xml, "Dot", value) && parseIntStrict(value, number)) { settings.dot = clampDot(number); ++found; }
    if (extractTagValue(xml, "Volume", value) && parseIntStrict(value, number)) { settings.volume = clampVolume(number); ++found; }
    if (extractTagValue(xml, "Companion", value) && parseBoolStrict(value, flag)) { settings.companion = flag; ++found; }
    if (extractTagValue(xml, "Audio", value) && parseBoolStrict(value, flag)) { settings.audio = flag; ++found; }
    if (extractTagValue(xml, "Shake", value) && parseBoolStrict(value, flag)) { settings.shake = flag; ++found; }
    if (extractTagValue(xml, "Wheel", value) && parseBoolStrict(value, flag)) { settings.wheel = flag; ++found; }
    if (extractTagValue(xml, "ReactToVolume", value) && parseBoolStrict(value, flag)) { settings.reactToVolume = flag; ++found; }
    if (extractTagValue(xml, "Rest", value) && parseBoolStrict(value, flag)) { settings.rest = flag; ++found; }
    return found > 0;
}

} // namespace

Settings Settings::load() {
    Settings settings;
    const std::wstring dir = folderPath();
    const std::wstring iniPath = joinPath(dir, L"settings.ini");
    std::string text;

    if (fileExists(iniPath)) {
        if (readSmallFile(iniPath, text, 64 * 1024)) parseIni(text, settings);
        settings.launchAtStartup = settings.launchAtStartupEnabled();
        return settings;
    }

    // First run: fall back to the legacy C# settings.xml and migrate it once.
    const std::wstring legacyPath = joinPath(dir, L"settings.xml");
    if (fileExists(legacyPath) && readSmallFile(legacyPath, text, 256 * 1024)) {
        if (parseLegacyXml(text, settings)) writeFileAtomic(iniPath, serialize(settings));
    }
    settings.launchAtStartup = settings.launchAtStartupEnabled();
    return settings;
}

bool Settings::launchAtStartupEnabled() const {
    constexpr wchar_t keyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr wchar_t valueName[] = L"CatCursor";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, keyPath, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0, bytes = 0;
    LONG queried = RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &bytes);
    if (queried != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t)) {
        RegCloseKey(key);
        return false;
    }
    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    queried = RegQueryValueExW(key, valueName, nullptr, &type, reinterpret_cast<BYTE*>(buffer.data()), &bytes);
    RegCloseKey(key);
    if (queried != ERROR_SUCCESS) return false;

    std::wstring command(buffer.data());
    if (type == REG_EXPAND_SZ) {
        const DWORD required = ExpandEnvironmentStringsW(command.c_str(), nullptr, 0);
        if (!required) return false;
        std::wstring expanded(required, L'\0');
        if (ExpandEnvironmentStringsW(command.c_str(), expanded.data(), required) != required) return false;
        command = std::move(expanded);
    }
    if (command.empty()) return false;
    std::wstring executable;
    if (command.front() == L'"') {
        const auto end = command.find(L'"', 1);
        if (end == std::wstring::npos || end == 1) return false;
        executable = command.substr(1, end - 1);
    } else {
        const auto end = command.find_first_of(L" \t");
        executable = command.substr(0, end);
    }
    const DWORD attributes = GetFileAttributesW(executable.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool Settings::applyLaunchAtStartup(bool enabled) const {
    constexpr wchar_t keyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr wchar_t valueName[] = L"CatCursor";
    HKEY key = nullptr;
    if (!enabled) {
        const LONG opened = RegOpenKeyExW(HKEY_CURRENT_USER, keyPath, 0, KEY_SET_VALUE, &key);
        if (opened == ERROR_FILE_NOT_FOUND) return true;
        if (opened != ERROR_SUCCESS) return false;
        const LONG removed = RegDeleteValueW(key, valueName);
        RegCloseKey(key);
        return removed == ERROR_SUCCESS || removed == ERROR_FILE_NOT_FOUND;
    }
    const LONG created = RegCreateKeyExW(HKEY_CURRENT_USER, keyPath, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (created != ERROR_SUCCESS) return false;
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) {
        RegCloseKey(key);
        return false;
    }
    std::wstring command;
    command.reserve(length + 2);
    command.push_back(L'\"');
    command.append(path, length);
    command.push_back(L'\"');
    const auto bytes = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
    const LONG written = RegSetValueExW(key, valueName, 0, REG_SZ,
                                        reinterpret_cast<const BYTE*>(command.c_str()), bytes);
    RegCloseKey(key);
    return written == ERROR_SUCCESS;
}

void Settings::save() const {
    const std::wstring path = joinPath(folderPath(), L"settings.ini");
    writeFileAtomic(path, serialize(*this));
}

} // namespace cat