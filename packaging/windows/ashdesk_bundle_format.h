#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ashdesk::bundle {

inline constexpr char kTrailerMagic[8] = {'A', 'S', 'H', 'B', 'N', 'D', '0', '1'};
inline constexpr uint32_t kTrailerVersion = 1;
inline constexpr uint64_t kMaxConfigFileBytes = 65536;

#pragma pack(push, 1)
struct Trailer {
    char magic[8];
    uint64_t payloadOffset;
    uint64_t payloadSize;
    uint8_t sha256[32];
    uint32_t version;
    uint32_t flags;
};
#pragma pack(pop)
static_assert(sizeof(Trailer) == 64, "Trailer must be 64 bytes");

inline std::wstring trimWide(std::wstring s) {
    auto isSpace = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'; };
    while (!s.empty() && isSpace(s.front())) s.erase(s.begin());
    while (!s.empty() && isSpace(s.back())) s.pop_back();
    return s;
}

inline std::string wideToUtf8(const std::wstring &w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

inline std::wstring utf8ToWide(const std::string &s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        needed = MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (needed <= 0) return {};
        std::wstring out(static_cast<size_t>(needed), L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
        return out;
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

inline std::wstring quoteWindowsArg(const std::wstring &arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos) {
        return arg;
    }
    std::wstring out(1, L'"');
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        if (c == L'"') {
            out.append(slashes * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(slashes, L'\\');
            out.push_back(c);
        }
        slashes = 0;
    }
    out.append(slashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

inline bool validateRelativePath(const std::wstring &rel, std::wstring *normalizedOut = nullptr) {
    if (rel.empty()) return false;
    if (rel.front() == L'\\' || rel.front() == L'/') return false;
    if (rel.size() >= 2 && rel[1] == L':') return false;

    std::wstring norm;
    norm.reserve(rel.size());
    size_t i = 0;
    while (i < rel.size()) {
        size_t next = rel.find_first_of(L"\\/", i);
        std::wstring seg = (next == std::wstring::npos) ? rel.substr(i) : rel.substr(i, next - i);
        if (seg.empty()) {
            if (next == std::wstring::npos) break;
            return false;
        }
        if (seg == L"." || seg == L"..") return false;
        for (wchar_t c : seg) {
            if (c < 0x20 || c == L':' || c == L'*' || c == L'?' || c == L'"' || c == L'<' || c == L'>' || c == L'|') {
                return false;
            }
        }
        if (!norm.empty()) norm.push_back(L'\\');
        norm += seg;
        if (next == std::wstring::npos) break;
        i = next + 1;
    }
    if (norm.empty()) return false;
    if (normalizedOut) *normalizedOut = norm;
    return true;
}

inline bool computeFileSliceSha256(HANDLE file, uint64_t offset, uint64_t size, uint8_t outHash[32]) {
    LARGE_INTEGER li{};
    li.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(file, li, nullptr, FILE_BEGIN)) return false;

    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;

    DWORD objLen = 0;
    DWORD cbData = 0;
    bool ok = false;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0) == 0) {
        std::vector<uint8_t> hashObj(objLen);
        BCRYPT_HASH_HANDLE hash = nullptr;
        if (BCryptCreateHash(alg, &hash, hashObj.data(), objLen, nullptr, 0, 0) == 0) {
            std::vector<uint8_t> buf(65536);
            uint64_t remaining = size;
            ok = true;
            while (remaining > 0) {
                DWORD want = static_cast<DWORD>(std::min<uint64_t>(remaining, buf.size()));
                DWORD got = 0;
                if (!ReadFile(file, buf.data(), want, &got, nullptr) || got == 0) {
                    ok = false;
                    break;
                }
                if (BCryptHashData(hash, buf.data(), got, 0) != 0) {
                    ok = false;
                    break;
                }
                remaining -= got;
            }
            if (ok && BCryptFinishHash(hash, outHash, 32, 0) != 0) {
                ok = false;
            }
            BCryptDestroyHash(hash);
        }
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

inline std::wstring toHexLower(const uint8_t *data, size_t len) {
    static constexpr wchar_t kHex[] = L"0123456789abcdef";
    std::wstring out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0xF]);
        out.push_back(kHex[data[i] & 0xF]);
    }
    return out;
}

