use "net"

actor Main is AsioEventNotify
  new create(env: Env) =>
    RuntimeAsio.create_event(1)

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) => None
