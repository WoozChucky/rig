// net_linux.cpp: net_get_once on Linux (net.h): one GET over TLS, with
// mbedTLS 4.1.2 LTS and its TF-PSA-Crypto (third_party/mbedtls, which
// build.sh compiles into rig), over the system's sockets. No proxy: rig
// connects to the host itself. The CA certificates it trusts are the
// system's, from the first of ca_bundle_candidates that holds any, or
// SSL_CERT_FILE's. The answer is HTTP/1.1, which rig reads itself
// (http_read_answer), to the end its framing gives, or to the connection's
// close.
//
// The socket is non-blocking, and every wait on it goes through poll with
// a time: NET_CONNECT_SECONDS to connect, NET_READ_SECONDS for each piece
// of the answer. mbedTLS reads and writes through rig's own callbacks
// (net_tls_send, net_tls_receive), which wait so; mbedTLS's own sockets
// (MBEDTLS_NET_C's net_sockets.c) are compiled but never called.

#include "net.h"

#include <errno.h>
#include <fcntl.h>  // fcntl, for the socket's flags on macOS
#include <netdb.h>  // getaddrinfo
#include <poll.h>
#include <stdio.h>  // snprintf, for the port
#include <sys/socket.h>
#include <time.h>  // clock_gettime, for net_poll's time left
#include <unistd.h>

// From third_party/mbedtls, whose public headers build.sh puts on the
// include path.
#include "mbedtls/net_sockets.h"  // MBEDTLS_ERR_NET_*, which the callbacks return
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"  // psa_crypto_init

#include "os.h"  // os_environment, for SSL_CERT_FILE

Net_Failure tls_failure(Arena *a, int error, u32 verify_flags, String host) {
    Net_Fault fault = NET_HANDSHAKE;
    if (error == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
        if (verify_flags & MBEDTLS_X509_BADCERT_NOT_TRUSTED) {
            fault = NET_CERTIFICATE_UNTRUSTED;
        } else if (verify_flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) {
            fault = NET_CERTIFICATE_NAME;
        } else if (verify_flags & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE)) {
            fault = NET_CERTIFICATE_DATE;
        }
    }
    return net_failure(a, fault, host);
}

Net_Fault errno_fault(int error, bool connecting) {
    switch (error) {
    case ECONNREFUSED: return NET_REFUSED;
    case ENETUNREACH:
    case EHOSTUNREACH:
    case ENETDOWN:
    case EAFNOSUPPORT: return NET_NO_ROUTE;
    case ETIMEDOUT: return connecting ? NET_CONNECT_TIMEOUT : NET_LOST;
    }
    return NET_LOST;
}

Net_Fault connect_fault(Net_Fault kept, Net_Fault next) {
    return next == NET_NO_ROUTE && kept != NET_NAME_NOT_FOUND ? kept : next;
}

// Waits until `fd` is ready for `events`, at most `milliseconds` in all,
// however many signals interrupt the wait: 1 when it's ready (or failed,
// which the next call on it tells), 0 when the time ran out, -1 with errno
// when poll failed.
static int net_poll(int fd, short events, s64 milliseconds) {
    timespec start = {};
    clock_gettime(CLOCK_MONOTONIC, &start);
    for (;;) {
        timespec now = {};
        clock_gettime(CLOCK_MONOTONIC, &now);
        s64 spent = (s64)(now.tv_sec - start.tv_sec) * 1000 + (s64)(now.tv_nsec - start.tv_nsec) / 1000000;
        s64 left = milliseconds - spent;
        pollfd p = {fd, events, 0};
        int ready = poll(&p, 1, (int)(left > 0 ? left : 0));
        if (ready >= 0) return ready;
        if (errno != EINTR) return -1;
    }
}