inline bool readTrailerFromFile(HANDLE file, Trailer &outTrailer, uint64_t &outFileSize) {
    LARGE_INTEGER fsize{};
    if (!GetFileSizeEx(file, &fsize) || fsize.QuadPart < static_cast<LONGLONG>(sizeof(Trailer))) {
        return false;
    }
    outFileSize = static_cast<uint64_t>(fsize.QuadPart);
    LARGE_INTEGER pos{};
    pos.QuadPart = fsize.QuadPart - static_cast<LONGLONG>(sizeof(Trailer));
    if (!SetFilePointerEx(file, pos, nullptr, FILE_BEGIN)) return false;

    DWORD readBytes = 0;
    if (!ReadFile(file, &outTrailer, sizeof(outTrailer), &readBytes, nullptr) || readBytes != sizeof(outTrailer)) {
        return false;
    }
    if (std::memcmp(outTrailer.magic, kTrailerMagic, sizeof(kTrailerMagic)) != 0) return false;
    if (outTrailer.version != kTrailerVersion) return false;
    if (outTrailer.payloadSize == 0) return false;
    if (outTrailer.payloadOffset > outFileSize - sizeof(Trailer)) return false;
    if (outTrailer.payloadSize > outFileSize - sizeof(Trailer) - outTrailer.payloadOffset) return false;
    if (outTrailer.payloadOffset + outTrailer.payloadSize + sizeof(Trailer) != outFileSize) return false;
    return true;
}

namespace detail {

inline std::string stripUtf8Bom(std::string s) {
    if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    return s;
}

inline std::string trimAscii(std::string s) {
    while (!s.empty() && static_cast<unsigned char>(s.front()) <= 0x20) s.erase(s.begin());
    while (!s.empty() && static_cast<unsigned char>(s.back()) <= 0x20) s.pop_back();
    return s;
}

inline bool isAsciiHex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

inline bool isValidIpv4(const std::string &s) {
    int parts = 0;
    size_t i = 0;
    while (i < s.size()) {
        if (parts >= 4) return false;
        size_t dot = s.find('.', i);
        std::string seg = (dot == std::string::npos) ? s.substr(i) : s.substr(i, dot - i);
        if (seg.empty() || seg.size() > 3) return false;
        if (seg.size() > 1 && seg[0] == '0') return false;
        int val = 0;
        for (char c : seg) {
            if (c < '0' || c > '9') return false;
            val = val * 10 + (c - '0');
        }
        if (val > 255) return false;
        ++parts;
        if (dot == std::string::npos) break;
        i = dot + 1;
        if (i == s.size()) return false;
    }
    return parts == 4;
}

inline bool isValidIpv6(const std::string &s) {
    if (s.empty() || s.find('%') != std::string::npos) return false;
    const size_t dbl = s.find("::");
    if (dbl != std::string::npos && s.find("::", dbl + 2) != std::string::npos) return false;
    auto checkSide = [](const std::string &part, bool allowTrailingIpv4, int &groups) -> bool {
        if (part.empty()) return true;
        size_t i = 0;
        while (i < part.size()) {
            size_t colon = part.find(':', i);
            std::string seg = (colon == std::string::npos) ? part.substr(i) : part.substr(i, colon - i);
            if (seg.empty()) return false;
            if (colon == std::string::npos && allowTrailingIpv4 && seg.find('.') != std::string::npos) {
                if (!isValidIpv4(seg)) return false;
                groups += 2;
                return true;
            }
            if (seg.size() > 4) return false;
            for (char c : seg) {
                if (!isAsciiHex(c)) return false;
            }
            ++groups;
            if (colon == std::string::npos) break;
            i = colon + 1;
            if (i == part.size()) return false;
        }
        return true;
    };
    int groups = 0;
    if (dbl == std::string::npos) {
        if (!checkSide(s, true, groups)) return false;
        return groups == 8;
    }
    const std::string left = s.substr(0, dbl);
    const std::string right = s.substr(dbl + 2);
    if (!checkSide(left, false, groups)) return false;
    if (!checkSide(right, true, groups)) return false;
    return groups < 8;
}

inline bool isValidPortStr(const std::string &p) {
    if (p.empty() || p.size() > 5) return false;
    int val = 0;
    for (char c : p) {
        if (c < '0' || c > '9') return false;
        val = val * 10 + (c - '0');
    }
    return val >= 1 && val <= 65535;
}

inline bool isValidEndpoint(const std::string &raw) {
    const std::string s = trimAscii(raw);
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if (c <= 0x20 || c >= 0x7F) return false;
    }
    if (s.front() == '[') {
        size_t close = s.find(']');
        if (close == std::string::npos || close <= 1) return false;
        if (!isValidIpv6(s.substr(1, close - 1))) return false;
        if (close + 1 == s.size()) return true;
        if (s[close + 1] != ':') return false;
        return isValidPortStr(s.substr(close + 2));
    }
    if (isValidIpv6(s)) return true;
    size_t colon = s.find(':');
    if (colon != std::string::npos) {
        if (s.find(':', colon + 1) != std::string::npos) return false;
        if (!isValidPortStr(s.substr(colon + 1))) return false;
    }
    const std::string host = (colon == std::string::npos) ? s : s.substr(0, colon);
    if (host.empty()) return false;
    for (char c : host) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                        c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

inline bool decodeBase64Flexible(const std::string &in, std::vector<uint8_t> &out) {
    if (in.empty() || (in.size() % 4) == 1) return false;
    const bool hasStd = (in.find('+') != std::string::npos) || (in.find('/') != std::string::npos);
    const bool hasUrl = (in.find('-') != std::string::npos) || (in.find('_') != std::string::npos);
    if (hasStd && hasUrl) return false;

    out.clear();
    uint32_t accum = 0;
    int bits = 0;
    bool seenPad = false;
    for (size_t i = 0; i < in.size(); ++i) {
        char c = in[i];
        if (c == '=') {
            seenPad = true;
            continue;
        }
        if (seenPad) return false;
        int val = -1;
        if (c >= 'A' && c <= 'Z') val = c - 'A';
        else if (c >= 'a' && c <= 'z') val = c - 'a' + 26;
        else if (c >= '0' && c <= '9') val = c - '0' + 52;
        else if (c == '+' || c == '-') val = 62;
        else if (c == '/' || c == '_') val = 63;
        else return false;
        accum = (accum << 6) | static_cast<uint32_t>(val);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((accum >> bits) & 0xFF));
        }
    }
    return !out.empty();
}

