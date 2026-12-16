#include <platform.h>
#include <gtest/gtest.h>

#include <actor/actor.h>
#include <asio/event.h>
#include <lang/socket.h>
#include <sched/scheduler.h>

#ifdef PLATFORM_IS_WINDOWS
#include <afunix.h>
#else
#include <sys/un.h>
#endif

#include <cstring>

/** An ipaddress_t with guard bytes after it. A call that writes more address
 * bytes than ipaddress_t holds changes the guard bytes.
 */
struct GuardedAddress
{
  ipaddress_t ipaddr;
  unsigned char guard[sizeof(struct sockaddr_un)];
};

static const unsigned char GUARD_BYTE = 0xA5;

/** Makes the calling thread run as an actor that owns one event, for as long
 *  as this object lives. The socket functions use an event only when the
 *  actor running on the calling thread owns it, as they do in a Pony program.
 */
class EventOwner
{
public:
  EventOwner() : _owning(false) {}

  void own(asio_event_t* ev)
  {
    ponyint_register_thread();
    memset(static_cast<void*>(&_actor), 0, sizeof(_actor));
    memset(static_cast<void*>(&_set), 0, sizeof(_set));
    _actor.asio_events = &_set;
    ponyint_become(pony_ctx(), &_actor);
    ponyint_asio_eventset_add(&_set, ev);
    _owning = true;
  }

  ~EventOwner()
  {
    if(!_owning)
      return;

    ponyint_asio_eventset_destroy(&_set);
    ponyint_become(pony_ctx(), nullptr);
    ponyint_unregister_thread();
  }

private:
  pony_actor_t _actor;
  asio_eventset_t _set;
  bool _owning;
};

/** A fixture holding a GuardedAddress and an event for the runtime calls. */
class GuardedAddressTest : public testing::Test
{
protected:
  void SetUp() override
  {
    ASSERT_TRUE(ponyint_os_sockets_init());

    memset(&_addr, 0, sizeof(_addr));
    memset(_addr.guard, GUARD_BYTE, sizeof(_addr.guard));
    memset(&_ev, 0, sizeof(_ev));
    _owner.own(&_ev);
  }

  // Fill the stored address with a pattern, so that an address the runtime
  // stores only in part doesn't match the expected one.
  void fill_address()
  {
    memset(&_addr.ipaddr, 0x5A, sizeof(_addr.ipaddr));
  }

  bool guard_intact()
  {
    for(size_t i = 0; i < sizeof(_addr.guard); i++)
    {
      if(_addr.guard[i] != GUARD_BYTE)
        return false;
    }

    return true;
  }

  GuardedAddress _addr;
  asio_event_t _ev;
  EventOwner _owner;
};

#ifndef PLATFORM_IS_WINDOWS

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <string>
#include <vector>

static const int SOCKET_TIMEOUT_SECS = 5;
static const int MAX_ELAPSED_MS = 2000;

static_assert((SOCKET_TIMEOUT_SECS * 1000) > MAX_ELAPSED_MS,
  "the socket timeout has to be longer than the elapsed-time bound, or a call "
  "that blocks finishes inside the bound and the tests pass without the flag");

class SocketTest : public testing::Test
{
protected:
  void SetUp() override
  {
    // Puts SIGPIPE on SIG_IGN for the rest of the process, the disposition
    // every Pony program runs with. A send to a closed peer has to come back as
    // an error rather than kill the test binary.
    ASSERT_TRUE(ponyint_os_sockets_init());

    memset(&_ev, 0, sizeof(_ev));
    _owner.own(&_ev);
    memset(&_dgram_addr, 0, sizeof(_dgram_addr));
    _stream[0] = -1;
    _stream[1] = -1;
    _dgram = -1;
    _pipe[0] = -1;
    _pipe[1] = -1;
  }

  void TearDown() override
  {
    if(_stream[0] >= 0)
      close(_stream[0]);

    if(_stream[1] >= 0)
      close(_stream[1]);

    if(_dgram >= 0)
      close(_dgram);

    if(_pipe[0] >= 0)
      close(_pipe[0]);

    if(_pipe[1] >= 0)
      close(_pipe[1]);
  }

  // A blocking stream socket with timeouts, and its peer. A non-zero bufsize
  // shrinks the socket buffers so that a test can fill or overrun them; zero
  // leaves the kernel's defaults.
  void make_blocking_stream_pair(int bufsize = 0)
  {
    ASSERT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM, 0, _stream));

    if(bufsize > 0)
    {
      ASSERT_EQ(0, setsockopt(_stream[0], SOL_SOCKET, SO_SNDBUF, &bufsize,
        sizeof(bufsize)));
      ASSERT_EQ(0, setsockopt(_stream[1], SOL_SOCKET, SO_RCVBUF, &bufsize,
        sizeof(bufsize)));
    }

    ASSERT_NO_FATAL_FAILURE(set_timeouts(_stream[0]));
    ASSERT_FALSE(is_nonblocking(_stream[0]));
    _ev.fd = _stream[0];
  }

  // A blocking datagram socket with timeouts, bound to a loopback port. Its own
  // address goes in _dgram_addr so a test can send to it.
  void make_blocking_datagram_socket()
  {
    _dgram = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_LE(0, _dgram);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    ASSERT_EQ(0, bind(_dgram, (struct sockaddr*)&addr, sizeof(addr)));

    socklen_t addrlen = sizeof(_dgram_addr);
    ASSERT_EQ(0, getsockname(_dgram, (struct sockaddr*)&_dgram_addr, &addrlen));

    ASSERT_NO_FATAL_FAILURE(set_timeouts(_dgram));
    ASSERT_FALSE(is_nonblocking(_dgram));
    _ev.fd = _dgram;
  }

  // Wait for the fd to have data, so that a non-blocking read can't outrun the
  // kernel's loopback delivery. This is also the state the asio backend has a
  // socket in when it calls these functions.
  static void wait_readable(int fd)
  {
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    ASSERT_EQ(1, poll(&pfd, 1, SOCKET_TIMEOUT_SECS * 1000));
  }

  static void set_timeouts(int fd)
  {
    struct timeval tv;
    tv.tv_sec = SOCKET_TIMEOUT_SECS;
    tv.tv_usec = 0;
    ASSERT_EQ(0, setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)));
    ASSERT_EQ(0, setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)));
  }

  // Guards the tests against passing for the wrong reason: if the fd were
  // non-blocking, the calls would return without waiting even with the flag
  // removed.
  static bool is_nonblocking(int fd)
  {
    return (fcntl(fd, F_GETFL, 0) & O_NONBLOCK) != 0;
  }

  asio_event_t _ev;
  EventOwner _owner;
  int _stream[2];
  int _dgram;
  int _pipe[2];
  struct sockaddr_storage _dgram_addr;
};

