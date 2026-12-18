#ifndef TEST_ASIO_RECEIVE_H
#define TEST_ASIO_RECEIVE_H

#include <thread>

#include <actor/actor.h>
#include <actor/messageq.h>
#include <asio/event.h>

// Takes the next asio notification off an actor's queue for a test that does
// not run the actor. Like the runtime when it runs an actor, it records that
// the actor has received the message, which is what lets the actor destroy an
// event on its last notification. Returns NULL, after it yields the thread,
// when the queue is empty. Only for a queue that holds asio notifications.
inline pony_msg_t* asio_test_receive(pony_actor_t* actor)
{
  pony_msg_t* msg = ponyint_actor_messageq_pop(&actor->q);

  if(msg == nullptr)
  {
    std::this_thread::yield();
    return nullptr;
  }

  ponyint_asio_event_received(actor, msg);
  return msg;
}

#endif