inline bool isValidServerKey(const std::string &raw) {
    const std::string k = trimAscii(raw);
    if (k.empty()) return false;
    if (k.size() == 64) {
        return std::all_of(k.begin(), k.end(), isAsciiHex);
    }
    if (k.size() != 43 && k.size() != 44) return false;
    if (k.size() == 43 && k.find('=') != std::string::npos) return false;
    if (k.size() == 44 && (k.back() != '=' || k.substr(0, 43).find('=') != std::string::npos)) return false;
    std::vector<uint8_t> decoded;
    return decodeBase64Flexible(k, decoded) && decoded.size() == 32;
}

inline bool isValidAccountServer(const std::string &raw) {
    const std::string s = trimAscii(raw);
    if (s.empty()) return true;
    for (unsigned char c : s) {
        if (c <= 0x20 || c >= 0x7F) return false;
    }
    size_t schemeEnd = s.find("://");
    if (schemeEnd != std::string::npos) {
        std::string scheme = s.substr(0, schemeEnd);
        for (char &c : scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (scheme != "http" && scheme != "https") return false;
        const std::string rest = s.substr(schemeEnd + 3);
        if (rest.empty() || rest.find('@') != std::string::npos || rest.find('#') != std::string::npos) return false;
        size_t hostEnd = rest.find('/');
        std::string hostPort = (hostEnd == std::string::npos) ? rest : rest.substr(0, hostEnd);
        return isValidEndpoint(hostPort);
    }
    if (s.find_first_of("/?#@") != std::string::npos) return false;
    return isValidEndpoint(s);
}

inline bool parseJsonString(const std::string &json, size_t &pos, std::string &out) {
    if (pos >= json.size() || json[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '"') return true;
        if (static_cast<unsigned char>(c) < 0x20) return false;
        if (c == '\\') {
            if (pos >= json.size()) return false;
            char esc = json[pos++];
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                if (pos + 4 > json.size()) return false;
                uint32_t cp = 0;
                for (int k = 0; k < 4; ++k) {
                    char h = json[pos++];
                    if (!isAsciiHex(h)) return false;
                    int d = (h >= '0' && h <= '9') ? (h - '0') : ((h >= 'a' && h <= 'f') ? (h - 'a' + 10) : (h - 'A' + 10));
                    cp = (cp << 4) | static_cast<uint32_t>(d);
                }
                if (cp < 0x80) out.push_back(static_cast<char>(cp));
                else out.push_back('?');
                break;
            }
            default: return false;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

inline bool validateFieldPairMap(const std::vector<std::pair<std::string, std::string>> &entries, bool allowExtraKeys) {
    bool hasRv = false, hasRelay = false, hasKey = false, hasApi = false;
    std::string rv, relay, key, api;
    for (const auto &[k, rawV] : entries) {
        std::string v = trimAscii(rawV);
        if (k == "rv" || k == "host" || k == "rendezvous" || k == "network/rendezvous") {
            if (hasRv && rv != v) return false;
            hasRv = true;
            rv = v;
        } else if (k == "relay" || k == "network/relay" || k == "network/relayServer") {
            if (hasRelay && relay != v) return false;
            hasRelay = true;
            relay = v;
        } else if (k == "key" || k == "network/serverKey") {
            if (hasKey && key != v) return false;
            hasKey = true;
            key = v;
        } else if (k == "api" || k == "network/accountServer") {
            if (hasApi && api != v) return false;
            hasApi = true;
            api = v;
        } else if (!allowExtraKeys) {
            return false;
        }
    }
    if (!hasRv && !hasRelay && !hasKey && !hasApi) return false;
    if (hasRv && !rv.empty() && !isValidEndpoint(rv)) return false;
    if (hasRelay && !relay.empty() && !isValidEndpoint(relay)) return false;
    if (hasKey && !key.empty() && !isValidServerKey(key)) return false;
    if (hasApi && !api.empty() && !isValidAccountServer(api)) return false;
    return true;
}

inline bool validateJsonConfigObject(const std::string &json) {
    size_t pos = 0;
    auto skipWs = [&] {
        while (pos < json.size() && static_cast<unsigned char>(json[pos]) <= 0x20) ++pos;
    };
    skipWs();
    if (pos >= json.size() || json[pos] != '{') return false;
    ++pos;
    skipWs();
    std::vector<std::pair<std::string, std::string>> entries;
    if (pos < json.size() && json[pos] == '}') {
        ++pos;
        skipWs();
        return false; // empty object is invalid
    }
    while (true) {
        skipWs();
        std::string k;
        if (!parseJsonString(json, pos, k)) return false;
        skipWs();
        if (pos >= json.size() || json[pos] != ':') return false;
        ++pos;
        skipWs();
        std::string v;
        if (!parseJsonString(json, pos, v)) return false;
        entries.emplace_back(std::move(k), std::move(v));
        skipWs();
        if (pos >= json.size()) return false;
        if (json[pos] == '}') {
            ++pos;
            break;
        }
        if (json[pos] != ',') return false;
        ++pos;
    }
    skipWs();
    if (pos != json.size()) return false;
    return validateFieldPairMap(entries, false);
}

inline bool validateConfigText(const std::string &raw) {
    std::string t = trimAscii(stripUtf8Bom(raw));
    if (t.empty()) return false;
    if (t.rfind("ashcfg1_", 0) == 0) {
        const std::string payload = t.substr(8);
        std::vector<uint8_t> decoded;
        if (!decodeBase64Flexible(payload, decoded)) return false;
        t.assign(reinterpret_cast<const char *>(decoded.data()), decoded.size());
        t = trimAscii(stripUtf8Bom(t));
        if (t.empty() || t.front() != '{') return false;
    }
    if (t.front() == '{') {
        return validateJsonConfigObject(t);
    }
    if (t.find("host=") != std::string::npos || t.find("rv=") != std::string::npos) {
        std::vector<std::pair<std::string, std::string>> entries;
        size_t i = 0;
        bool hasRvOrHost = false;
        while (i <= t.size()) {
            size_t sep = t.find_first_of(",;", i);
            std::string part = trimAscii((sep == std::string::npos) ? t.substr(i) : t.substr(i, sep - i));
            if (!part.empty()) {
                size_t eq = part.find('=');
                if (eq == std::string::npos || eq == 0) return false;
                std::string k = trimAscii(part.substr(0, eq));
                std::string v = trimAscii(part.substr(eq + 1));
                if (k != "rv" && k != "host" && k != "relay" && k != "key" && k != "api") return false;
                if (k == "rv" || k == "host") hasRvOrHost = true;
                entries.emplace_back(std::move(k), std::move(v));
            }
            if (sep == std::string::npos) break;
            i = sep + 1;
        }
        return hasRvOrHost && validateFieldPairMap(entries, false);
    }
    return false;
}

inline bool validateIniConfigText(const std::string &rawContent) {
    const std::string content = stripUtf8Bom(rawContent);
    std::string section;
    std::vector<std::pair<std::string, std::string>> entries;
    size_t i = 0;
    while (i <= content.size()) {
        size_t eol = content.find('\n', i);
        std::string line = trimAscii((eol == std::string::npos) ? content.substr(i) : content.substr(i, eol - i));
        if (!line.empty() && line.front() != '#' && line.front() != ';') {
            if (line.front() == '[' && line.back() == ']' && line.size() >= 2) {
                section = trimAscii(line.substr(1, line.size() - 2));
                for (char &c : section) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } else {
                size_t eq = line.find('=');
                if (eq != std::string::npos && eq > 0) {
                    std::string k = trimAscii(line.substr(0, eq));
                    std::string v = trimAscii(line.substr(eq + 1));
                    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
                        v = v.substr(1, v.size() - 2);
                    }
                    std::string fullKey = section.empty() ? k : (section + "/" + k);
                    entries.emplace_back(std::move(fullKey), std::move(v));
                }
            }
        }
        if (eol == std::string::npos) break;
        i = eol + 1;
    }
    return validateFieldPairMap(entries, true);
}

} // namespace detail

inline bool validateConfigSpec(const std::wstring &spec, std::wstring *errorOut = nullptr) {
    const std::wstring trimmed = trimWide(spec);
    if (trimmed.empty()) {
        if (errorOut) *errorOut = L"-Config cannot be empty.";
        return false;
    }
    const DWORD attrs = GetFileAttributesW(trimmed.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
            if (errorOut) *errorOut = L"-Config path is a directory.";
            return false;
        }
        HANDLE f = CreateFileW(trimmed.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) {
            if (errorOut) *errorOut = L"Cannot open -Config file.";
            return false;
        }
        LARGE_INTEGER sz{};
        const BOOL gotSize = GetFileSizeEx(f, &sz);
        if (!gotSize || sz.QuadPart <= 0 || sz.QuadPart > static_cast<LONGLONG>(kMaxConfigFileBytes)) {
            CloseHandle(f);
            if (errorOut) *errorOut = L"-Config file must be between 1 byte and 64 KiB.";
            return false;
        }
        std::string bytes(static_cast<size_t>(sz.QuadPart), '\0');
        DWORD readBytes = 0;
        const BOOL okRead = ReadFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &readBytes, nullptr);
        CloseHandle(f);
        if (!okRead || readBytes != bytes.size() || bytes.find('\0') != std::string::npos) {
            if (errorOut) *errorOut = L"Cannot read -Config file.";
            return false;
        }
        bytes = detail::stripUtf8Bom(std::move(bytes));
        if (detail::validateConfigText(bytes) || detail::validateIniConfigText(bytes)) {
            return true;
        }
        if (errorOut) *errorOut = L"-Config file contains invalid configuration.";
        return false;
    }
    const std::string utf8 = wideToUtf8(trimmed);
    if (utf8.empty() || !detail::validateConfigText(utf8)) {
        if (errorOut) *errorOut = L"Invalid -Config specification.";
        return false;
    }
    return true;
}

inline bool validateDriversSpec(const std::wstring &spec, std::wstring *errorOut = nullptr) {
    const std::wstring trimmed = trimWide(spec);
    if (trimmed.empty()) {
        if (errorOut) *errorOut = L"-Drivers cannot be empty.";
        return false;
    }
    size_t i = 0;
    bool any = false;
    while (i <= trimmed.size()) {
        size_t comma = trimmed.find(L',', i);
        std::wstring tok = trimWide((comma == std::wstring::npos) ? trimmed.substr(i) : trimmed.substr(i, comma - i));
        if (!tok.empty()) {
            any = true;
            for (wchar_t &c : tok) {
                if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
            }
            if (tok != L"vdisplay" && tok != L"vaudio") {
                if (errorOut) *errorOut = L"-Drivers: unknown driver '" + tok + L"' (expected vdisplay or vaudio).";
                return false;
            }
        }
        if (comma == std::wstring::npos) break;
        i = comma + 1;
    }
    if (!any) {
        if (errorOut) *errorOut = L"-Drivers cannot be empty.";
        return false;
    }
    return true;
}

} // namespace ashdesk::bundle