class SocketRecvTest : public SocketTest {};

/** A read on a blocking stream socket with nothing to read returns RETRY
 * without waiting for data.
 */
TEST_F(SocketRecvTest, RecvOnEmptyBlockingSocketDoesNotWait)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());

  char buf[64];
  size_t count = 1;

  auto start = std::chrono::steady_clock::now();
  pony_socket_result_t r = pony_os_recv(&_ev, buf, sizeof(buf), &count);
  auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now() - start).count();

  ASSERT_EQ(PONY_SOCKET_RETRY, r);
  ASSERT_EQ((size_t)0, count);
  ASSERT_LT(elapsed, MAX_ELAPSED_MS);
}

/** A read on a blocking datagram socket with nothing to read returns RETRY
 * without waiting for a datagram.
 */
TEST_F(SocketRecvTest, RecvFromOnEmptyBlockingSocketDoesNotWait)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_datagram_socket());

  char buf[64];
  size_t count = 1;
  ipaddress_t ipaddr;
  memset(&ipaddr, 0, sizeof(ipaddr));

  auto start = std::chrono::steady_clock::now();
  pony_socket_result_t r = pony_os_recvfrom(&_ev, buf, sizeof(buf), &ipaddr,
    &count);
  auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now() - start).count();

  ASSERT_EQ(PONY_SOCKET_RETRY, r);
  ASSERT_EQ((size_t)0, count);
  ASSERT_LT(elapsed, MAX_ELAPSED_MS);
}

/** MSG_DONTWAIT doesn't stop a blocking stream socket from delivering data
 * that is already there.
 */
TEST_F(SocketRecvTest, RecvOnBlockingSocketReadsAvailableData)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());

  ASSERT_EQ((ssize_t)5, write(_stream[1], "hello", 5));
  ASSERT_NO_FATAL_FAILURE(wait_readable(_stream[0]));

  char buf[64];
  size_t count = 0;

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_recv(&_ev, buf, sizeof(buf), &count));
  ASSERT_EQ((size_t)5, count);
  ASSERT_EQ(0, memcmp(buf, "hello", 5));
}

/** MSG_DONTWAIT doesn't stop a blocking datagram socket from delivering a
 * datagram that is already there, or from reporting the sender's address.
 */
TEST_F(SocketRecvTest, RecvFromOnBlockingSocketReadsAvailableDatagram)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_datagram_socket());

  ASSERT_EQ((ssize_t)5, sendto(_dgram, "hello", 5, 0,
    (struct sockaddr*)&_dgram_addr, sizeof(struct sockaddr_in)));
  ASSERT_NO_FATAL_FAILURE(wait_readable(_dgram));

  char buf[64];
  size_t count = 0;
  ipaddress_t ipaddr;
  memset(&ipaddr, 0, sizeof(ipaddr));

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_recvfrom(&_ev, buf, sizeof(buf), &ipaddr,
    &count));
  ASSERT_EQ((size_t)5, count);
  ASSERT_EQ(0, memcmp(buf, "hello", 5));

  // The socket sent to itself, so the sender's address is its own.
  const struct sockaddr_in* from = &ipaddr.addr.in4;
  const struct sockaddr_in* self = (const struct sockaddr_in*)&_dgram_addr;
  ASSERT_EQ(AF_INET, ipaddr.addr.sa.sa_family);
  ASSERT_EQ(self->sin_port, from->sin_port);
  ASSERT_EQ(self->sin_addr.s_addr, from->sin_addr.s_addr);
}

/** An empty datagram is a valid read, so recvfrom reports a zero-byte OK.
 * MSG_DONTWAIT does not turn it into a retry, which the caller could not tell
 * apart from an empty socket.
 */
TEST_F(SocketRecvTest, RecvFromOnEmptyDatagramReturnsOk)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_datagram_socket());

  ASSERT_EQ((ssize_t)0, sendto(_dgram, "", 0, 0,
    (struct sockaddr*)&_dgram_addr, sizeof(struct sockaddr_in)));
  ASSERT_NO_FATAL_FAILURE(wait_readable(_dgram));

  char buf[64];
  size_t count = 1;
  ipaddress_t ipaddr;
  memset(&ipaddr, 0, sizeof(ipaddr));

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_recvfrom(&_ev, buf, sizeof(buf), &ipaddr,
    &count));
  ASSERT_EQ((size_t)0, count);
  ASSERT_EQ(AF_INET, ipaddr.addr.sa.sa_family);
}

/** A read on a stream socket whose peer has closed reports ERROR, not a
 * zero-byte OK. MSG_DONTWAIT does not turn the peer's close into a retry.
 */
TEST_F(SocketRecvTest, RecvOnPeerClosedSocketReturnsError)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());

  ASSERT_EQ(0, close(_stream[1]));
  _stream[1] = -1;
  ASSERT_NO_FATAL_FAILURE(wait_readable(_stream[0]));

  char buf[64];
  size_t count = 1;

  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_recv(&_ev, buf, sizeof(buf), &count));
  ASSERT_EQ((size_t)0, count);
}

/** A read on a descriptor that isn't a socket reports ERROR. Only EAGAIN
 * becomes a retry; were any other error to become one, the stdlib read loop
 * would retry a dead descriptor forever.
 */
TEST_F(SocketRecvTest, RecvOnNonSocketFdReturnsError)
{
  ASSERT_EQ(0, pipe(_pipe));
  _ev.fd = _pipe[0];

  char buf[64];
  size_t count = 1;

  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_recv(&_ev, buf, sizeof(buf), &count));
  ASSERT_EQ((size_t)0, count);
}

