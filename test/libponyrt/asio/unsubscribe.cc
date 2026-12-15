#include <platform.h>
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>

#include <actor/actor.h>
#include <actor/messageq.h>
#include <asio/asio.h>
#include <asio/event.h>

#if defined(ASIO_USE_EPOLL) && defined(GTEST_HAS_DEATH_TEST)

#include <fcntl.h>
#include <unistd.h>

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

  bool descriptor_open(int fd)
  {
    return fcntl(fd, F_GETFD) != -1;
  }

  const uint32_t NOTIFY_ID = 100;

  char* behavior_name(uint32_t id)
  {
    (void)id;
    static char name[] = "unsubscribe_probe";
    return name;
  }

  // Starts the runtime without starting the ASIO thread, and returns an actor
  // to own the test's events. Until ponyint_asio_start runs, nothing handles
  // the backend's requests.
  pony_actor_t* init_owner()
  {
    char program[] = "asio-unsubscribe-test";
    char maxthreads[] = "--ponymaxthreads";
    char one[] = "1";
    char* argv[] = {program, maxthreads, one, nullptr};
    pony_init(3, argv);

    static char name[] = "AsioUnsubscribeProbe";
    static _pony_type_t type{};
    type.size = sizeof(pony_actor_t);
    type.name = name;
    type.get_behavior_name = behavior_name;
    type.event_notify = NOTIFY_ID;
    pony_actor_t* owner = pony_create(pony_ctx(), &type, false);
    ponyint_become(pony_ctx(), owner);
    return owner;
  }

  // Fails the child on any other message, or after 10 seconds.
  void await_disposable(pony_actor_t* owner, asio_event_t* ev)
  {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while(std::chrono::steady_clock::now() < deadline)
    {
      pony_msg_t* msg = ponyint_actor_messageq_pop(&owner->q);

      if(msg == nullptr)
        continue;

      asio_msg_t* notification = reinterpret_cast<asio_msg_t*>(msg);
      require(msg->id == NOTIFY_ID, "unexpected message id");
      require(notification->event == ev, "unexpected event");
      require(notification->flags == ASIO_DISPOSABLE,
        "expected ASIO_DISPOSABLE");
      return;
    }

    require(false, "timed out waiting for ASIO_DISPOSABLE");
  }

  // Fails the child on any other message, or after 10 seconds.
  void await_read(pony_actor_t* owner, asio_event_t* ev)
  {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while(std::chrono::steady_clock::now() < deadline)
    {
      pony_msg_t* msg = ponyint_actor_messageq_pop(&owner->q);

      if(msg == nullptr)
        continue;

      asio_msg_t* notification = reinterpret_cast<asio_msg_t*>(msg);
      require(msg->id == NOTIFY_ID, "unexpected message id");
      require(notification->event == ev, "unexpected event");
      require(notification->flags == ASIO_READ, "expected ASIO_READ");
      return;
    }

    require(false, "timed out waiting for ASIO_READ");
  }

  void write_byte(int fd)
  {
    char byte = 'x';
    require(write(fd, &byte, 1) == 1, "could not write to the pipe");
  }

  void read_byte(int fd)
  {
    char byte;
    require(read(fd, &byte, 1) == 1, "could not read from the pipe");
  }

  class AsioUnsubscribeTest : public testing::Test
  {
  protected:
    void SetUp() override
    {
#if defined(USE_SYSTEMATIC_TESTING)
      GTEST_SKIP() << "Systematic testing creates no ASIO backend";
#else
      testing::FLAGS_gtest_death_test_style = "threadsafe";
#endif
    }
  };
}

// The ASIO thread can still read a timer's fd for an expiry in the batch it is
// handling when the owner unsubscribes. Unsubscribe leaves the fd open, and
// the ASIO thread closes it before it sends ASIO_DISPOSABLE.
TEST_F(AsioUnsubscribeTest, TheAsioThreadClosesATimersDescriptor)
{
  ASSERT_EXIT(([] {
    pony_actor_t* owner = init_owner();

    asio_event_t* ev = pony_asio_event_create(owner, -1, ASIO_TIMER,
      UINT64_C(86400000000000), false);
    require(ev != nullptr, "could not create a timer event");
    int fd = pony_asio_event_fd(ev);
    require(fd != -1, "the timer has no descriptor");

    pony_asio_event_unsubscribe(ev);
    require(descriptor_open(fd), "unsubscribe closed the timer's descriptor");

    require(ponyint_asio_start(), "could not start ASIO");
    await_disposable(owner, ev);
    require(!descriptor_open(fd),
      "the timer's descriptor is open after ASIO_DISPOSABLE");
    require(pony_asio_event_fd(ev) == -1, "the event still has a descriptor");

    pony_asio_event_destroy(ev);
    require(ponyint_asio_stop(), "could not stop ASIO");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

// The owner of a descriptor event closes the descriptor itself after it
// unsubscribes, so the ASIO thread leaves the descriptor alone.
TEST_F(AsioUnsubscribeTest, TheAsioThreadLeavesAReadEventsDescriptorOpen)
{
  ASSERT_EXIT(([] {
    pony_actor_t* owner = init_owner();

    int fds[2];
    require(pipe(fds) == 0, "could not create a pipe");

    asio_event_t* ev = pony_asio_event_create(owner, fds[0], ASIO_READ, 0,
      false);
    require(ev != nullptr, "could not create a read event");

    pony_asio_event_unsubscribe(ev);
    require(ponyint_asio_start(), "could not start ASIO");
    await_disposable(owner, ev);
    require(descriptor_open(fds[0]),
      "the ASIO thread closed the read event's descriptor");
    require(pony_asio_event_fd(ev) == fds[0],
      "the read event's descriptor changed");

    pony_asio_event_destroy(ev);
    require(ponyint_asio_stop(), "could not stop ASIO");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}


// For a read event that is not one-shot, the ASIO thread sets the event's
// readable flag on each new edge, and the owner can clear the flag at any
// time. Nothing else orders those two writes.
TEST_F(AsioUnsubscribeTest, TheOwnerAndTheAsioThreadBothWriteReadable)
{
  ASSERT_EXIT(([] {
    pony_actor_t* owner = init_owner();

    int fds[2];
    require(pipe(fds) == 0, "could not create a pipe");

    asio_event_t* ev = pony_asio_event_create(owner, fds[0], ASIO_READ, 0,
      false);
    require(ev != nullptr, "could not create a read event");
    require(ponyint_asio_start(), "could not start ASIO");

    write_byte(fds[1]);
    await_read(owner, ev);
    read_byte(fds[0]);

    pony_asio_event_set_readable(ev, false);
    write_byte(fds[1]);
    await_read(owner, ev);
    require(pony_asio_event_get_readable(ev),
      "the ASIO thread did not set readable for the second edge");
    read_byte(fds[0]);

    pony_asio_event_unsubscribe(ev);
    await_disposable(owner, ev);
    pony_asio_event_destroy(ev);
    close(fds[0]);
    close(fds[1]);
    require(ponyint_asio_stop(), "could not stop ASIO");
    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

#endif
