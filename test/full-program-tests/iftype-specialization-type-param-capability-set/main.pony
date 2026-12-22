use @pony_exitcode[None](code: I32)

// A guard whose right side is a type parameter with a capability set covers a
// later guard only if it does for every capability in the set.

class C

// Z can be C ref, so A <: Z doesn't cover A <: C val.
class Read[Z: C #read, A: C #read]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: Z => 1
  fun f(): U8 iftype A <: C val => 2

// Z can be C iso, and Z! is then C tag, so A <: Z doesn't cover A <: Z!.
class Alias[Z: C #send, A: C #send]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: Z => 1
  fun f(): U8 iftype A <: Z! => 2

// Z and W can have different capabilities.
class Unrelated[Z: C #read, W: C #read, A: C #read]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: Z => 1
  fun f(): U8 iftype A <: W => 2

actor Main
  new create(env: Env) =>
    let results = [
      as (String, U8, U8):
      ("read ref val", Read[C ref, C val].f(), 2)
      ("read val val", Read[C val, C val].f(), 1)
      ("read ref box", Read[C ref, C box].f(), 3)
      ("alias iso tag", Alias[C iso, C tag].f(), 2)
      ("alias tag tag", Alias[C tag, C tag].f(), 1)
      ("alias iso val", Alias[C iso, C val].f(), 3)
      ("unrelated ref val val", Unrelated[C ref, C val, C val].f(), 2)
      ("unrelated val val val", Unrelated[C val, C val, C val].f(), 1)
      ("unrelated ref val box", Unrelated[C ref, C val, C box].f(), 3)
    ]

    for (name, got, expected) in results.values() do
      if got != expected then
        env.err.print(name + ": got " + got.string() + ", expected " +
          expected.string())
        @pony_exitcode(1)
      end
    end
