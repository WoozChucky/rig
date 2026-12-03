// net_windows.cpp: net_get_once on Windows (net.h): one GET through
// WinHTTP, Windows' own HTTP client, which takes the system's proxy
// settings, and checks the server's certificate against Windows'
// certificate store, with Windows' TLS (Schannel). WinHTTP reads the HTTP
// itself; rig asks it for the status, the three headers https_get looks
// at, Content-Length and Transfer-Encoding (to tell a body past the limit
// or cut short), and the body.

#include "net.h"

#include <windows.h>  // before winhttp.h, which uses its types
#include <winhttp.h>

#include "version.h"  // build_stamp, for User-Agent

// What WinHTTP's status callback tells a request (net_get_once's context):
// the flags of a secure failure, which say what was wrong with the
// certificate, as GetLastError's 12175 doesn't; and whether it connected to
// the server, as WinHttpSendRequest, which connects, does the TLS handshake
// and sends, doesn't say how far it got when it fails.
struct Winhttp_Request {
    DWORD secure_flags;
    bool connected;
};

// WinHTTP's status callback, asked only for secure failures and the
// connection's being made: the failure's flags, or that it connected, into
// the request's context. In WinHTTP's synchronous mode, which rig uses,
// it's called on the thread that made the call, before that call returns.
static void CALLBACK winhttp_status(HINTERNET, DWORD_PTR context, DWORD status, void *information, DWORD length) {
    if (!context) return;
    Winhttp_Request *request = (Winhttp_Request *)context;
    if (status == WINHTTP_CALLBACK_STATUS_CONNECTED_TO_SERVER) request->connected = true;
    if (status != WINHTTP_CALLBACK_STATUS_SECURE_FAILURE || !information || length < sizeof(DWORD)) return;
    request->secure_flags |= *(DWORD *)information;
}

Net_Failure winhttp_failure(Arena *a, u32 error, u32 secure_flags, String host) {
    Net_Fault fault = NET_LOST;
    switch (error) {
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: fault = NET_NAME_NOT_FOUND; break;
    case ERROR_WINHTTP_CANNOT_CONNECT: fault = NET_REFUSED; break;
    case ERROR_WINHTTP_TIMEOUT: fault = NET_CONNECT_TIMEOUT; break;
    case ERROR_WINHTTP_CONNECTION_ERROR: fault = NET_LOST; break;
    case ERROR_WINHTTP_HEADER_SIZE_OVERFLOW: fault = NET_HEADERS_TOO_LONG; break;
    case ERROR_WINHTTP_SECURE_FAILURE:
        fault = secure_flags & WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA         ? NET_CERTIFICATE_UNTRUSTED
                : secure_flags & WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID   ? NET_CERTIFICATE_NAME
                : secure_flags & WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID ? NET_CERTIFICATE_DATE
                                                                                : NET_HANDSHAKE;
        break;
    case ERROR_WINHTTP_SECURE_INVALID_CA: fault = NET_CERTIFICATE_UNTRUSTED; break;
    case ERROR_WINHTTP_SECURE_CERT_CN_INVALID: fault = NET_CERTIFICATE_NAME; break;
    case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID: fault = NET_CERTIFICATE_DATE; break;
    case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
    case ERROR_WINHTTP_SECURE_INVALID_CERT:
    case ERROR_WINHTTP_SECURE_CERT_REVOKED:
    case ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE:
    case ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED: fault = NET_HANDSHAKE; break;
    }
    return net_failure(a, fault, host);
}

Net_Failure winhttp_request_failure(Arena *a, u32 error, u32 secure_flags, Winhttp_Stage stage, String host) {
    if (error == ERROR_WINHTTP_TIMEOUT && stage != WINHTTP_CONNECTING) return net_failure(a, NET_READ_TIMEOUT, host);
    if (error == ERROR_WINHTTP_INVALID_SERVER_RESPONSE && stage == WINHTTP_ANSWERING) {
        return net_failure(a, NET_UNREADABLE, host);
    }
    if (error == ERROR_WINHTTP_INVALID_SERVER_RESPONSE && stage == WINHTTP_READING) {
        return net_failure(a, NET_CUT_SHORT, host);
    }
    return winhttp_failure(a, error, secure_flags, host);
}

bool winhttp_cut_short(s32 status, bool has_transfer_encoding, bool has_length, u64 length, u64 got) {
    if (status == 204 || status == 304 || has_transfer_encoding) return false;
    return has_length && got < length;
}

bool winhttp_too_big(s32 status, bool has_transfer_encoding, bool has_length, u64 length, u64 limit) {
    if (status == 204 || status == 304 || has_transfer_encoding) return false;
    return has_length && length > limit;
}

