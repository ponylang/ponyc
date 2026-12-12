use @pony_exitcode[None](code: I32)

// Sending x unboxes it into got's tuple parameter, so the send traces the
// tuple, not the intersection.

actor Recv
  be got(t: (String val, USize)) =>
    @pony_exitcode(if (t._1 == "hello") and (t._2 == 7) then 0 else 3 end)

actor Main
  new create(env: Env) =>
    let t: (String val, USize) = ("hello", 7)
    let x: ((String val, USize) & Any val) = t
    @pony_exitcode(1)
    Recv.got(x)
