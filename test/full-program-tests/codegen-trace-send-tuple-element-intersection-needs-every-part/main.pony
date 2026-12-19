use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// c is a C, which is a T1 and a U but not a T2, so a tuple element of type
// (T1 ref & T2 ref) doesn't hold it. Main sends Holds whose fields hold:
// - (c, 1) as a (((T1 ref & T2 ref), U32) | (U tag, U32) | None). Only the
//   (U tag, U32) member holds the value, so c is traced as opaque: the send
//   leaves c in Main's object map as not immutable, without c's field.
// - (another C, foo) as a
//   (((T1 ref & T2 ref), Foo ref) | (U tag, Foo val) | None). Only the
//   (U tag, Foo val) member holds the value, so foo is held only as Foo val
//   and is traced as immutable: the send leaves foo in Main's object map as
//   immutable. Through the first member, foo would be held as Foo ref too and
//   traced as mutable.

trait T1
trait T2
trait U

class D

class C is (T1 & U)
  var d: D = D

class Foo

type H is (((T1 ref & T2 ref), U32) | (U tag, U32) | None)

type HFoo is (((T1 ref & T2 ref), Foo ref) | (U tag, Foo val) | None)

class Hold
  var x: H

  new create(x': H) =>
    x = consume x'

class HoldFoo
  var x: HFoo

  new create(x': HFoo) =>
    x = consume x'

actor Recv
  be take(h: Hold iso) => None

  be take_foo(h: HoldFoo iso) => None

actor Main
  new create(env: Env) =>
    (let h: Hold iso, let c: USize, let cd: USize) = recover
      let c': C ref = C
      (Hold((c', U32(1))), digestof c', digestof c'.d)
    end
    Recv.take(consume h)
    let map = @gc_local(this)
    let c_opaque = @objectmap_has_object(map, c) and
      not @objectmap_is_immutable(map, c) and
      not @objectmap_has_object(map, cd)

    let foo: Foo val = recover val Foo end
    let h2: HoldFoo iso = recover HoldFoo((C, foo)) end
    Recv.take_foo(consume h2)
    let foo_immutable = @objectmap_has_object(map, digestof foo) and
      @objectmap_is_immutable(map, digestof foo)

    if c_opaque and foo_immutable then
      env.exitcode(1)
    end