/** As for pony_os_recv: a descriptor that isn't a socket is an error, not a
 * retry.
 */
TEST_F(SocketRecvTest, RecvFromOnNonSocketFdReturnsError)
{
  ASSERT_EQ(0, pipe(_pipe));
  _ev.fd = _pipe[0];

  char buf[64];
  size_t count = 1;
  ipaddress_t ipaddr;
  memset(&ipaddr, 0, sizeof(ipaddr));

  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_recvfrom(&_ev, buf, sizeof(buf), &ipaddr,
    &count));
  ASSERT_EQ((size_t)0, count);
}

// Small enough that filling the send buffer, or overrunning it with one write,
// takes a handful of kilobytes rather than megabytes. Kernels round it, so the
// tests that care about the real capacity read it back with getsockopt.
static const int SMALL_BUFSIZE = 8192;

class SocketSendTest : public SocketTest
{
protected:
  // A macOS send waits for buffer space whatever flags it is given. Its reads
  // honor MSG_DONTWAIT, so only the send tests have to step around this.
  static bool sends_honor_dontwait()
  {
#ifdef PLATFORM_IS_MACOSX
    return false;
#else
    return true;
#endif
  }

  // Put the stream pair's own descriptor in non-blocking mode, the mode every
  // socket the runtime creates is in.
  void make_stream_pair_nonblocking()
  {
    int flags = fcntl(_stream[0], F_GETFL, 0);
    ASSERT_NE(-1, flags);
    ASSERT_NE(-1, fcntl(_stream[0], F_SETFL, flags | O_NONBLOCK));
  }

  // Leave the stream pair's send buffer with no room in it. The fd goes
  // non-blocking for the fill so that a full buffer announces itself with
  // EAGAIN, and blocking again afterwards, which is the state under test.
  void fill_send_buffer()
  {
    int flags = fcntl(_stream[0], F_GETFL, 0);
    ASSERT_NE(-1, flags);
    ASSERT_NE(-1, fcntl(_stream[0], F_SETFL, flags | O_NONBLOCK));

    std::vector<char> chunk(SMALL_BUFSIZE, 'x');
    bool full = false;

    for(int i = 0; !full && (i < 1024); i++)
    {
      ssize_t w = write(_stream[0], chunk.data(), chunk.size());

      if(w < 0)
      {
        ASSERT_TRUE((errno == EWOULDBLOCK) || (errno == EAGAIN));
        full = true;
      }
    }

    ASSERT_TRUE(full);
    ASSERT_NE(-1, fcntl(_stream[0], F_SETFL, flags));
    ASSERT_FALSE(is_nonblocking(_stream[0]));
  }

  // What the kernel actually gave us, which is not what we asked for: the two
  // buffers together bound how much one write can put into an empty socket.
  size_t effective_capacity()
  {
    int sndbuf = 0;
    int rcvbuf = 0;
    socklen_t len = sizeof(sndbuf);
    EXPECT_EQ(0, getsockopt(_stream[0], SOL_SOCKET, SO_SNDBUF, &sndbuf, &len));
    len = sizeof(rcvbuf);
    EXPECT_EQ(0, getsockopt(_stream[1], SOL_SOCKET, SO_RCVBUF, &rcvbuf, &len));
    return (size_t)sndbuf + (size_t)rcvbuf;
  }

  // An address pointing at the datagram socket this test made.
  void datagram_address(ipaddress_t* ipaddr)
  {
    memset(ipaddr, 0, sizeof(ipaddress_t));
    memcpy(&ipaddr->addr, &_dgram_addr, sizeof(struct sockaddr_in));
  }

  // An address whose family the runtime recognizes. pony_os_sendto rejects one
  // it doesn't before it ever looks at the descriptor, so a test that wants to
  // reach the descriptor has to hand it a real address.
  static void loopback_address(ipaddress_t* ipaddr)
  {
    memset(ipaddr, 0, sizeof(ipaddress_t));
    struct sockaddr_in* addr = &ipaddr->addr.in4;
    addr->sin_family = AF_INET;
    addr->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr->sin_port = htons(9);
  }
};

TEST_F(SocketSendTest, SendvOnFullBlockingSocketDoesNotWait)
{
  if(!sends_honor_dontwait())
    GTEST_SKIP() << "a send ignores MSG_DONTWAIT on this platform";

  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair(SMALL_BUFSIZE));
  ASSERT_NO_FATAL_FAILURE(fill_send_buffer());

  char data[] = "hello";
  struct iovec iov[1];
  iov[0].iov_base = data;
  iov[0].iov_len = 5;
  size_t count = 1;

  auto start = std::chrono::steady_clock::now();
  pony_socket_result_t r = pony_os_sendv(&_ev, iov, 1, &count);
  auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now() - start).count();

  ASSERT_EQ(PONY_SOCKET_RETRY, r);
  ASSERT_EQ((size_t)0, count);
  ASSERT_LT(elapsed, MAX_ELAPSED_MS);
}

TEST_F(SocketSendTest, SendOnFullBlockingSocketDoesNotWait)
{
  if(!sends_honor_dontwait())
    GTEST_SKIP() << "a send ignores MSG_DONTWAIT on this platform";

  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair(SMALL_BUFSIZE));
  ASSERT_NO_FATAL_FAILURE(fill_send_buffer());

  size_t count = 1;

  auto start = std::chrono::steady_clock::now();
  pony_socket_result_t r = pony_os_send(&_ev, "hello", 5, &count);
  auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now() - start).count();

  ASSERT_EQ(PONY_SOCKET_RETRY, r);
  ASSERT_EQ((size_t)0, count);
  ASSERT_LT(elapsed, MAX_ELAPSED_MS);
}

TEST_F(SocketSendTest, SendvOnBlockingSocketWritesAllBuffers)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());

  char first[] = "hello";
  char second[] = ", world";
  struct iovec iov[2];
  iov[0].iov_base = first;
  iov[0].iov_len = 5;
  iov[1].iov_base = second;
  iov[1].iov_len = 7;
  size_t count = 0;

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_sendv(&_ev, iov, 2, &count));
  ASSERT_EQ((size_t)12, count);

  char buf[64];
  ASSERT_NO_FATAL_FAILURE(wait_readable(_stream[1]));
  ASSERT_EQ((ssize_t)12, read(_stream[1], buf, sizeof(buf)));
  ASSERT_EQ(0, memcmp(buf, "hello, world", 12));
}

