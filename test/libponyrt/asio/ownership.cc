#include <platform.h>
#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <thread>

#include <actor/actor.h>
#include <actor/messageq.h>
#include <asio/asio.h>
#include <asio/event.h>
#include <lang/socket.h>
#include <sched/scheduler.h>
#include <ponyassert.h>
#include "receive.h"

// Under systematic testing the runtime aborts on any event creation.
#if defined(GTEST_HAS_DEATH_TEST) && !defined(USE_SYSTEMATIC_TESTING)

#ifdef PLATFORM_IS_WINDOWS
#include <process.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace
{
  // Ends a test's child process at once. A ThreadSanitizer report earlier in
  // the child makes the exit status non-zero, so the test fails.
  void exit_child(int status)
  {
    std::fflush(stderr);
    _exit(status);
  }

  void require(bool condition, const char* message)
  {
    if(!condition)
    {
      std::fprintf(stderr, "%s\n", message);
      exit_child(1);
    }
  }

  const uint32_t NOTIFY_ID = 100;
  const uint64_t ONE_DAY = UINT64_C(86400000000000);

  char* behavior_name(uint32_t id)
  {
    (void)id;
    static char name[] = "ownership_probe";
    return name;
  }

  _pony_type_t* notified_type()
  {
    static char name[] = "AsioOwnershipProbe";
    static _pony_type_t type{};
    type.size = sizeof(pony_actor_t);
    type.name = name;
    type.get_behavior_name = behavior_name;
    type.event_notify = NOTIFY_ID;
    return &type;
  }

  // The type of an actor that can't own events: it has no _event_notify.
  _pony_type_t* unnotified_type()
  {
    static char name[] = "AsioOwnershipNoNotify";
    static _pony_type_t type{};
    type.size = sizeof(pony_actor_t);
    type.name = name;
    type.event_notify = (uint32_t)-1;
    return &type;
  }

  // Starts the runtime without starting the ASIO thread. Until
  // ponyint_asio_start runs, nothing handles the backend's requests.
  void init_runtime()
  {
    char program[] = "asio-ownership-test";
    char maxthreads[] = "--ponymaxthreads";
    char one[] = "1";
    char* argv[] = {program, maxthreads, one, nullptr};
    pony_init(3, argv);
  }

  // An actor that can own events. It is not the running actor until a test
  // calls ponyint_become.
  pony_actor_t* new_actor()
  {
    return pony_create(pony_ctx(), notified_type(), false);
  }

  asio_event_t* new_timer()
  {
    return pony_asio_event_create(-1, ASIO_TIMER, ONE_DAY, false);
  }

  // Waits for one notification for ev with exactly these flags, and takes it
  // the way the runtime does when it runs an actor. Fails the child on any
  // other message, or after 10 seconds.
  void await_notification(pony_actor_t* owner, asio_event_t* ev,
    uint32_t flags)
  {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while(std::chrono::steady_clock::now() < deadline)
    {
      pony_msg_t* msg = asio_test_receive(owner);

      if(msg == nullptr)
        continue;

      asio_msg_t* notification = reinterpret_cast<asio_msg_t*>(msg);
      require(msg->id == NOTIFY_ID, "unexpected message id");
      require(notification->event == ev, "unexpected event");
      require(notification->flags == flags, "unexpected flags");
      return;
    }

    require(false, "timed out waiting for a notification");
  }

  // Fails the child on any other message, or after 10 seconds.
  void await_disposable(pony_actor_t* owner, asio_event_t* ev)
  {
    await_notification(owner, ev, ASIO_DISPOSABLE);
  }

  // Calls every function that takes an event and checks that each one treats
  // ev as it treats no event. None of them may read or write *ev.
  void require_treated_as_no_event(asio_event_t* ev)
  {
    require(!ponyint_asio_event_owned(ev), "the event counts as owned");
    require(pony_asio_event_fd(ev) == -1, "fd read through the event");
    require(pony_asio_event_nsec(ev) == 0, "nsec read through the event");
    require(!pony_asio_event_get_disposable(ev),
      "disposable read through the event");
    require(!pony_asio_event_get_readable(ev),
      "readable read through the event");
    require(!pony_asio_event_get_writeable(ev),
      "writeable read through the event");

    pony_asio_event_set_readable(ev, false);
    pony_asio_event_set_writeable(ev, false);
    pony_asio_event_setnsec(ev, 1);
    pony_asio_event_resubscribe(ev);
    pony_asio_event_resubscribe_read(ev);
    pony_asio_event_resubscribe_write(ev);
    pony_asio_event_unsubscribe(ev);
    pony_asio_event_destroy(ev);
  }

#ifdef PLATFORM_IS_WINDOWS
  typedef SOCKET sock_t;
  bool sock_ok(sock_t s) { return s != INVALID_SOCKET; }
#else
  typedef int sock_t;
  bool sock_ok(sock_t s) { return s >= 0; }
#endif

  // A TCP socket listening on a port of the loopback interface that the
  // system chose. The port goes in addr.
  sock_t loopback_listener(struct sockaddr_in* addr)
  {
    require(ponyint_os_sockets_init(), "could not start the socket library");
    sock_t listener = socket(AF_INET, SOCK_STREAM, 0);
    require(sock_ok(listener), "could not create a listening socket");
    memset(addr, 0, sizeof(*addr));
    addr->sin_family = AF_INET;
    addr->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    require(bind(listener, (struct sockaddr*)addr, sizeof(*addr)) == 0,
      "could not bind the listening socket");
    require(listen(listener, 1) == 0, "could not listen");
#ifdef PLATFORM_IS_WINDOWS
    int len = sizeof(*addr);
#else
    socklen_t len = sizeof(*addr);
#endif
    require(getsockname(listener, (struct sockaddr*)addr, &len) == 0,
      "could not read the listening port");
    return listener;
  }

  // A connected TCP pair on the loopback interface.
  void tcp_pair(int fds[2])
  {
    struct sockaddr_in addr;
    sock_t listener = loopback_listener(&addr);
    sock_t client = socket(AF_INET, SOCK_STREAM, 0);
    require(sock_ok(client), "could not create a socket");
    require(connect(client, (struct sockaddr*)&addr, sizeof(addr)) == 0,
      "could not connect");
    sock_t accepted = accept(listener, nullptr, nullptr);
    require(sock_ok(accepted), "could not accept");
    fds[0] = (int)client;
    fds[1] = (int)accepted;
  }

  void send_byte(int fd)
  {
    require(send((sock_t)fd, "x", 1, 0) == 1, "could not send a byte");
  }

  // Returns once fd has data to read. Fails the child after 10 seconds.
  void wait_readable(int fd)
  {
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET((sock_t)fd, &readable);
    struct timeval timeout;
    timeout.tv_sec = 10;
    timeout.tv_usec = 0;
    require(select(fd + 1, &readable, nullptr, nullptr, &timeout) == 1,
      "the socket has nothing to read");
  }

  // Reads the notifications of an actor that owns one socket event and, for
  // a time, one timer.
  class Inbox
  {
  public:
    Inbox(pony_actor_t* owner, asio_event_t* socket_event)
      : _owner(owner), _socket_event(socket_event), _seen(0) {}

    // The flags of the socket event's notifications since the last clear.
    uint32_t seen() { return _seen; }

    void clear() { _seen = 0; }

    // Waits until the socket event's notifications have carried all of
    // these flags.
    void await_seen(uint32_t flags)
    {
      while((_seen & flags) != flags)
        next(nullptr);
    }

    // Waits for the ASIO_DISPOSABLE notification of ev.
    void await_disposable(asio_event_t* ev)
    {
      for(;;)
      {
        asio_msg_t* notification = next(ev);

        if((notification->event == ev) &&
          (notification->flags == ASIO_DISPOSABLE))
          return;
      }
    }

    // Returns after the ASIO thread has sent everything that was ready when
    // this was called. A timer that expires later than those things became
    // ready is in the same batch of the ASIO thread as them, or a later one.
    // The thread handles the unsubscribe request after it has handled that
    // whole batch, so the timer's last notification follows all of them.
    void settle()
    {
      asio_event_t* timer = pony_asio_event_create(-1, ASIO_TIMER, 1000000,
        false);
      require(timer != nullptr, "could not create a timer event");

      for(;;)
      {
        asio_msg_t* notification = next(timer);

        if((notification->event == timer) &&
          ((notification->flags & ASIO_TIMER) != 0))
          break;
      }

      pony_asio_event_unsubscribe(timer);
      await_disposable(timer);
      pony_asio_event_destroy(timer);
    }

  private:
    // The next notification. Records it when it is for the socket event.
    // Fails the child when it is for anything but the socket event or
    // timer, because the actor owns nothing else: a notification for a
    // forged event lands here. Fails the child after 10 seconds.
    asio_msg_t* next(asio_event_t* timer)
    {
      auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);

      while(std::chrono::steady_clock::now() < deadline)
      {
        pony_msg_t* msg = asio_test_receive(_owner);

        if(msg == nullptr)
          continue;

        asio_msg_t* notification = reinterpret_cast<asio_msg_t*>(msg);
        require(msg->id == NOTIFY_ID, "unexpected message id");

        if(notification->event == _socket_event)
        {
          require((notification->flags & ASIO_ERROR) == 0,
            "the socket event got an error notification");
          _seen |= notification->flags;
        } else {
          require((timer != nullptr) && (notification->event == timer),
            "a notification is for an event the actor does not own");
        }

        return notification;
      }

      require(false, "timed out waiting for a notification");
      return nullptr;
    }

    pony_actor_t* _owner;
    asio_event_t* _socket_event;
    uint32_t _seen;
  };

  class AsioOwnershipTest : public testing::Test
  {
  protected:
    void SetUp() override
    {
      // Each test's child starts the runtime's threads, so it must not be a
      // fork of a process that already has threads.
      testing::FLAGS_gtest_death_test_style = "threadsafe";
    }
  };
}

