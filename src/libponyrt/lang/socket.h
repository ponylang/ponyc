#ifndef lang_socket_h
#define lang_socket_h

#include <platform.h>
#include <stdint.h>

#ifdef PLATFORM_IS_WINDOWS
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <sys/uio.h>
#endif

#include "../asio/event.h"
#include "../pony.h"

PONY_EXTERN_C_BEGIN

// Wire-level result for the seven PONY_API socket runtime functions
// (pony_os_writev, pony_os_sendv, pony_os_send, pony_os_recv, pony_os_sendto,
// pony_os_recvfrom, pony_os_udp_send). The integer values are part of the
// ABI:
//
//   PONY_SOCKET_OK    = 0  operation completed; *count_out holds the byte
//                          count read/written for the caller to act on.
//                          These calls transfer data themselves rather than
//                          queue it for later on every platform (the Windows
//                          backend uses readiness notifications, not overlapped
//                          IOCP), so the count is always the bytes transferred
//                          by this call.
//                          A datagram pony_os_recvfrom may return OK with a 0
//                          count: an empty UDP datagram (RFC 768) is a valid
//                          read, unlike stream pony_os_recv where a 0-byte read
//                          means the peer closed (ERROR, below).
//   PONY_SOCKET_RETRY = 1  transient condition (POSIX EWOULDBLOCK/EAGAIN,
//                          Windows WSAEWOULDBLOCK). Caller should retry later.
//                          *count_out is 0.
//   PONY_SOCKET_ERROR = 2  unrecoverable error, peer closed (POSIX recv
//                          returning 0), or an event the calling actor does
//                          not own, NULL included (for the functions that
//                          take one). *count_out is 0.
//
// The functions ALWAYS write *count_out before returning; callers MUST
// pass a non-NULL pointer to a writable size_t. Passing NULL will
// segfault.
//
// On RETRY and ERROR, pony_os_recvfrom does not write *ipaddr; treat its
// contents as unspecified.
//
// These calls do not wait on a non-blocking descriptor, which every socket the
// runtime creates is. On any other descriptor, whether a call waits varies by
// platform and by direction; nothing may depend on it.
//
// Pony stdlib decodes these values in packages/net/socket_result.pony.
// Keep the integer values in sync with the SocketResult* primitives'
// apply() returns there.
//
// The C type is uint8_t (not a C enum) to keep the FFI return width
// pinned at one byte — the Pony FFI declares the return type as [U8].
typedef uint8_t pony_socket_result_t;
#define PONY_SOCKET_OK    ((pony_socket_result_t)0)
#define PONY_SOCKET_RETRY ((pony_socket_result_t)1)
#define PONY_SOCKET_ERROR ((pony_socket_result_t)2)

// The C view of the Pony NetAddress object in packages/net/net_address.pony.
// `addr` must have the size of NetAddress's fields `_family` through `_scope`
// (28 bytes, the size of sockaddr_in6) and start where they start, directly
// after `type`. Any code that writes an address into `addr` must limit the
// write to sizeof(addr). A larger address, such as an AF_UNIX address,
// otherwise overruns the Pony object.
typedef struct
{
  pony_type_t* type;
  union
  {
    struct sockaddr sa;
    struct sockaddr_in in4;
    struct sockaddr_in6 in6;
  } addr;
} ipaddress_t;

#ifdef PLATFORM_IS_WINDOWS
// Pony passes gather-write buffers as an array of (Pointer[U8], USize) tuples,
// the same memory layout as a POSIX struct iovec. Windows has no struct iovec,
// so we mirror it here; pony_os_sendv builds a WSABUF array from it internally
// (WSABUF orders its fields differently and uses u_long, not size_t).
typedef struct pony_iovec_t
{
  void* iov_base;
  size_t iov_len;
} pony_iovec_t;
#endif

PONY_API void pony_os_getaddr(struct addrinfo* addr, ipaddress_t* ipaddr);

PONY_API bool pony_os_sockname(int fd, ipaddress_t* ipaddr);