/** TCPConnection._manage_pending_buffer advances its iovecs by the count an OK
 * carries, so a partial write must stay an OK with a short count rather than
 * become a retry.
 */
TEST_F(SocketSendTest, SendvWithOversizedPayloadWritesPartially)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair(SMALL_BUFSIZE));
  ASSERT_NO_FATAL_FAILURE(make_stream_pair_nonblocking());

  // Past what the socket can hold, however the kernel rounded the request.
  size_t total = effective_capacity() * 4;
  std::vector<char> data(total, 'x');
  struct iovec iov[1];
  iov[0].iov_base = data.data();
  iov[0].iov_len = total;
  size_t count = 0;

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_sendv(&_ev, iov, 1, &count));
  ASSERT_LT((size_t)0, count);
  ASSERT_LT(count, total);
}

TEST_F(SocketSendTest, SendWithOversizedPayloadWritesPartially)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair(SMALL_BUFSIZE));
  ASSERT_NO_FATAL_FAILURE(make_stream_pair_nonblocking());

  size_t total = effective_capacity() * 4;
  std::vector<char> data(total, 'x');
  size_t count = 0;

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_send(&_ev, data.data(), total, &count));
  ASSERT_LT((size_t)0, count);
  ASSERT_LT(count, total);
}

TEST_F(SocketSendTest, SendOnBlockingSocketWritesData)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());

  size_t count = 0;
  ASSERT_EQ(PONY_SOCKET_OK, pony_os_send(&_ev, "hello", 5, &count));
  ASSERT_EQ((size_t)5, count);

  char buf[64];
  ASSERT_NO_FATAL_FAILURE(wait_readable(_stream[1]));
  ASSERT_EQ((ssize_t)5, read(_stream[1], buf, sizeof(buf)));
  ASSERT_EQ(0, memcmp(buf, "hello", 5));
}

/** A closed peer must not report RETRY: the stdlib write loop would answer a
 * retry by writing to the dead socket again.
 */
TEST_F(SocketSendTest, SendvOnPeerClosedSocketReturnsError)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());

  ASSERT_EQ(0, close(_stream[1]));
  _stream[1] = -1;

  char data[] = "hello";
  struct iovec iov[1];
  iov[0].iov_base = data;
  iov[0].iov_len = 5;
  size_t count = 1;

  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_sendv(&_ev, iov, 1, &count));
  ASSERT_EQ((size_t)0, count);
}

TEST_F(SocketSendTest, SendOnPeerClosedSocketReturnsError)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());

  ASSERT_EQ(0, close(_stream[1]));
  _stream[1] = -1;

  size_t count = 1;

  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_send(&_ev, "hello", 5, &count));
  ASSERT_EQ((size_t)0, count);
}

/** Only EAGAIN becomes a retry. Were ENOTSOCK to become one, the stdlib write
 * loop would retry a dead descriptor forever.
 */
TEST_F(SocketSendTest, SendvOnNonSocketFdReturnsError)
{
  ASSERT_EQ(0, pipe(_pipe));
  _ev.fd = _pipe[1];

  char data[] = "hello";
  struct iovec iov[1];
  iov[0].iov_base = data;
  iov[0].iov_len = 5;
  size_t count = 1;

  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_sendv(&_ev, iov, 1, &count));
  ASSERT_EQ((size_t)0, count);
}

TEST_F(SocketSendTest, SendOnNonSocketFdReturnsError)
{
  ASSERT_EQ(0, pipe(_pipe));
  _ev.fd = _pipe[1];

  size_t count = 1;

  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_send(&_ev, "hello", 5, &count));
  ASSERT_EQ((size_t)0, count);
}

TEST_F(SocketSendTest, SendToOnBlockingSocketSendsDatagram)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_datagram_socket());

  ipaddress_t ipaddr;
  datagram_address(&ipaddr);
  size_t count = 0;

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_sendto(_dgram, "hello", 5, &ipaddr,
    &count));
  ASSERT_EQ((size_t)5, count);

  // The socket sent to itself, so the datagram comes back to it.
  char buf[64];
  ASSERT_NO_FATAL_FAILURE(wait_readable(_dgram));
  ASSERT_EQ((ssize_t)5, recv(_dgram, buf, sizeof(buf), 0));
  ASSERT_EQ(0, memcmp(buf, "hello", 5));
}

TEST_F(SocketSendTest, SendToOnNonSocketFdReturnsError)
{
  ASSERT_EQ(0, pipe(_pipe));

  ipaddress_t ipaddr;
  loopback_address(&ipaddr);
  size_t count = 1;

  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_sendto(_pipe[1], "hello", 5, &ipaddr,
    &count));
  ASSERT_EQ((size_t)0, count);
}

TEST_F(SocketSendTest, WritevOnBlockingSocketWritesAllBuffers)
{
  ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());

  char first[] = "hello";
  char second[] = ", world";
  struct iovec iov[2];
  iov[0].iov_base = first;
  iov[0].iov_len = 5;
  iov[1].iov_base = second;
  iov[1].iov_len = 7;
  size_t count = 0;

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_writev(&_ev, iov, 2, &count));
  ASSERT_EQ((size_t)12, count);

  char buf[64];
  ASSERT_NO_FATAL_FAILURE(wait_readable(_stream[1]));
  ASSERT_EQ((ssize_t)12, read(_stream[1], buf, sizeof(buf)));
  ASSERT_EQ(0, memcmp(buf, "hello, world", 12));
}

/** pony_os_writev takes any descriptor and pony_os_sendv takes a socket, which
 * is why the runtime carries both. A sendmsg behind this name would return
 * ERROR here.
 */