// The value of the answer's header `query` (WINHTTP_QUERY_LOCATION, say),
// as the server sent its bytes, in the arena; empty when the answer has
// none. WinHTTP gives a header's value as UTF-16, each byte widened
// through the system's code page, so a byte outside ASCII would come back
// as another on each machine, and not as on Linux. So the bytes as they
// came (WINHTTP_QUERY_FLAG_WIRE_ENCODING, documented since Windows 10's
// version 2004); else, should an older WinHTTP refuse that, the UTF-16
// value narrowed back through the code page that widened it.
static String winhttp_header(Arena *a, HINTERNET request, DWORD query) {
    DWORD size = 0;
    WinHttpQueryHeaders(request, query | WINHTTP_QUERY_FLAG_WIRE_ENCODING, WINHTTP_HEADER_NAME_BY_INDEX,
                        WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
    DWORD error = GetLastError();
    if (error == ERROR_WINHTTP_HEADER_NOT_FOUND) return {};
    if (error == ERROR_INSUFFICIENT_BUFFER && size > 0) {
        u8 *bytes = arena_new_array<u8>(a, (s64)size + 1);
        if (WinHttpQueryHeaders(request, query | WINHTTP_QUERY_FLAG_WIRE_ENCODING, WINHTTP_HEADER_NAME_BY_INDEX,
                                bytes, &size, WINHTTP_NO_HEADER_INDEX)) {
            return {bytes, (s64)size};
        }
    }
    size = 0;
    WinHttpQueryHeaders(request, query, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return {};
    wchar_t *value = arena_new_array<wchar_t>(a, (s64)(size / sizeof(wchar_t)) + 1);
    if (!WinHttpQueryHeaders(request, query, WINHTTP_HEADER_NAME_BY_INDEX, value, &size, WINHTTP_NO_HEADER_INDEX)) {
        return {};
    }
    int count = (int)(size / sizeof(wchar_t));
    int length = count ? WideCharToMultiByte(CP_ACP, 0, value, count, nullptr, 0, nullptr, nullptr) : 0;
    if (length <= 0) return {};
    u8 *bytes = arena_new_array<u8>(a, length);
    WideCharToMultiByte(CP_ACP, 0, value, count, (char *)bytes, length, nullptr, nullptr);
    return {bytes, (s64)length};
}

// The request, sent and answered, on `connection`: true with *response,
// or false with *failure.
static bool winhttp_request(Arena *a, HINTERNET connection, const Url *url, u64 limit, Http_Response *response,
                            Net_Failure *failure) {
    // The path as it is, escaped already (url_parse), so WinHTTP escapes
    // neither it nor its query again.
    HINTERNET request = WinHttpOpenRequest(connection, L"GET", to_wide(a, url->path), nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                                           WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE |
                                               WINHTTP_FLAG_ESCAPE_DISABLE_QUERY);
    if (!request) {
        *failure = winhttp_failure(a, GetLastError(), 0, url->host);
        return false;
    }
    // https_get follows redirects itself, so both hosts follow one rule
    // (spec 10.9); no cookie is kept and no credentials are sent; and the
    // headers are held to the 64 KiB Linux reads, WinHTTP's default.
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD features = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    DWORD header_bytes = (DWORD)HTTP_MAX_HEADER_BYTES;
    Winhttp_Request context = {};
    bool set = WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never) &&
               WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &features, sizeof features) &&
               WinHttpSetOption(request, WINHTTP_OPTION_MAX_RESPONSE_HEADER_SIZE, &header_bytes,
                                sizeof header_bytes) &&
               WinHttpSetStatusCallback(request, winhttp_status,
                                        WINHTTP_CALLBACK_FLAG_SECURE_FAILURE | WINHTTP_CALLBACK_FLAG_CONNECT_TO_SERVER,
                                        0) != WINHTTP_INVALID_STATUS_CALLBACK;
    // The headers of spec 10.9's request that WinHTTP doesn't send itself:
    // it sends Host, and the session's User-Agent.
    const wchar_t *headers = L"Accept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n";
    bool ok = set &&
              WinHttpSendRequest(request, headers, (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, (DWORD_PTR)&context);
    // How far it got, which says what a failure means
    // (winhttp_request_failure): connecting, connected (the handshake and
    // the request), then, once the request is sent, the answer.
    Winhttp_Stage stage = ok ? WINHTTP_ANSWERING : context.connected ? WINHTTP_CONNECTED : WINHTTP_CONNECTING;
    ok = ok && WinHttpReceiveResponse(request, nullptr);
    DWORD status = 0, size = sizeof status;
    ok = ok && WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                   WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    // Its Content-Length and whether it has a Transfer-Encoding: a body its
    // length says is past the limit is refused before it's read, as on
    // Linux, and one read to its end is checked against its length.
    u64 length = 0;
    DWORD length_size = sizeof length;
    bool has_length = ok && WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64,
                                                WINHTTP_HEADER_NAME_BY_INDEX, &length, &length_size,
                                                WINHTTP_NO_HEADER_INDEX);
    bool has_transfer_encoding = ok && winhttp_header(a, request, WINHTTP_QUERY_TRANSFER_ENCODING).data != nullptr;
    bool too_big = ok && winhttp_too_big((s32)status, has_transfer_encoding, has_length, length, limit);
    // The body, at most `limit` bytes, which WinHTTP has taken out of its
    // chunks, read into an array on the heap with room left at its start
    // for arena_adopt, which hands it to the arena without a copy.
    // A limit too large to matter is held to HTTP_TOO_BIG, so one byte
    // more can't overflow.
    u64 most = limit < HTTP_TOO_BIG ? limit : HTTP_TOO_BIG;
    if (ok) stage = WINHTTP_READING;
    Array<u8> body = {};
    for (s64 i = 0; ok && i < ARENA_ADOPT_ROOM; i++) array_add(&body, (u8)0);
    while (ok && !too_big) {
        net_make_room(&body, most);
        // At most 1 GiB a read, which a DWORD holds.
        s64 room = body.capacity - body.count;
        DWORD got = 0;
        ok = WinHttpReadData(request, body.data + body.count, (DWORD)(room < (1 << 30) ? room : (1 << 30)), &got);
        if (!ok || got == 0) break;
        body.count += got;
        if ((u64)(body.count - ARENA_ADOPT_ROOM) > most) {
            too_big = true;
            break;
        }
    }
    DWORD error = ok ? 0 : GetLastError();
    // A body that ended before its Content-Length, which WinHTTP reads as
    // its end with no error, is cut short, as on Linux.
    bool cut_short = false;
    if (ok && !too_big) {
        cut_short = winhttp_cut_short((s32)status, has_transfer_encoding, has_length, length,
                                      (u64)(body.count - ARENA_ADOPT_ROOM));
    }
    if (ok && !too_big && !cut_short) {
        response->status = (s32)status;
        response->location = winhttp_header(a, request, WINHTTP_QUERY_LOCATION);
        response->content_encoding = winhttp_header(a, request, WINHTTP_QUERY_CONTENT_ENCODING);
        response->retry_after = winhttp_header(a, request, WINHTTP_QUERY_RETRY_AFTER);
        response->body = arena_adopt(a, &body);
    } else {
        array_free(&body);
    }
    WinHttpCloseHandle(request);
    if (too_big) {
        *failure = {NET_ANSWER, http_too_big(a, limit)};
        return false;
    }
    if (cut_short) {
        *failure = net_failure(a, NET_CUT_SHORT, url->host);
        return false;
    }
    if (!ok) {
        *failure = winhttp_request_failure(a, error, context.secure_flags, stage, url->host);
        return false;
    }
    return true;
}