// Connects to `url`'s host and port, into *fd, a non-blocking socket:
// each of the host's addresses in turn (IPv6 and IPv4, those of the
// families the machine has an address of, as the system's resolver orders
// them), each given NET_CONNECT_SECONDS; false with *failure when none
// connects: the last address's, but that no route to an address never
// hides an earlier one's (connect_fault). The resolver takes as long as
// the system's does (glibc's, about 5 seconds a try): it has no time of
// rig's. Any of its errors is a name not found: EAI_NONAME, no such name,
// and EAI_AGAIN, no answer from the name server, are the ones a user sees.
static bool net_connect(Arena *a, const Url *url, int *fd, Net_Failure *failure) {
    addrinfo hints = {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV | AI_ADDRCONFIG;
    char port[8];
    snprintf(port, sizeof port, "%u", (unsigned)url->port);
    addrinfo *addresses = nullptr;
    if (getaddrinfo(string_cstr(a, url->host), port, &hints, &addresses) != 0) {
        *failure = net_failure(a, NET_NAME_NOT_FOUND, url->host);
        return false;
    }
    Net_Fault fault = NET_NAME_NOT_FOUND;  // no address at all, which getaddrinfo doesn't give
    for (addrinfo *address = addresses; address; address = address->ai_next) {
#ifdef __APPLE__
        // No SOCK_NONBLOCK or SOCK_CLOEXEC on macOS: the flags are set as
        // soon as the socket is made.
        int s = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (s >= 0 && (fcntl(s, F_SETFD, FD_CLOEXEC) != 0 || fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK) != 0)) {
            int error = errno;
            close(s);
            s = -1;
            errno = error;
        }
#else
        int s = socket(address->ai_family, address->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, address->ai_protocol);
#endif
        if (s < 0) {
            fault = connect_fault(fault, errno_fault(errno, true));
            continue;
        }
        // A non-blocking connect is under way (EINPROGRESS, or EINTR when
        // a signal came first), and done when the socket can be written:
        // SO_ERROR says how it went.
        int error = 0;
        if (connect(s, address->ai_addr, address->ai_addrlen) < 0) {
            error = errno;
            if (error == EINPROGRESS || error == EINTR) {
                int ready = net_poll(s, POLLOUT, NET_CONNECT_SECONDS * 1000);
                socklen_t size = sizeof error;
                if (ready == 0) {
                    error = ETIMEDOUT;
                } else if (ready < 0 || getsockopt(s, SOL_SOCKET, SO_ERROR, &error, &size) < 0) {
                    error = errno;
                }
            }
        }
        if (error == 0) {
            freeaddrinfo(addresses);
            *fd = s;
            return true;
        }
        close(s);
        fault = connect_fault(fault, errno_fault(error, true));
    }
    freeaddrinfo(addresses);
    *failure = net_failure(a, fault, url->host);
    return false;
}

// A connection, as mbedTLS's callbacks see it: its socket, and, once one
// of them has failed, why, which is the request's failure whatever mbedTLS
// makes of it.
struct Net_Connection {
    int fd;
    Arena *a;
    String host;
    bool failed;
    Net_Failure failure;
    mbedtls_ssl_context ssl;
};

// Remembers the first failure of the connection's socket.
static void net_connection_failed(Net_Connection *connection, Net_Fault fault) {
    if (connection->failed) return;
    connection->failed = true;
    connection->failure = net_failure(connection->a, fault, connection->host);
}

// mbedTLS's send callback: sends what it can of `length` bytes, waiting at
// most net_read_milliseconds (NET_READ_SECONDS) for room to. MSG_NOSIGNAL,
// so a peer that closed can't kill rig with SIGPIPE; it's EPIPE, a
// connection lost. A server that takes nothing for that long has stopped
// answering, as one that sends nothing has.
static int net_tls_send(void *context, const unsigned char *buffer, size_t length) {
    Net_Connection *connection = (Net_Connection *)context;
    for (;;) {
        ssize_t sent = send(connection->fd, buffer, length, MSG_NOSIGNAL);
        if (sent >= 0) return (int)sent;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            int ready = net_poll(connection->fd, POLLOUT, (int)net_read_milliseconds);
            if (ready > 0) continue;
            net_connection_failed(connection, ready == 0 ? NET_READ_TIMEOUT : errno_fault(errno, false));
        } else {
            net_connection_failed(connection, errno_fault(errno, false));
        }
        return MBEDTLS_ERR_NET_SEND_FAILED;
    }
}