TEST_F(SocketSendTest, WritevOnNonSocketFdWritesData)
{
  ASSERT_EQ(0, pipe(_pipe));
  _ev.fd = _pipe[1];

  char first[] = "hello";
  char second[] = ", world";
  struct iovec iov[2];
  iov[0].iov_base = first;
  iov[0].iov_len = 5;
  iov[1].iov_base = second;
  iov[1].iov_len = 7;
  size_t count = 0;

  ASSERT_EQ(PONY_SOCKET_OK, pony_os_writev(&_ev, iov, 2, &count));
  ASSERT_EQ((size_t)12, count);

  char buf[64];
  ASSERT_EQ((ssize_t)12, read(_pipe[0], buf, sizeof(buf)));
  ASSERT_EQ(0, memcmp(buf, "hello, world", 12));
}

class SocketAddressTest : public GuardedAddressTest
{
protected:
  void SetUp() override
  {
    GuardedAddressTest::SetUp();

    if(HasFatalFailure())
      return;

    char dir[] = "/tmp/ponyaddrXXXXXX";
    ASSERT_NE(nullptr, mkdtemp(dir));
    _dir = dir;
  }

  void TearDown() override
  {
    for(int fd : _fds)
      close(fd);

    for(const std::string& path : _paths)
      unlink(path.c_str());

    if(!_dir.empty())
      rmdir(_dir.c_str());
  }

  // A 90-byte socket path in the test's directory. The OS returns an address
  // for it longer than the 28 bytes in ipaddress_t's `addr`. The path fits in
  // sun_path on Linux, macOS and the BSDs.
  std::string long_path(char tag)
  {
    std::string path = _dir + "/" + tag;
    path.append(90 - path.size(), 'x');
    return path;
  }

  int unix_socket(int type, const std::string& path)
  {
    int fd = socket(AF_UNIX, type, 0);
    EXPECT_LE(0, fd);

    if(fd < 0)
      return fd;

    _fds.push_back(fd);

    struct sockaddr_un addr;
    unix_address(path, &addr);
    EXPECT_EQ(0, bind(fd, (struct sockaddr*)&addr, sizeof(addr)));
    _paths.push_back(path);
    return fd;
  }

  static void unix_address(const std::string& path, struct sockaddr_un* addr)
  {
    memset(addr, 0, sizeof(*addr));
    addr->sun_family = AF_UNIX;
    memcpy(addr->sun_path, path.c_str(), path.size() + 1);
  }

  // An IPv6 socket of the given type bound to an OS-chosen port on ::1, with
  // its address in `bound`. Returns -1 when the system has no IPv6 loopback.
  int ipv6_socket(int type, struct sockaddr_in6* bound)
  {
    int fd = new_socket(AF_INET6, type);

    if(fd < 0)
      return -1;

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_addr = in6addr_loopback;

    if(bind(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0)
      return -1;

    socklen_t len = sizeof(*bound);
    EXPECT_EQ(0, getsockname(fd, (struct sockaddr*)bound, &len));
    EXPECT_EQ((socklen_t)sizeof(*bound), len);
    return fd;
  }

  int new_socket(int family, int type)
  {
    int fd = socket(family, type, 0);

    if(fd >= 0)
      _fds.push_back(fd);

    return fd;
  }

  static int as_socket(int fd)
  {
    return fd;
  }

  static bool wait_readable(int fd)
  {
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    return poll(&pfd, 1, SOCKET_TIMEOUT_SECS * 1000) == 1;
  }

  std::string _dir;
  std::vector<int> _fds;
  std::vector<std::string> _paths;
};

/** pony_os_sockname on a socket with a long AF_UNIX path writes no more than
 * ipaddress_t holds.
 */
TEST_F(SocketAddressTest, SocknameOfUnixSocketStaysInAddress)
{
  int fd = unix_socket(SOCK_DGRAM, long_path('s'));
  ASSERT_LE(0, fd);

  ASSERT_TRUE(pony_os_sockname(fd, &_addr.ipaddr));
  ASSERT_EQ(AF_UNIX, _addr.ipaddr.addr.sa.sa_family);
  ASSERT_TRUE(guard_intact());
}

/** pony_os_getaddr given an address longer than ipaddress_t holds copies no
 * more than ipaddress_t holds.
 */
TEST_F(SocketAddressTest, GetaddrOfLongAddressStaysInAddress)
{
  struct sockaddr_un un;
  unix_address(long_path('g'), &un);

  struct addrinfo info;
  memset(&info, 0, sizeof(info));
  info.ai_family = AF_UNIX;
  info.ai_addr = (struct sockaddr*)&un;
  info.ai_addrlen = sizeof(un);

  pony_os_getaddr(&info, &_addr.ipaddr);
  ASSERT_EQ(AF_UNIX, _addr.ipaddr.addr.sa.sa_family);
  ASSERT_TRUE(guard_intact());
}

/** pony_os_peername on a socket whose peer has a long AF_UNIX path writes no
 * more than ipaddress_t holds.
 */
TEST_F(SocketAddressTest, PeernameOfUnixSocketStaysInAddress)
{
  std::string path = long_path('l');
  int listener = unix_socket(SOCK_STREAM, path);
  ASSERT_LE(0, listener);
  ASSERT_EQ(0, listen(listener, 1));

  int client = new_socket(AF_UNIX, SOCK_STREAM);
  ASSERT_LE(0, client);

  struct sockaddr_un addr;
  unix_address(path, &addr);
  ASSERT_EQ(0, connect(client, (struct sockaddr*)&addr, sizeof(addr)));

  ASSERT_TRUE(pony_os_peername(client, &_addr.ipaddr));
  ASSERT_EQ(AF_UNIX, _addr.ipaddr.addr.sa.sa_family);
  ASSERT_TRUE(guard_intact());
}

/** pony_os_recvfrom of a datagram from a long AF_UNIX path delivers the
 * datagram and writes no more of the sender's address than ipaddress_t holds.
 */
TEST_F(SocketAddressTest, RecvFromUnixSenderStaysInAddress)
{
  std::string receiver_path = long_path('r');
  int receiver = unix_socket(SOCK_DGRAM, receiver_path);
  ASSERT_LE(0, receiver);
  int sender = unix_socket(SOCK_DGRAM, long_path('t'));
  ASSERT_LE(0, sender);

  struct sockaddr_un to;
  unix_address(receiver_path, &to);
  ASSERT_EQ((ssize_t)5,
    sendto(sender, "hello", 5, 0, (struct sockaddr*)&to, sizeof(to)));

  ASSERT_TRUE(wait_readable(receiver));

  _ev.fd = receiver;
  char buf[64];
  size_t count = 0;
  ASSERT_EQ(PONY_SOCKET_OK, pony_os_recvfrom(&_ev, buf, sizeof(buf),
    &_addr.ipaddr, &count));
  ASSERT_EQ((size_t)5, count);
  ASSERT_EQ(0, memcmp(buf, "hello", 5));
  ASSERT_EQ(AF_UNIX, _addr.ipaddr.addr.sa.sa_family);
  ASSERT_TRUE(guard_intact());
}

/** The socket functions do I/O on an event's descriptor only when the running
 *  actor owns the event. Each test gives them an event that has the bytes of
 *  an owned one, and so a descriptor that is ready, but that is not in the
 *  actor's set.
 */
class SocketUnownedEventTest : public SocketTest
{
protected:
  // _unowned gets the owned event's bytes. One byte waits on its descriptor.
  void make_unowned_with_data_waiting()
  {
    ASSERT_NO_FATAL_FAILURE(make_blocking_stream_pair());
    memcpy(static_cast<void*>(&_unowned), &_ev, sizeof(_unowned));
    ASSERT_EQ(1, write(_stream[1], "x", 1));
    ASSERT_NO_FATAL_FAILURE(wait_readable(_stream[0]));
  }