// A timer that is running gets a new time, sooner or later than the old one.
// One that has fired gets a new time too.
TEST_F(AsioOwnershipTest, ChangesTheTimeOfATimer)
{
  ASSERT_EXIT(([] {
    const uint64_t ms = 1000000;
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);
    require(ponyint_asio_start(), "could not start ASIO");

    asio_event_t* timer = new_timer();
    require(timer != nullptr, "could not create a timer event");

    pony_asio_event_setnsec(timer, 100 * ms);
    await_notification(owner, timer, ASIO_TIMER);

    pony_asio_event_setnsec(timer, 100 * ms);
    await_notification(owner, timer, ASIO_TIMER);

    // On a slow machine, the timer can fire before it gets the later time. Then
    // this can't tell whether the change works.
    auto start = std::chrono::steady_clock::now();
    pony_asio_event_setnsec(timer, 500 * ms);
    pony_asio_event_setnsec(timer, ONE_DAY);

    if((std::chrono::steady_clock::now() - start) <
      std::chrono::milliseconds(400))
    {
      // The next notification must be the one of the second timer.
      asio_event_t* after = pony_asio_event_create(-1, ASIO_TIMER, 1000 * ms,
        false);
      require(after != nullptr, "could not create a timer event");
      await_notification(owner, after, ASIO_TIMER);
      pony_asio_event_unsubscribe(after);
      await_disposable(owner, after);
      pony_asio_event_destroy(after);

      pony_asio_event_unsubscribe(timer);
      await_disposable(owner, timer);
      pony_asio_event_destroy(timer);
      require(ponyint_asio_stop(), "could not stop ASIO");
    }

    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// A forged event has the same bytes as a live one, and its magic field points
// to itself. Only its absence from the owner's set marks it as not an event.
TEST_F(AsioOwnershipTest, AWellFormedForgedEventIsNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    ponyint_become(pony_ctx(), new_actor());

    asio_event_t* real = new_timer();
    require(real != nullptr, "could not create a timer event");

    // Every field holds the opposite of the answer for no event, so that a
    // function that reads the forged event gives a different answer.
    asio_event_t forged;
    memcpy(static_cast<void*>(&forged), real, sizeof(forged));
    forged.magic = &forged;
    forged.fd = 12345;
    memset(static_cast<void*>(&forged.atomic_flags), 0,
      sizeof(forged.atomic_flags));
    memset(static_cast<void*>(&forged.atomic_readable), 1,
      sizeof(forged.atomic_readable));
    memset(static_cast<void*>(&forged.atomic_writeable), 1,
      sizeof(forged.atomic_writeable));
    forged.disposed = true;

    asio_event_t before;
    memcpy(static_cast<void*>(&before), &forged, sizeof(forged));

    require_treated_as_no_event(&forged);
    require(memcmp(&before, &forged, sizeof(forged)) == 0,
      "a call wrote through the forged event");
    require(ponyint_asio_event_owned(real), "the owner lost its event");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST_F(AsioOwnershipTest, AnotherActorsEventIsNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    pony_actor_t* other = new_actor();

    ponyint_become(pony_ctx(), owner);
    asio_event_t* ev = new_timer();
    require(ev != nullptr, "could not create a timer event");

    ponyint_become(pony_ctx(), other);
    require_treated_as_no_event(ev);

    // The owner's event is untouched: it still unsubscribes and is disposed
    // of once.
    ponyint_become(pony_ctx(), owner);
    require(ponyint_asio_event_owned(ev), "the owner lost its event");
    require(pony_asio_event_nsec(ev) == ONE_DAY, "the timer was changed");

    // A request from the other actor that took effect would have unsubscribed
    // the event, and setnsec does nothing for an unsubscribed event.
    pony_asio_event_setnsec(ev, 2 * ONE_DAY);
    require(pony_asio_event_nsec(ev) == 2 * ONE_DAY,
      "the owner can't change its timer");
    pony_asio_event_unsubscribe(ev);
    require(ponyint_asio_start(), "could not start ASIO");
    await_disposable(owner, ev);
    pony_asio_event_destroy(ev);
    require(ponyint_asio_stop(), "could not stop ASIO");
    require(ponyint_actor_messageq_pop(&owner->q) == nullptr,
      "the owner got a second notification");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST_F(AsioOwnershipTest, ADestroyedEventIsNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);

    asio_event_t* ev = new_timer();
    require(ev != nullptr, "could not create a timer event");
    require(ponyint_actor_live_asio_events(owner) == 1,
      "the owner's count is not 1");

    pony_asio_event_unsubscribe(ev);
    require(ponyint_asio_start(), "could not start ASIO");
    await_disposable(owner, ev);
    pony_asio_event_destroy(ev);
    require(ponyint_actor_live_asio_events(owner) == 0,
      "the owner's count is not 0");

    require_treated_as_no_event(ev);
    require(ponyint_asio_stop(), "could not stop ASIO");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// After the owner asks to unsubscribe, its later requests for the event do
// nothing, so the event is disposed of once.
TEST_F(AsioOwnershipTest, RequestsAfterUnsubscribeDoNothing)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);

    asio_event_t* ev = new_timer();
    require(ev != nullptr, "could not create a timer event");

    // A timer is not a one-shot event, so there is nothing to rearm.
    pony_asio_event_resubscribe(ev);
    pony_asio_event_resubscribe_read(ev);
    pony_asio_event_resubscribe_write(ev);

    pony_asio_event_unsubscribe(ev);
    pony_asio_event_unsubscribe(ev);
    pony_asio_event_setnsec(ev, 1);
    pony_asio_event_resubscribe(ev);
    require(pony_asio_event_nsec(ev) == ONE_DAY,
      "setnsec changed an unsubscribed timer");

    require(ponyint_asio_start(), "could not start ASIO");
    await_disposable(owner, ev);
    pony_asio_event_destroy(ev);

    // Stopping joins the ASIO thread, so it has handled every request.
    require(ponyint_asio_stop(), "could not stop ASIO");
    require(ponyint_actor_messageq_pop(&owner->q) == nullptr,
      "the owner got a second notification");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// The ASIO thread handles the unsubscribe of a signal event, so the first
// request is still in its queue when the second call is made.
TEST_F(AsioOwnershipTest, ASecondUnsubscribeOfASignalEventDoesNothing)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);

    asio_event_t* ev = pony_asio_event_create(0, ASIO_SIGNAL, SIGTERM, false);
    require(ev != nullptr, "could not create a signal event");

    pony_asio_event_unsubscribe(ev);
    pony_asio_event_unsubscribe(ev);

    require(ponyint_asio_start(), "could not start ASIO");
    await_disposable(owner, ev);

    // Stopping joins the ASIO thread, so it has handled every request.
    require(ponyint_asio_stop(), "could not stop ASIO");
    require(ponyint_actor_messageq_pop(&owner->q) == nullptr,
      "the owner got a second notification");
    pony_asio_event_destroy(ev);
    require(ponyint_actor_live_asio_events(owner) == 0,
      "the owner's count is not 0");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// When the owner unsubscribes, its request waits in a queue for the ASIO
// thread. The event must outlive that request, so the owner can't destroy it
// until it has received the event's ASIO_DISPOSABLE notification.
#if defined(PONY_NDEBUG) && !defined(PONY_ALWAYS_ASSERT)
TEST_F(AsioOwnershipTest, DestroyBeforeTheNotificationLeavesTheEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);

    asio_event_t* ev = new_timer();
    require(ev != nullptr, "could not create a timer event");

    pony_asio_event_unsubscribe(ev);
    pony_asio_event_destroy(ev);
    require(ponyint_asio_event_owned(ev),
      "the event was destroyed before its notification");
    require(ponyint_actor_live_asio_events(owner) == 1,
      "the owner's count is not 1");

    require(ponyint_asio_start(), "could not start ASIO");
    await_disposable(owner, ev);
    pony_asio_event_destroy(ev);
    require(ponyint_actor_live_asio_events(owner) == 0,
      "the owner's count is not 0");

    // Only the message the runtime sent counts. An actor can send itself a
    // message with the same contents.
    asio_event_t* copied = new_timer();
    require(copied != nullptr, "could not create a timer event");
    pony_asio_event_unsubscribe(copied);
    asio_msg_t* self_sent = reinterpret_cast<asio_msg_t*>(
      pony_alloc_msg(POOL_INDEX(sizeof(asio_msg_t)), NOTIFY_ID));
    self_sent->event = copied;
    self_sent->flags = ASIO_DISPOSABLE;
    self_sent->arg = 0;
    ponyint_asio_event_received(owner, &self_sent->msg);
    pony_asio_event_destroy(copied);
    require(ponyint_asio_event_owned(copied),
      "the event was destroyed on a message the runtime did not send");
    await_disposable(owner, copied);
    pony_asio_event_destroy(copied);

    // A notification that is not the last one doesn't allow it either.
    asio_event_t* fired = pony_asio_event_create(-1, ASIO_TIMER, 1000000,
      false);
    require(fired != nullptr, "could not create a timer event");
    await_notification(owner, fired, ASIO_TIMER);
    pony_asio_event_destroy(fired);
    require(ponyint_asio_event_owned(fired),
      "the event was destroyed on a notification that was not its last");
    pony_asio_event_unsubscribe(fired);
    await_disposable(owner, fired);
    pony_asio_event_destroy(fired);

    require(ponyint_asio_stop(), "could not stop ASIO");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}
#else
TEST_F(AsioOwnershipTest, DestroyBeforeTheNotificationAsserts)
{
  ASSERT_DEATH(([] {
    init_runtime();
    ponyint_become(pony_ctx(), new_actor());

    asio_event_t* ev = new_timer();
    require(ev != nullptr, "could not create a timer event");

    pony_asio_event_unsubscribe(ev);
    pony_asio_event_destroy(ev);
    exit_child(0);
  }()), "pony_asio_event_destroy");
}
#endif

// The owner's thread records an event as disposed only for the message the
// runtime sent with the event's last notification, and only for an event the
// actor owns. Pony code can send an actor's _event_notify any event and
// flags it likes.
TEST_F(AsioOwnershipTest, OnlyTheReceivedLastNotificationDisposesAnEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    pony_actor_t* other = new_actor();

    ponyint_become(pony_ctx(), other);
    asio_event_t* foreign = new_timer();
    require(foreign != nullptr, "could not create a timer event");
    pony_asio_event_unsubscribe(foreign);

    ponyint_become(pony_ctx(), owner);
    asio_event_t* ev = new_timer();
    require(ev != nullptr, "could not create a timer event");
    pony_asio_event_unsubscribe(ev);
    require(ponyint_asio_start(), "could not start ASIO");

    // Take both last notifications off the queues without recording them.
    pony_msg_t* genuine = nullptr;
    pony_msg_t* foreign_genuine = nullptr;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while(((genuine == nullptr) || (foreign_genuine == nullptr)) &&
      (std::chrono::steady_clock::now() < deadline))
    {
      if(genuine == nullptr)
        genuine = ponyint_actor_messageq_pop(&owner->q);

      if(foreign_genuine == nullptr)
        foreign_genuine = ponyint_actor_messageq_pop(&other->q);

      std::this_thread::yield();
    }

    require((genuine != nullptr) && (foreign_genuine != nullptr),
      "timed out waiting for the last notifications");
    require(reinterpret_cast<asio_msg_t*>(genuine)->event == ev,
      "unexpected event");
    require(!ev->disposed, "the event is disposed before its owner got the "
      "notification");

    // A message with the same contents that the runtime did not send.
    asio_msg_t* copy = reinterpret_cast<asio_msg_t*>(
      pony_alloc_msg(POOL_INDEX(sizeof(asio_msg_t)), NOTIFY_ID));
    copy->event = ev;
    copy->flags = ASIO_DISPOSABLE;
    copy->arg = 0;
    ponyint_asio_event_received(owner, &copy->msg);
    require(!ev->disposed, "a message the runtime did not send disposed "
      "the event");

    // Messages for events the actor does not own: none, a forged one, and
    // another actor's, whose own last notification has been sent.
    asio_event_t forged;
    memcpy(static_cast<void*>(&forged), ev, sizeof(forged));
    forged.magic = &forged;
    asio_event_t before;
    memcpy(static_cast<void*>(&before), &forged, sizeof(forged));
    asio_event_t* unowned[] = {nullptr, &forged, foreign};

    for(asio_event_t* event : unowned)
    {
      copy->event = event;
      ponyint_asio_event_received(owner, &copy->msg);
    }

    require(memcmp(&before, &forged, sizeof(forged)) == 0,
      "a call wrote through the forged event");
    require(!foreign->disposed, "an actor disposed another actor's event");

    // Another actor's genuine message does not count for this actor either.
    ponyint_asio_event_received(owner, foreign_genuine);
    require(!foreign->disposed, "an actor disposed another actor's event");

    // A message shorter than a notification, with the same id.
    pony_msg_t* empty = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)),
      NOTIFY_ID);
    ponyint_asio_event_received(owner, empty);
    require(!ev->disposed, "a short message disposed the event");

    // The genuine message does.
    ponyint_asio_event_received(owner, genuine);
    require(ev->disposed, "the last notification did not dispose the event");
    pony_asio_event_destroy(ev);
    require(ponyint_actor_live_asio_events(owner) == 0,
      "the owner's count is not 0");

    ponyint_become(pony_ctx(), other);
    ponyint_asio_event_received(other, foreign_genuine);
    require(foreign->disposed,
      "the last notification did not dispose the event");
    pony_asio_event_destroy(foreign);

    require(ponyint_asio_stop(), "could not stop ASIO");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST_F(AsioOwnershipTest, DisposableAndDestroyedFlagsCreateNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);

    require(pony_asio_event_create(-1, ASIO_DISPOSABLE, 0, false) == nullptr,
      "an event was created with the flags of a disposed event");
    require(pony_asio_event_create(-1, ASIO_DESTROYED, 0, false) == nullptr,
      "an event was created with the flags of a destroyed event");
    require(ponyint_actor_live_asio_events(owner) == 0,
      "the owner's count is not 0");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST_F(AsioOwnershipTest, NoRunningActorCreatesNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);
    asio_event_t* ev = new_timer();
    require(ev != nullptr, "could not create a timer event");

    // This thread has a runtime context but runs no actor.
    ponyint_become(pony_ctx(), nullptr);
    require(new_timer() == nullptr, "an event was created with no actor");
    require_treated_as_no_event(ev);

    // A thread the runtime does not know has no context at all.
    std::thread([ev] {
      require(new_timer() == nullptr,
        "an event was created on an unregistered thread");
      require_treated_as_no_event(ev);
    }).join();

    ponyint_become(pony_ctx(), owner);
    require(ponyint_asio_event_owned(ev), "the owner lost its event");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST_F(AsioOwnershipTest, AnActorWithoutEventNotifyCreatesNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();

    ponyint_become(pony_ctx(),
      pony_create(pony_ctx(), unnotified_type(), false));

    require(new_timer() == nullptr,
      "an event was created for an actor with no _event_notify");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// An actor that is being destroyed is freed before a notification could
// reach it.
TEST_F(AsioOwnershipTest, AnActorBeingDestroyedCreatesNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);

    asio_event_t* ev = new_timer();
    require(ev != nullptr, "could not create a timer event");

    ponyint_actor_setpendingdestroy(owner);
    require(new_timer() == nullptr,
      "an event was created for an actor that is being destroyed");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// Once the ASIO system has stopped, nothing would dispose of a new event.
TEST_F(AsioOwnershipTest, AStoppedAsioSystemCreatesNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    ponyint_become(pony_ctx(), owner);

    require(ponyint_asio_start(), "could not start ASIO");
    require(ponyint_asio_stop(), "could not stop ASIO");
    require(new_timer() == nullptr,
      "an event was created after the ASIO system stopped");
    require(ponyint_actor_live_asio_events(owner) == 0,
      "the owner's count is not 0");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// The set keeps each of an actor's events apart from the others while events
// are added and removed.
TEST_F(AsioOwnershipTest, AnActorOwnsEachOfItsEvents)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    pony_actor_t* other = new_actor();
    ponyint_become(pony_ctx(), owner);

    const size_t count = 100;
    asio_event_t* events[count];

    for(size_t i = 0; i < count; i++)
    {
      events[i] = new_timer();
      require(events[i] != nullptr, "could not create a timer event");
    }

    require(ponyint_actor_live_asio_events(owner) == count,
      "the owner's count is not the number of events it created");

    ponyint_become(pony_ctx(), other);

    for(size_t i = 0; i < count; i++)
      require(!ponyint_asio_event_owned(events[i]),
        "another actor owns the event");

    ponyint_become(pony_ctx(), owner);

    for(size_t i = 0; i < count; i++)
      require(ponyint_asio_event_owned(events[i]),
        "the owner does not own its event");

    // Destroy every second event.
    for(size_t i = 0; i < count; i += 2)
      pony_asio_event_unsubscribe(events[i]);

    require(ponyint_asio_start(), "could not start ASIO");

    for(size_t i = 0; i < count; i += 2)
    {
      await_disposable(owner, events[i]);
      pony_asio_event_destroy(events[i]);
    }

    require(ponyint_actor_live_asio_events(owner) == (count / 2),
      "the owner's count is not the number of events it has left");

    for(size_t i = 0; i < count; i++)
      require(ponyint_asio_event_owned(events[i]) == ((i % 2) == 1),
        "the set does not hold exactly the events that are left");

    require(ponyint_asio_stop(), "could not stop ASIO");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// A one-shot socket event has something to rearm, so a rearm request reaches
// the backend unless the runtime stops it. A request that gets through for a
// forged event registers the socket for that event, and its next
// notification is then for an event the actor does not own.
TEST_F(AsioOwnershipTest, RearmRequestsReachOnlyAnOwnedSubscribedEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();
    pony_actor_t* owner = new_actor();
    pony_actor_t* other = new_actor();
    ponyint_become(pony_ctx(), owner);

    int fds[2];
    tcp_pair(fds);
    asio_event_t* ev = pony_asio_event_create(fds[0],
      ASIO_READ | ASIO_WRITE | ASIO_ONESHOT, 0, false);
    require(ev != nullptr, "could not create a one-shot socket event");
    Inbox inbox(owner, ev);

    // A connected socket can be written to, so the event fires at once.
    require(ponyint_asio_start(), "could not start ASIO");
    inbox.await_seen(ASIO_WRITE);

    // Another actor holds a copy of the event's bytes, in which both
    // directions are waiting to be rearmed.
    asio_event_t forged;
    memcpy(static_cast<void*>(&forged), ev, sizeof(forged));
    forged.magic = &forged;
    memset(static_cast<void*>(&forged.atomic_readable), 0,
      sizeof(forged.atomic_readable));
    memset(static_cast<void*>(&forged.atomic_writeable), 0,
      sizeof(forged.atomic_writeable));

    ponyint_become(pony_ctx(), other);
    pony_asio_event_resubscribe_write(&forged);
    pony_asio_event_resubscribe_read(&forged);
    pony_asio_event_resubscribe(&forged);
    ponyint_become(pony_ctx(), owner);

    // The socket can be written to and now has data to read, so whatever
    // it is registered for fires.
    send_byte(fds[1]);
    wait_readable(fds[0]);
    inbox.settle();

    // The owner's own request rearms the event in both directions.
    inbox.clear();
    pony_asio_event_set_readable(ev, false);
    pony_asio_event_set_writeable(ev, false);
    pony_asio_event_resubscribe(ev);
    inbox.await_seen(ASIO_READ | ASIO_WRITE);

    // After the owner unsubscribes, its requests to rearm do nothing: the
    // only notification left is the last one.
    inbox.clear();
    pony_asio_event_set_readable(ev, false);
    pony_asio_event_set_writeable(ev, false);
    pony_asio_event_unsubscribe(ev);
    pony_asio_event_resubscribe(ev);
    pony_asio_event_resubscribe_read(ev);
    pony_asio_event_resubscribe_write(ev);
    inbox.await_disposable(ev);

    // The event is destroyed after the wait, so that the wait's timer can't
    // get the event's address.
    inbox.settle();
    require(inbox.seen() == 0,
      "the event fired after its owner unsubscribed it");
    pony_asio_event_destroy(ev);

    require(ponyint_asio_stop(), "could not stop ASIO");
    require(ponyint_actor_messageq_pop(&owner->q) == nullptr,
      "the owner got another notification");
    require(ponyint_actor_messageq_pop(&other->q) == nullptr,
      "the other actor got a notification");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

#ifndef PLATFORM_IS_WINDOWS
namespace
{
  // The number that the next descriptor this process opens will get.
  int next_descriptor()
  {
    int fd = dup(2);
    require(fd >= 0, "could not duplicate a descriptor");
    close(fd);
    return fd;
  }

  bool descriptor_open(int fd)
  {
    return fcntl(fd, F_GETFD) != -1;
  }
}

// The listen functions open a socket and then create its event. When no event
// can be created, nothing else holds the socket, so they close it.
TEST_F(AsioOwnershipTest, ListenClosesItsSocketWhenItCreatesNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();

    ponyint_become(pony_ctx(),
      pony_create(pony_ctx(), unnotified_type(), false));

    // A socket that was left open keeps the descriptor it got.
    int next = next_descriptor();
    require(pony_os_listen_tcp4("127.0.0.1", "0") == nullptr,
      "listen created an event for an actor with no _event_notify");
    require(!descriptor_open(next), "listen left its socket open");
    require(pony_os_listen_udp4("127.0.0.1", "0") == nullptr,
      "bind created an event for an actor with no _event_notify");
    require(!descriptor_open(next), "bind left its socket open");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST_F(AsioOwnershipTest, ConnectClosesItsSocketWhenItCreatesNoEvent)
{
  ASSERT_EXIT(([] {
    init_runtime();

    // Something to connect to.
    struct sockaddr_in addr;
    loopback_listener(&addr);
    char port[16];
    snprintf(port, sizeof(port), "%u", (unsigned)ntohs(addr.sin_port));

    ponyint_become(pony_ctx(),
      pony_create(pony_ctx(), unnotified_type(), false));

    int next = next_descriptor();
    asio_event_t* events[4];
    require(pony_os_connect_tcp4("127.0.0.1", port, nullptr,
      ASIO_READ | ASIO_WRITE | ASIO_ONESHOT, events, 4) == 0,
      "connect created an event for an actor with no _event_notify");
    require(!descriptor_open(next), "connect left its socket open");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// The from address is an IPv6 literal, which is no address for the IPv4
// socket, so the lookup fails without a name server.
TEST_F(AsioOwnershipTest, ConnectClosesItsSocketWhenTheFromAddressIsUnusable)
{
  ASSERT_EXIT(([] {
    init_runtime();

    struct sockaddr_in addr;
    loopback_listener(&addr);
    char port[16];
    snprintf(port, sizeof(port), "%u", (unsigned)ntohs(addr.sin_port));

    ponyint_become(pony_ctx(), new_actor());

    int next = next_descriptor();
    asio_event_t* events[4];
    require(pony_os_connect_tcp4("127.0.0.1", port, "::1",
      ASIO_READ | ASIO_WRITE | ASIO_ONESHOT, events, 4) == 0,
      "connect created an event with a from address it can't use");
    require(!descriptor_open(next), "connect left its socket open");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}
#endif

#endif
