#include "download.h"
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <memory>
#include <mutex>
#include <thread>

// The Internet Archive limits the speed of each connection, so the file is fetched in pieces by several of them.
namespace {
constexpr uint64_t kPiece = 8 << 20;
constexpr int kConnections = 8;

struct Closer { void operator()(HINTERNET h) const { if (h) WinHttpCloseHandle(h); } };
using Handle = std::unique_ptr<void, Closer>;

struct Request { Handle connection, request; DWORD status = 0; };

std::wstring header(HINTERNET request, DWORD which) {
    wchar_t b[256]; DWORD n = sizeof b;
    return WinHttpQueryHeaders(request, which, WINHTTP_HEADER_NAME_BY_INDEX, b, &n, WINHTTP_NO_HEADER_INDEX) ? std::wstring(b) : L"";
}

// Ask for bytes first..last. An empty request means that the connection failed.
Request ask(HINTERNET session, const std::wstring& url, uint64_t first, uint64_t last) {
    Request r;
    URL_COMPONENTS u{}; wchar_t host[256], path[2048];
    u.dwStructSize = sizeof u; u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = path; u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return r;
    r.connection.reset(WinHttpConnect(session, host, u.nPort, 0));
    if (!r.connection) return r;
    Handle q(WinHttpOpenRequest(r.connection.get(), L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    const std::wstring range = L"Range: bytes=" + std::to_wstring(first) + L"-" + std::to_wstring(last);
    if (!q || !WinHttpSendRequest(q.get(), range.c_str(), DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(q.get(), nullptr)) return r;
    r.status = DWORD(wcstoul(header(q.get(), WINHTTP_QUERY_STATUS_CODE).c_str(), nullptr, 10));
    r.request = std::move(q);
    return r;
}

std::string megabytes(uint64_t n) { return std::to_string((n + (1 << 19)) >> 20); }
}  // namespace

void download(const std::string& url, const fs::path& to, const Progress& progress) {
    std::error_code ec;
    if (fs::exists(to, ec)) return;
    if (!progress("download", 0)) throw Cancelled();

    Handle session(WinHttpOpen(L"TrailsVoice/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) throw Error("Windows could not start the download.");
    DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2, connections = kConnections;
    WinHttpSetOption(session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls);
    WinHttpSetOption(session.get(), WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &connections, sizeof connections);
    WinHttpSetTimeouts(session.get(), 30000, 30000, 30000, 30000);

    // Find the size and the server that has the file.
    const std::wstring address(url.begin(), url.end());
    std::wstring direct = address; uint64_t total = 0;
    auto wait = [&](int tenths) { for (int i = 0; i < tenths; i++) { Sleep(100); if (!progress("connect", -1)) throw Cancelled(); } };
    const char* const noConnection = "Could not download the voices. Check your Internet connection and try again; the download continues from where it stopped.";
    for (int tries = 1; !total; tries++) {
        const Request r = ask(session.get(), address, 0, 0);
        if (r.status == 404 || r.status == 403) throw Error("The voice files are no longer available at their address. Check the project page for a new version of this program.");
        if (r.status == 206) {
            const std::wstring range = header(r.request.get(), WINHTTP_QUERY_CONTENT_RANGE);   // bytes 0-0/1234
            total = wcstoull(range.c_str() + std::min(range.size(), range.find(L'/') + 1), nullptr, 10);
            wchar_t b[2048]; DWORD n = sizeof b;
            if (WinHttpQueryOption(r.request.get(), WINHTTP_OPTION_URL, b, &n)) direct = b;
        }
        if (total) break;
        if (tries >= 6) throw Error(noConnection);
        wait(30 * tries);
    }

    // The .state file has one byte per piece, set when the piece is on disk.
    const fs::path part = fs::path(to).concat(".part"), stateFile = fs::path(to).concat(".state");
    const size_t pieces = size_t((total + kPiece - 1) / kPiece);
    Bytes state(pieces);
    const uint64_t old = fs::exists(part, ec) ? fs::file_size(part, ec) : 0;
    if (old) {
        const Bytes saved = fs::exists(stateFile, ec) ? readFile(stateFile) : Bytes();
        if (saved.size() == pieces) state = saved;
        else if (old < total) std::fill(state.begin(), state.begin() + long(old / kPiece), uint8_t(1));   // downloaded in order by an earlier version
    }
    const auto space = fs::space(fs::absolute(part).parent_path(), ec);
    if (!ec && space.available + old < total + (16u << 20)) throw Error("There is not enough free disk space to download the voices.");

    File f(part, old ? "r+b" : "w+b"), saved(stateFile, "wb");
    saved.write(0, state.data(), state.size()); saved.flush();
    std::mutex m;
    std::vector<uint8_t> taken(state.begin(), state.end());
    uint64_t have = 0; bool stop = false, lost = false; std::string failure; ULONGLONG lastData = GetTickCount64();
    auto length = [&](size_t i) { return std::min(kPiece, total - uint64_t(i) * kPiece); };
    for (size_t i = 0; i < pieces; i++) if (state[i]) have += length(i);

    auto worker = [&] {
        Bytes b(1 << 17);
        for (int failures = 0;;) {
            size_t i;
            {
                std::lock_guard<std::mutex> l(m);
                i = size_t(std::find(taken.begin(), taken.end(), 0) - taken.begin());
                if (stop || i == pieces) return;
                taken[i] = 1;
            }
            const uint64_t start = uint64_t(i) * kPiece, size = length(i); uint64_t got = 0;
            {
                // After a failure, ask the main address again: it may choose another server.
                const Request r = ask(session.get(), failures % 2 ? address : direct, start, start + size - 1);
                DWORD n = 0;
                while (r.status == 206 && got < size && WinHttpReadData(r.request.get(), b.data(), DWORD(std::min<uint64_t>(b.size(), size - got)), &n) && n) {
                    std::lock_guard<std::mutex> l(m);
                    if (stop) return;
                    try { f.write(start + got, b.data(), n); } catch (const std::exception& e) { failure = e.what(); stop = true; return; }
                    got += n; have += n; lastData = GetTickCount64(); lost = false;
                }
            }
            if (got == size) {
                std::lock_guard<std::mutex> l(m);
                try { f.flush(); state[i] = 1; saved.write(i, &state[i], 1); saved.flush(); } catch (const std::exception& e) { failure = e.what(); stop = true; return; }
                failures = 0;
                continue;
            }
            {
                std::lock_guard<std::mutex> l(m);
                have -= got; taken[i] = 0; lost = true;
            }
            failures++;
            for (int k = 0; k < 10 * std::min(failures, 10); k++) { Sleep(100); std::lock_guard<std::mutex> l(m); if (stop) return; }
        }
    };
    std::vector<std::thread> pool;
    struct Join { std::vector<std::thread>& p; std::mutex& m; bool& s; ~Join() { { std::lock_guard<std::mutex> l(m); s = true; } for (auto& t : p) t.join(); } };
    bool done = false;
    {
        Join join{pool, m, stop};
        for (int t = 0; t < kConnections; t++) pool.emplace_back(worker);
        std::vector<std::pair<ULONGLONG, uint64_t>> samples;   // for the speed of the last seconds
        for (;;) {
            Sleep(250);
            uint64_t now; bool gone; std::string why; ULONGLONG quiet;
            {
                std::lock_guard<std::mutex> l(m);
                now = have; why = failure; gone = lost; quiet = GetTickCount64() - lastData;
                done = std::find(state.begin(), state.end(), 0) == state.end();
            }
            if (!why.empty()) throw Error(why);
            if (done) break;
            if (quiet > 120000) throw Error(noConnection);
            samples.emplace_back(GetTickCount64(), now);
            if (samples.size() > 32) samples.erase(samples.begin());
            const double seconds = double(samples.back().first - samples.front().first) / 1000;
            const double speed = seconds > 0 && now > samples.front().second ? double(now - samples.front().second) / seconds / (1 << 20) : 0;
            char text[96];
            snprintf(text, sizeof text, "download %s of %s MB, %.1f MB/s", megabytes(now).c_str(), megabytes(total).c_str(), speed);
            if (!progress(gone && quiet > 5000 ? "connect" : text, double(now) / double(total))) throw Cancelled();
        }
    }
    f.close(); saved.close();
    fs::rename(part, to);
    fs::remove(stateFile, ec);
}
#else
void download(const std::string&, const fs::path&, const Progress&) { throw Error("Downloading is only available in the Windows program."); }
#endif