  // The waiting byte is still there, and the peer has received nothing.
  void expect_no_io_happened()
  {
    char buf[8];
    size_t count = 0;
    ASSERT_EQ(PONY_SOCKET_OK, pony_os_recv(&_ev, buf, sizeof(buf), &count));
    ASSERT_EQ((size_t)1, count);
    ASSERT_EQ('x', buf[0]);

    struct pollfd pfd;
    pfd.fd = _stream[1];
    pfd.events = POLLIN;
    pfd.revents = 0;
    ASSERT_EQ(0, poll(&pfd, 1, 0));
  }

  asio_event_t _unowned;
};

TEST_F(SocketUnownedEventTest, RecvReadsNothing)
{
  ASSERT_NO_FATAL_FAILURE(make_unowned_with_data_waiting());

  char buf[8];
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR,
    pony_os_recv(&_unowned, buf, sizeof(buf), &count));
  ASSERT_EQ((size_t)0, count);
  ASSERT_NO_FATAL_FAILURE(expect_no_io_happened());
}

TEST_F(SocketUnownedEventTest, RecvFromReadsNothing)
{
  ASSERT_NO_FATAL_FAILURE(make_unowned_with_data_waiting());

  char buf[8];
  ipaddress_t ipaddr;
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR,
    pony_os_recvfrom(&_unowned, buf, sizeof(buf), &ipaddr, &count));
  ASSERT_EQ((size_t)0, count);
  ASSERT_NO_FATAL_FAILURE(expect_no_io_happened());
}

TEST_F(SocketUnownedEventTest, SendSendsNothing)
{
  ASSERT_NO_FATAL_FAILURE(make_unowned_with_data_waiting());

  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_send(&_unowned, "y", 1, &count));
  ASSERT_EQ((size_t)0, count);
  ASSERT_NO_FATAL_FAILURE(expect_no_io_happened());
}

TEST_F(SocketUnownedEventTest, SendvSendsNothing)
{
  ASSERT_NO_FATAL_FAILURE(make_unowned_with_data_waiting());

  char byte = 'y';
  struct iovec iov;
  iov.iov_base = &byte;
  iov.iov_len = 1;
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_sendv(&_unowned, &iov, 1, &count));
  ASSERT_EQ((size_t)0, count);
  ASSERT_NO_FATAL_FAILURE(expect_no_io_happened());
}

TEST_F(SocketUnownedEventTest, WritevWritesNothing)
{
  ASSERT_NO_FATAL_FAILURE(make_unowned_with_data_waiting());

  char byte = 'y';
  struct iovec iov;
  iov.iov_base = &byte;
  iov.iov_len = 1;
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_writev(&_unowned, &iov, 1, &count));
  ASSERT_EQ((size_t)0, count);
  ASSERT_NO_FATAL_FAILURE(expect_no_io_happened());
}

TEST_F(SocketUnownedEventTest, AcceptAcceptsNothing)
{
  // A listening socket with one connection waiting.
  int listener = socket(AF_INET, SOCK_STREAM, 0);
  ASSERT_LE(0, listener);
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  ASSERT_EQ(0, bind(listener, (struct sockaddr*)&addr, sizeof(addr)));
  ASSERT_EQ(0, listen(listener, 1));
  socklen_t len = sizeof(addr);
  ASSERT_EQ(0, getsockname(listener, (struct sockaddr*)&addr, &len));

  int client = socket(AF_INET, SOCK_STREAM, 0);
  ASSERT_LE(0, client);
  ASSERT_EQ(0, connect(client, (struct sockaddr*)&addr, sizeof(addr)));
  ASSERT_NO_FATAL_FAILURE(wait_readable(listener));

  memset(static_cast<void*>(&_unowned), 0, sizeof(_unowned));
  _unowned.fd = listener;
  int accepted_unowned = pony_os_accept(&_unowned);

  // The connection is still waiting for the owner of the listener. The
  // listener doesn't block, so this accept returns even when nothing waits.
  ASSERT_EQ(0, fcntl(listener, F_SETFL,
    fcntl(listener, F_GETFL, 0) | O_NONBLOCK));
  _ev.fd = listener;
  int accepted_owned = pony_os_accept(&_ev);

  if(accepted_unowned > 0)
    close(accepted_unowned);

  if(accepted_owned > 0)
    close(accepted_owned);

  close(client);
  close(listener);

  ASSERT_EQ(-1, accepted_unowned);
  ASSERT_LT(0, accepted_owned);
}


#else

#include <string>
#include <vector>

static const int SOCKET_TIMEOUT_MS = 5000;