// mbedTLS's receive callback: up to `length` bytes, waiting at most
// net_read_milliseconds (NET_READ_SECONDS) for them; 0 when the server
// closed the connection, which mbedTLS takes for the end
// (MBEDTLS_ERR_SSL_CONN_EOF).
static int net_tls_receive(void *context, unsigned char *buffer, size_t length) {
    Net_Connection *connection = (Net_Connection *)context;
    for (;;) {
        ssize_t got = recv(connection->fd, buffer, length, 0);
        if (got >= 0) return (int)got;
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            int ready = net_poll(connection->fd, POLLIN, (int)net_read_milliseconds);
            if (ready > 0) continue;
            net_connection_failed(connection, ready == 0 ? NET_READ_TIMEOUT : errno_fault(errno, false));
        } else {
            net_connection_failed(connection, errno_fault(errno, false));
        }
        return MBEDTLS_ERR_NET_RECV_FAILED;
    }
}

// http_read_answer's reader: the answer's bytes, decrypted. The
// connection's end is the server's close_notify, a clean close, or a TCP
// close without a close_notify (MBEDTLS_ERR_SSL_CONN_EOF), which many
// servers send: whether the answer was whole is its framing's to say. A
// session ticket (TLS 1.3's, which mbedTLS 4.1 hands back once or twice a
// connection) is read past. Any other error is a lost connection: the
// socket's own failure when it was that.
static s64 net_tls_read(void *context, u8 *buffer, s64 room, Net_Failure *failure) {
    Net_Connection *connection = (Net_Connection *)context;
    // At most 1 MiB a read; mbedTLS gives one record, 16 KiB, at most.
    size_t most = room < (1 << 20) ? (size_t)room : (size_t)(1 << 20);
    for (;;) {
        int got = mbedtls_ssl_read(&connection->ssl, buffer, most);
        if (got > 0) return got;
        if (got == 0 || got == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || got == MBEDTLS_ERR_SSL_CONN_EOF) return 0;
        if (got == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET || got == MBEDTLS_ERR_SSL_WANT_READ ||
            got == MBEDTLS_ERR_SSL_WANT_WRITE) {
            continue;
        }
        *failure = connection->failed ? connection->failure : net_failure(connection->a, NET_LOST, connection->host);
        return -1;
    }
}

// Loads the CA certificates rig trusts into *ca (spec 10.9): those of the
// first of ca_bundle_candidates that holds at least one certificate
// mbedTLS reads, a file, or the directory, the last of the defaults. False
// with ca_bundle_failure's reason when none does. Read for each request,
// so nothing of them is kept between fetches.
static bool net_load_ca(Arena *a, String host, mbedtls_x509_crt *ca, Net_Failure *failure) {
    String ssl_cert_file = {};
    if (!os_environment(a, str("SSL_CERT_FILE"), &ssl_cert_file)) ssl_cert_file = {};
    Array<String> candidates = ca_bundle_candidates(ssl_cert_file);
    bool loaded = false;
    for (s64 i = 0; i < candidates.count && !loaded; i++) {
        // A fresh chain for each, so one that held only certificates
        // mbedTLS couldn't read leaves nothing behind.
        mbedtls_x509_crt_free(ca);
        mbedtls_x509_crt_init(ca);
        const char *path = string_cstr(a, candidates[i]);
        // The one default that is a directory; macOS's is a file.
        if (!ssl_cert_file.count && string_eq(candidates[i], str("/etc/ssl/certs"))) {
            mbedtls_x509_crt_parse_path(ca, path);
        } else {
            mbedtls_x509_crt_parse_file(ca, path);
        }
        // The chain's first certificate has a version once one is read,
        // whatever else in the source failed.
        loaded = ca->version != 0;
    }
    array_free(&candidates);
    if (!loaded) *failure = ca_bundle_failure(a, host, ssl_cert_file);
    return loaded;
}

