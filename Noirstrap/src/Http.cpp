#include "Http.h"
#include "Util.h"
#include <windows.h>
#include <winhttp.h>

namespace http {

int Get(const std::string& url, std::string& out, const std::function<void(uint64_t, uint64_t)>& progress) {
    out.clear();
    std::wstring wurl = util::Widen(url);

    URL_COMPONENTS uc{ sizeof(uc) };
    wchar_t host[256]{}, path[4096]{};
    uc.lpszHostName = host; uc.dwHostNameLength = (DWORD)std::size(host);
    uc.lpszUrlPath = path;  uc.dwUrlPathLength = (DWORD)std::size(path);
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return 0;

    HINTERNET ses = WinHttpOpen(L"Noirstrap/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return 0;
    WinHttpSetTimeouts(ses, 10000, 10000, 20000, 60000);
    DWORD protos = WINHTTP_PROTOCOL_FLAG_HTTP2;
    WinHttpSetOption(ses, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, &protos, sizeof protos);

    int status = 0;
    HINTERNET con = WinHttpConnect(ses, host, uc.nPort, 0);
    HINTERNET req = con ? WinHttpOpenRequest(con, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                        : nullptr;
    if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, nullptr)) {
        DWORD code = 0, sz = sizeof code;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &sz, nullptr);
        status = (int)code;

        uint64_t total = 0;
        wchar_t lenBuf[32]{}; DWORD lenSz = sizeof lenBuf;
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, nullptr, lenBuf, &lenSz, nullptr))
            total = _wcstoui64(lenBuf, nullptr, 10);
        if (total) out.reserve((size_t)total);

        std::string chunk(256 * 1024, '\0');
        for (;;) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req, &avail)) { status = 0; break; }
            if (avail == 0) break;
            DWORD read = 0;
            DWORD want = std::min<DWORD>(avail, (DWORD)chunk.size());
            if (!WinHttpReadData(req, chunk.data(), want, &read)) { status = 0; break; }
            if (read == 0) break;
            out.append(chunk.data(), read);
            if (progress) progress(out.size(), total);
        }
        if (status && total && out.size() != total) status = 0; // truncated
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return status;
}

} // namespace http