class SocketAddressTest : public GuardedAddressTest
{
protected:
  void TearDown() override
  {
    for(SOCKET s : _sockets)
      closesocket(s);

    for(const std::string& path : _paths)
      DeleteFileA(path.c_str());
  }

  // An IPv6 socket of the given type bound to an OS-chosen port on ::1, with
  // its address in `bound`. Returns -1 when the system has no IPv6 loopback.
  int ipv6_socket(int type, struct sockaddr_in6* bound)
  {
    int fd = new_socket(AF_INET6, type);

    if(fd < 0)
      return -1;

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_addr.s6_addr[15] = 1;

    if(bind((SOCKET)fd, (struct sockaddr*)&addr, sizeof(addr)) != 0)
      return -1;

    int len = sizeof(*bound);
    EXPECT_EQ(0, getsockname((SOCKET)fd, (struct sockaddr*)bound, &len));
    EXPECT_EQ((int)sizeof(*bound), len);
    return fd;
  }

  int new_socket(int family, int type)
  {
    SOCKET s = socket(family, type, 0);

    if(s == INVALID_SOCKET)
      return -1;

    _sockets.push_back(s);
    return (int)s;
  }

  static SOCKET as_socket(int fd)
  {
    return (SOCKET)fd;
  }

  static bool wait_readable(int fd)
  {
    WSAPOLLFD pfd;
    pfd.fd = (SOCKET)fd;
    pfd.events = POLLRDNORM;
    pfd.revents = 0;
    return WSAPoll(&pfd, 1, SOCKET_TIMEOUT_MS) == 1;
  }

  // A 90-byte socket path in the temporary directory, unique to this
  // process. Its address is longer than the 28 bytes in ipaddress_t's
  // `addr`. Returns an empty string when the temporary directory's path is
  // too long to leave room for the name.
  std::string unix_path(char tag)
  {
    char dir[MAX_PATH + 1];
    DWORD len = GetTempPathA(sizeof(dir), dir);
    std::string path = std::string(dir, len) + "ponyaddr-" +
      std::to_string(GetCurrentProcessId()) + "-" + tag;

    if((len == 0) || (path.size() > 90))
      return std::string();

    path.append(90 - path.size(), 'x');
    DeleteFileA(path.c_str());
    return path;
  }

  // An AF_UNIX stream socket bound to `path`. Returns -1 when the system has
  // no AF_UNIX sockets.
  int unix_socket(const std::string& path)
  {
    int fd = new_socket(AF_UNIX, SOCK_STREAM);

    if(fd < 0)
      return -1;

    struct sockaddr_un addr;
    unix_address(path, &addr);
    EXPECT_EQ(0, bind((SOCKET)fd, (struct sockaddr*)&addr, sizeof(addr)));
    _paths.push_back(path);
    return fd;
  }

  static void unix_address(const std::string& path, struct sockaddr_un* addr)
  {
    memset(addr, 0, sizeof(*addr));
    addr->sun_family = AF_UNIX;
    memcpy(addr->sun_path, path.c_str(), path.size() + 1);
  }

  std::vector<SOCKET> _sockets;
  std::vector<std::string> _paths;
};

/** pony_os_sendv and pony_os_writev send on an event's socket only when the
 *  running actor owns the event. The unowned event here has the bytes of the
 *  owned one, so it has the same connected socket.
 */
TEST_F(SocketAddressTest, SendvToAnUnownedEventSendsNothing)
{
  int listener = new_socket(AF_INET, SOCK_STREAM);
  ASSERT_LE(0, listener);
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  ASSERT_EQ(0, bind(as_socket(listener), (struct sockaddr*)&addr,
    sizeof(addr)));
  ASSERT_EQ(0, listen(as_socket(listener), 1));
  int len = sizeof(addr);
  ASSERT_EQ(0, getsockname(as_socket(listener), (struct sockaddr*)&addr,
    &len));

  int client = new_socket(AF_INET, SOCK_STREAM);
  ASSERT_LE(0, client);
  ASSERT_EQ(0, connect(as_socket(client), (struct sockaddr*)&addr,
    sizeof(addr)));
  SOCKET accepted = accept(as_socket(listener), nullptr, nullptr);
  ASSERT_NE(INVALID_SOCKET, accepted);
  _sockets.push_back(accepted);

  _ev.fd = client;
  asio_event_t unowned;
  memcpy(static_cast<void*>(&unowned), &_ev, sizeof(unowned));

  char byte = 'y';
  pony_iovec_t iov;
  iov.iov_base = &byte;
  iov.iov_len = 1;

  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_sendv(&unowned, &iov, 1, &count));
  ASSERT_EQ((size_t)0, count);
  count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_writev(&unowned, &iov, 1, &count));
  ASSERT_EQ((size_t)0, count);

  // The peer has received nothing.
  WSAPOLLFD pfd;
  pfd.fd = accepted;
  pfd.events = POLLRDNORM;
  pfd.revents = 0;
  ASSERT_EQ(0, WSAPoll(&pfd, 1, 0));

  // The same call with the owned event does send.
  count = 0;
  ASSERT_EQ(PONY_SOCKET_OK, pony_os_sendv(&_ev, &iov, 1, &count));
  ASSERT_EQ((size_t)1, count);
  ASSERT_TRUE(wait_readable((int)accepted));
}

/** pony_os_sockname on an AF_UNIX socket fails without writing past
 * ipaddress_t, because Winsock fails with WSAEFAULT instead of truncating an
 * address longer than the buffer.
 */
TEST_F(SocketAddressTest, SocknameOfUnixSocketFails)
{
  std::string path = unix_path('s');

  if(path.empty())
    GTEST_SKIP() << "temporary directory path too long";

  int fd = unix_socket(path);

  if(fd < 0)
    GTEST_SKIP() << "no AF_UNIX sockets";

  ASSERT_FALSE(pony_os_sockname(fd, &_addr.ipaddr));
  ASSERT_TRUE(guard_intact());
}

/** pony_os_peername on a socket connected to an AF_UNIX peer fails without
 * writing past ipaddress_t.
 */
