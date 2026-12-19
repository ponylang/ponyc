// `let a: T = a.create(...)` constructs a T and does not read `a`. This must
// hold when T is an alias of an alias of a class. See ponylang/ponyc#5195.

use @pony_exitcode[None](code: I32)

class Foo
  let _v: U64

  new create(v: U64) =>
    _v = v

  fun value(): U64 =>
    _v

type _FooAlias is Foo
type _ChainedFoo is _FooAlias

actor Main
  new create(env: Env) =>
    let a: _ChainedFoo = a.create(42)
    if a.value() == 42 then
      @pony_exitcode(1)
    end