bool net_get_once(Arena *a, const Url *url, u64 limit, Http_Response *response, Net_Failure *failure) {
    // The gate, which https_get, its only caller in rig, has checked
    // already (the unit tests call net_permit themselves).
    RIG_ASSERT(net_permitted);
    *response = {};
    *failure = {};
    // A session of its own for each request, so nothing of one (a cookie,
    // a connection) is in the next. The system's proxy settings, as the
    // user's other programs take them: WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
    // Windows 8.1's and later.
    String agent = string_printf(a, "rig/" STR_FMT, STR_ARG(build_stamp().version));
    HINTERNET session = WinHttpOpen(to_wide(a, agent), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        *failure = winhttp_failure(a, GetLastError(), 0, url->host);
        return false;
    }
    // TLS 1.2 or 1.3; a Windows whose WinHTTP doesn't know 1.3 refuses the
    // pair, and takes 1.2 alone.
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    bool set = WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
    if (!set) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        set = WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
    }
    // Spec 9.4's times: to find the host's name, to connect and to send,
    // NET_CONNECT_SECONDS; for each piece of the answer,
    // net_read_milliseconds (NET_READ_SECONDS).
    int connect_ms = (int)(NET_CONNECT_SECONDS * 1000), read_ms = (int)net_read_milliseconds;
    set = set && WinHttpSetTimeouts(session, connect_ms, connect_ms, connect_ms, read_ms);
    HINTERNET connection = set ? WinHttpConnect(session, to_wide(a, url->host), url->port, 0) : nullptr;
    bool ok = false;
    if (connection) {
        ok = winhttp_request(a, connection, url, limit, response, failure);
        WinHttpCloseHandle(connection);
    } else {
        *failure = winhttp_failure(a, GetLastError(), 0, url->host);
    }
    WinHttpCloseHandle(session);
    return ok;
}