TEST_F(SocketAddressTest, PeernameOfUnixSocketFails)
{
  std::string path = unix_path('l');

  if(path.empty())
    GTEST_SKIP() << "temporary directory path too long";

  int listener = unix_socket(path);

  if(listener < 0)
    GTEST_SKIP() << "no AF_UNIX sockets";

  ASSERT_EQ(0, listen((SOCKET)listener, 1));

  int client = new_socket(AF_UNIX, SOCK_STREAM);
  ASSERT_LE(0, client);

  struct sockaddr_un addr;
  unix_address(path, &addr);
  ASSERT_EQ(0, connect((SOCKET)client, (struct sockaddr*)&addr, sizeof(addr)));

  ASSERT_FALSE(pony_os_peername(client, &_addr.ipaddr));
  ASSERT_TRUE(guard_intact());
}

#endif

/** pony_os_sockname on an IPv6 socket stores the whole sockaddr_in6, the
 * largest address ipaddress_t holds.
 */
TEST_F(SocketAddressTest, SocknameOfIPv6SocketIsWhole)
{
  struct sockaddr_in6 bound;
  int fd = ipv6_socket(SOCK_DGRAM, &bound);

  if(fd < 0)
    GTEST_SKIP() << "no IPv6 loopback";

  fill_address();
  ASSERT_TRUE(pony_os_sockname(fd, &_addr.ipaddr));
  ASSERT_EQ(0, memcmp(&bound, &_addr.ipaddr.addr.in6, sizeof(bound)));
  ASSERT_TRUE(guard_intact());
}

/** pony_os_peername on a socket connected to an IPv6 peer stores the peer's
 * whole sockaddr_in6.
 */
TEST_F(SocketAddressTest, PeernameOfIPv6SocketIsWhole)
{
  struct sockaddr_in6 bound;
  int listener = ipv6_socket(SOCK_STREAM, &bound);

  if(listener < 0)
    GTEST_SKIP() << "no IPv6 loopback";

  ASSERT_EQ(0, listen(as_socket(listener), 1));

  int client = new_socket(AF_INET6, SOCK_STREAM);
  ASSERT_LE(0, client);
  ASSERT_EQ(0, connect(as_socket(client), (struct sockaddr*)&bound,
    sizeof(bound)));

  fill_address();
  ASSERT_TRUE(pony_os_peername(client, &_addr.ipaddr));
  ASSERT_EQ(0, memcmp(&bound, &_addr.ipaddr.addr.in6, sizeof(bound)));
  ASSERT_TRUE(guard_intact());
}

/** pony_os_recvfrom of a datagram from an IPv6 sender stores the sender's
 * whole sockaddr_in6.
 */
TEST_F(SocketAddressTest, RecvFromIPv6SenderIsWhole)
{
  struct sockaddr_in6 bound;
  int fd = ipv6_socket(SOCK_DGRAM, &bound);

  if(fd < 0)
    GTEST_SKIP() << "no IPv6 loopback";

  // The socket sends to itself, so the sender's address is its own.
  ASSERT_EQ(5, (int)sendto(as_socket(fd), "hello", 5, 0,
    (struct sockaddr*)&bound, sizeof(bound)));
  ASSERT_TRUE(wait_readable(fd));

  _ev.fd = fd;
  char buf[64];
  size_t count = 0;
  fill_address();
  ASSERT_EQ(PONY_SOCKET_OK, pony_os_recvfrom(&_ev, buf, sizeof(buf),
    &_addr.ipaddr, &count));
  ASSERT_EQ((size_t)5, count);
  ASSERT_EQ(0, memcmp(&bound, &_addr.ipaddr.addr.in6, sizeof(bound)));
  ASSERT_TRUE(guard_intact());
}

/** pony_os_getaddr given an IPv6 address stores the whole sockaddr_in6. */
TEST_F(SocketAddressTest, GetaddrOfIPv6AddressIsWhole)
{
  // A nonzero scope ID, so a copy that drops the end of the sockaddr_in6
  // doesn't match it.
  struct sockaddr_in6 in6;
  memset(&in6, 0, sizeof(in6));
  in6.sin6_family = AF_INET6;
  in6.sin6_port = htons(7);
  in6.sin6_addr.s6_addr[0] = 0x20;
  in6.sin6_addr.s6_addr[1] = 0x01;
  in6.sin6_addr.s6_addr[2] = 0x0d;
  in6.sin6_addr.s6_addr[3] = 0xb8;
  in6.sin6_addr.s6_addr[15] = 1;
  in6.sin6_scope_id = 7;

  struct addrinfo info;
  memset(&info, 0, sizeof(info));
  info.ai_family = AF_INET6;
  info.ai_addr = (struct sockaddr*)&in6;
  info.ai_addrlen = sizeof(in6);

  fill_address();
  pony_os_getaddr(&info, &_addr.ipaddr);
  ASSERT_EQ(0, memcmp(&in6, &_addr.ipaddr.addr.in6, sizeof(in6)));
  ASSERT_TRUE(guard_intact());
}

TEST(SocketNullEventTest, AcceptFails)
{
  ASSERT_EQ(-1, pony_os_accept(nullptr));
}

TEST(SocketNullEventTest, RecvFails)
{
  char buf[8];
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR,
    pony_os_recv(nullptr, buf, sizeof(buf), &count));
  ASSERT_EQ((size_t)0, count);
}

TEST(SocketNullEventTest, RecvFromFails)
{
  char buf[8];
  ipaddress_t ipaddr;
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR,
    pony_os_recvfrom(nullptr, buf, sizeof(buf), &ipaddr, &count));
  ASSERT_EQ((size_t)0, count);
}

TEST(SocketNullEventTest, SendFails)
{
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_send(nullptr, "hello", 5, &count));
  ASSERT_EQ((size_t)0, count);
}

TEST(SocketNullEventTest, SendvFails)
{
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_sendv(nullptr, nullptr, 0, &count));
  ASSERT_EQ((size_t)0, count);
}

TEST(SocketNullEventTest, WritevFails)
{
  size_t count = 99;
  ASSERT_EQ(PONY_SOCKET_ERROR, pony_os_writev(nullptr, nullptr, 0, &count));
  ASSERT_EQ((size_t)0, count);
}
