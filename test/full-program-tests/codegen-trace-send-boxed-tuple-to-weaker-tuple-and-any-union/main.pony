use @pony_exitcode[None](code: I32)

// Main sends a tuple boxed as (Foo iso, Bool), held as a
// ((Foo iso, Bool) | String), to its own ((Foo tag, Bool) | Any val)
// parameter. The send has to trace the tuple the way Main traces it when it
// receives it. If the send traces less, receiving the tuple finds objects the
// send didn't count, and the runtime aborts or corrupts reference counts.

class Bar
  var v: U64 = 42

class Foo
  var bar: Bar ref = Bar

actor Main
  var _u: ((Foo iso, Bool) | String) = "init"

  new create(env: Env) =>
    let f: Foo iso = recover iso Foo end
    _u = (consume f, true)
    recv(_u)

  be recv(m: ((Foo tag, Bool) | Any val)) =>
    @pony_exitcode(1)