PONY_API bool pony_os_peername(int fd, ipaddress_t* ipaddr);

// The listen and connect functions open a socket and create its event. The
// actor that makes the call owns the event. A listen function returns NULL
// when it can't open the socket or create the event. A connect function
// writes the events it created to out_events, at most max_events of them, and
// returns how many.
PONY_API asio_event_t* pony_os_listen_tcp(const char* host,
  const char* service);
PONY_API asio_event_t* pony_os_listen_tcp4(const char* host,
  const char* service);
PONY_API asio_event_t* pony_os_listen_tcp6(const char* host,
  const char* service);
PONY_API asio_event_t* pony_os_listen_udp(const char* host,
  const char* service);
PONY_API asio_event_t* pony_os_listen_udp4(const char* host,
  const char* service);
PONY_API asio_event_t* pony_os_listen_udp6(const char* host,
  const char* service);
PONY_API int pony_os_connect_tcp(const char* host, const char* service,
  const char* from, uint32_t asio_flags, asio_event_t** out_events,
  int max_events);
PONY_API int pony_os_connect_tcp4(const char* host, const char* service,
  const char* from, uint32_t asio_flags, asio_event_t** out_events,
  int max_events);
PONY_API int pony_os_connect_tcp6(const char* host, const char* service,
  const char* from, uint32_t asio_flags, asio_event_t** out_events,
  int max_events);

// Returns the accepted socket, 0 when no connection is ready, or -1 on an
// error, including an event the calling actor does not own or has unsubscribed.
PONY_API int pony_os_accept(asio_event_t* ev);

PONY_API pony_socket_result_t pony_os_recv(asio_event_t* ev, char* buf,
  size_t len, size_t* count_out);

PONY_API pony_socket_result_t pony_os_recvfrom(asio_event_t* ev, char* buf,
  size_t len, ipaddress_t* ipaddr, size_t* count_out);

PONY_API pony_socket_result_t pony_os_send(asio_event_t* ev, const char* buf,
  size_t len, size_t* count_out);

PONY_API pony_socket_result_t pony_os_sendto(int fd, const char* buf,
  size_t len, ipaddress_t* ipaddr, size_t* count_out);

#ifdef PLATFORM_IS_WINDOWS
PONY_API pony_socket_result_t pony_os_sendv(asio_event_t* ev,
  const pony_iovec_t* iov, int iovcnt, size_t* count_out);
#else
PONY_API pony_socket_result_t pony_os_sendv(asio_event_t* ev,
  const struct iovec* iov, int iovcnt, size_t* count_out);
#endif

// For use with non-socket file descriptors. If you have a socket, use
// pony_os_sendv.
#ifdef PLATFORM_IS_WINDOWS
PONY_API pony_socket_result_t pony_os_writev(asio_event_t* ev,
  const pony_iovec_t* iov, int iovcnt, size_t* count_out);
#else
PONY_API pony_socket_result_t pony_os_writev(asio_event_t* ev,
  const struct iovec* iov, int iovcnt, size_t* count_out);
#endif

PONY_API int pony_os_udp_connect(int fd, const char* host,
  const char* service);

PONY_API int pony_os_udp_connect4(int fd, const char* host,
  const char* service);

PONY_API int pony_os_udp_connect6(int fd, const char* host,
  const char* service);

PONY_API pony_socket_result_t pony_os_udp_send(int fd, const char* buf,
  size_t len, size_t* count_out);

bool ponyint_os_sockets_init();

#ifdef PLATFORM_IS_POSIX_BASED
// Runs in a child forked from the multithreaded runtime, before execve, so it
// must stay async-signal-safe. On Linux it must also follow the rule about the
// C library's locks and threads in ponyint_child_fork_pidfd. The caller blocks
// every blockable signal. If SIGPIPE is still ignored, puts back its
// disposition from before ponyint_os_sockets_init ignored it.
void ponyint_os_sockets_child_reset_sigpipe();
#endif

void ponyint_os_sockets_final();

PONY_EXTERN_C_END

#endif
