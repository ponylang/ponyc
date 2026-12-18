// pony_asio_event_setnsec returns nothing. A program that declares it that way
// and also uses the time package must compile: the compiler rejects two
// declarations of one FFI function when one has a result and the other has
// none.

use "time"

use @pony_asio_event_setnsec[None](event: AsioEventID, nsec: U64)

actor Main
  new create(env: Env) =>
    // The time package's declaration is checked only if the program reaches
    // the Timers actor.
    Timers.dispose()
    // The runtime ignores an event ID that the actor doesn't own.
    @pony_asio_event_setnsec(AsioEvent.none(), 1)
