#include "download.h"
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>

namespace {
struct Handle {
    HINTERNET h;
    explicit Handle(HINTERNET x) : h(x) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

uint64_t header(HINTERNET request, DWORD which) {
    wchar_t b[64]; DWORD n = sizeof b;
    return WinHttpQueryHeaders(request, which, WINHTTP_HEADER_NAME_BY_INDEX, b, &n, WINHTTP_NO_HEADER_INDEX) ? wcstoull(b, nullptr, 10) : 0;
}

// One attempt. Returns true when the file is complete and false when the connection was lost.
bool attempt(const std::wstring& url, const fs::path& part, const Progress& progress, bool& advanced) {
    URL_COMPONENTS u{}; wchar_t host[256], path[1024];
    u.dwStructSize = sizeof u; u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = path; u.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) throw Error("Internal error: bad download address.");
    Handle session(WinHttpOpen(L"TrailsVoice/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) return false;
    DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls);
    WinHttpSetTimeouts(session.h, 30000, 30000, 30000, 60000);
    Handle connection(WinHttpConnect(session.h, host, u.nPort, 0));
    if (!connection.h) return false;
    Handle request(WinHttpOpenRequest(connection.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!request.h) return false;

    std::error_code ec;
    uint64_t have = fs::exists(part, ec) ? fs::file_size(part, ec) : 0;
    const std::wstring range = L"Range: bytes=" + std::to_wstring(have) + L"-";
    if (!WinHttpSendRequest(request.h, range.c_str(), DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr)) return false;
    const uint64_t status = header(request.h, WINHTTP_QUERY_STATUS_CODE);
    if (status == 416) {   // nothing left to send, or a partial file that does not match: start over next time
        fs::remove(part, ec);
        return false;
    }
    if (status == 404 || status == 403) throw Error("The voice archive is no longer available at its address. Check the project page for a new version of this program.");
    if (status != 200 && status != 206) return false;
    if (status == 200) have = 0;
    const uint64_t length = header(request.h, WINHTTP_QUERY_CONTENT_LENGTH), total = have + length;
    if (!length) return false;
    const auto space = fs::space(part.parent_path(), ec);
    if (!ec && space.available < length + (16u << 20)) throw Error("There is not enough free disk space to download the voices.");

    File f(part, have ? "r+b" : "wb");
    Bytes b(1 << 18);
    ULONGLONG shown = 0;
    while (have < total) {
        DWORD n = 0;
        if (!WinHttpReadData(request.h, b.data(), DWORD(b.size()), &n) || !n) { f.flush(); return false; }
        f.write(have, b.data(), n);
        have += n; advanced = true;
        if (GetTickCount64() - shown > 200) {
            shown = GetTickCount64();
            if (!progress("download", double(have) / double(total))) { f.flush(); throw Cancelled(); }
        }
    }
    f.flush();
    return true;
}
}  // namespace

void download(const std::string& url, const fs::path& to, const Progress& progress) {
    std::error_code ec;
    if (fs::exists(to, ec)) return;
    const fs::path part = fs::path(to).concat(".part");
    if (!progress("download", 0)) throw Cancelled();
    for (int failures = 0;;) {
        bool advanced = false;
        if (attempt(std::wstring(url.begin(), url.end()), part, progress, advanced)) break;
        failures = advanced ? 0 : failures + 1;
        if (failures >= 6) throw Error("Could not download the voices. Check your Internet connection and try again; the download continues from where it stopped.");
        for (int i = 0; i < 20 * failures; i++) { Sleep(200); if (!progress("connect", -1)) throw Cancelled(); }
    }
    fs::rename(part, to);
}
#else
void download(const std::string&, const fs::path&, const Progress&) { throw Error("Downloading is only available in the Windows program."); }
#endif
