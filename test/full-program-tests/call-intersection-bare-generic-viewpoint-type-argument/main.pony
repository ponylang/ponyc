// The type arguments of the calls are a view of an alias of A, which is an
// X tag. The bare method has to be compiled for them.
class X

trait TakesTag
  fun @f[B: X tag](): U32

trait Other
  fun g(): U32

class Both is (TakesTag & Other)
  fun @f[B: X tag](): U32 => 7
  fun g(): U32 => 0

class Calls
  fun val_view[A: X iso](both: (TakesTag & Other)): U32 =>
    both.f[val->A!]()

  fun this_view[A: X iso](both: (TakesTag & Other)): U32 =>
    both.f[this->A!]()

actor Main
  new create(env: Env) =>
    let calls: Calls val = recover Calls end
    env.out.print(calls.val_view[X iso](Both).string())
    env.out.print(calls.this_view[X iso](Both).string())