// The request over TLS on `connection`, connected: the CA certificates,
// the handshake, the request, then the answer, to its end
// (http_read_answer).
static bool net_tls_get(Arena *a, Net_Connection *connection, const Url *url, u64 limit, Http_Response *response,
                        Net_Failure *failure) {
    mbedtls_x509_crt ca;
    mbedtls_x509_crt_init(&ca);
    mbedtls_ssl_config config;
    mbedtls_ssl_config_init(&config);
    mbedtls_ssl_init(&connection->ssl);
    bool ok = net_load_ca(a, url->host, &ca, failure);
    // TLS 1.2 or 1.3 (mbedTLS's default, 1.3, at most), with the server's
    // certificate verified against the CA certificates, always: a fetch
    // that can't be verified fails (VERIFY_REQUIRED). The hostname gives
    // the server's name for SNI, and is the name its certificate must
    // hold; without it, mbedTLS refuses to verify at all.
    int error = 0;
    if (ok) {
        error = mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                            MBEDTLS_SSL_PRESET_DEFAULT);
    }
    if (ok && !error) {
        mbedtls_ssl_conf_min_tls_version(&config, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&config, &ca, nullptr);
        error = mbedtls_ssl_setup(&connection->ssl, &config);
    }
    if (ok && !error) error = mbedtls_ssl_set_hostname(&connection->ssl, string_cstr(a, url->host));
    if (ok && !error) {
        mbedtls_ssl_set_bio(&connection->ssl, connection, net_tls_send, net_tls_receive, nullptr);
        do {
            error = mbedtls_ssl_handshake(&connection->ssl);
        } while (error == MBEDTLS_ERR_SSL_WANT_READ || error == MBEDTLS_ERR_SSL_WANT_WRITE);
    }
    if (ok && error) {
        // The socket's failure, when it was that; else the certificate's,
        // or the handshake's.
        u32 flags = error == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED ? mbedtls_ssl_get_verify_result(&connection->ssl) : 0;
        *failure = connection->failed ? connection->failure : tls_failure(a, error, flags, url->host);
        ok = false;
    }
    // The request, all of it.
    String request = ok ? http_request_text(a, url) : String{};
    for (s64 sent = 0; ok && sent < request.count;) {
        int wrote = mbedtls_ssl_write(&connection->ssl, request.data + sent, (size_t)(request.count - sent));
        if (wrote > 0) {
            sent += wrote;
        } else if (wrote != MBEDTLS_ERR_SSL_WANT_READ && wrote != MBEDTLS_ERR_SSL_WANT_WRITE) {
            *failure = connection->failed ? connection->failure : net_failure(a, NET_LOST, url->host);
            ok = false;
        }
    }
    ok = ok && http_read_answer(a, url->host, limit, net_tls_read, connection, response, failure);
    mbedtls_ssl_free(&connection->ssl);
    mbedtls_ssl_config_free(&config);
    mbedtls_x509_crt_free(&ca);
    return ok;
}

bool net_get_once(Arena *a, const Url *url, u64 limit, Http_Response *response, Net_Failure *failure) {
    // The gate, which https_get, its only caller in rig, has checked
    // already (the unit tests call net_permit themselves).
    RIG_ASSERT(net_permitted);
    *response = {};
    *failure = {};
    // PSA's cryptography, which TLS draws its random numbers from (from
    // getrandom), started once a process, before the first handshake.
    static bool crypto_started = false;
    if (!crypto_started) {
        psa_status_t status = psa_crypto_init();
        if (status != PSA_SUCCESS) {
            *failure = {NET_TLS,
                        string_printf(a, "a TLS failure: rig's cryptography couldn't start (PSA error %d)", (int)status)};
            return false;
        }
        crypto_started = true;
    }
    Net_Connection connection = {};
    connection.a = a;
    connection.host = url->host;
    if (!net_connect(a, url, &connection.fd, failure)) return false;
    bool ok = net_tls_get(a, &connection, url, limit, response, failure);
    close(connection.fd);
    return ok;
}
