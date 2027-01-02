use "lib:codegen-trace-additional"
use "lib:codegen-trace-gc-undecided-bare-lambda-with-one-trace-mode-additional"

use @codegentest_get_grow_fn[Two]()
use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// In each case, Main sends a tuple with a Foo. An Any iso or an Any trn matches
// the tuple too, or could hold another tuple of the same type, but no type that
// holds this tuple lets a match take an object out of it as mutable. So the
// send leaves the Foo in Main's object map as immutable.

class Foo
  let _name: String = "foo"

class Bar

class Baz

class Qux

// The program never makes one.
class NeverMade

class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

class TrnHold
  var x: (Any trn | (Any val, Any val))

  new create(x': Any iso) =>
    x = consume x'

class InterfaceForOtherTupleHold
  var x: ((Qux ref, Any iso) | (Baz ref, (Foo val, Bar ref)))

  new create(x': (Baz ref, (Foo val, Bar ref))) =>
    x = consume x'

actor Recv
  be iso_interface(x: (Any iso | (Any val, Any val))) => None

  be trn_interface(x: TrnHold iso) => None

  // No tuple type holds the tuple, only the two interfaces.
  be val_interface(x: (Any iso | Any val)) => None

  // The second tuple type has a mutable element, but it can't hold a Bar.
  be mutable_for_other_tuple(
    x: (Any iso | (Foo val, Bar val) | (Foo val, Baz iso)))
  =>
    None

  // The Any iso is only for a tuple that starts with a Qux.
  be interface_for_other_tuple(x: InterfaceForOtherTupleHold iso) => None

  // The compiler can't decide whether Two and Three are related, so it can't
  // decide whether the Any iso matches the tuples that Main sends. This
  // compiles because the Foo is immutable with each answer. A tuple with a U8
  // can't be an Any iso, so the (U8, Foo val) always comes from the last tuple
  // type. Without the NeverMade, the compiler couldn't tell whether the tuples
  // with a Foo first are one tuple, and that's an error.
  be undecided(
    x:
      ( (Three, Any iso)
      | (Three, (Foo val, Bar val))
      | (Two, (Foo val, (Bar val | NeverMade val)))
      | (Two, (U8, Foo val))
      | None ))
  =>
    None

actor Main
  new create(env: Env) =>
    // Makes the types that no sent tuple has reachable.
    Baz
    Qux

    let recv = Recv
    (let a: Any iso, let foo_a: USize) = tuple()
    recv.iso_interface(consume a)

    (let b: Any iso, let foo_b: USize) = tuple()
    recv.trn_interface(recover TrnHold(consume b) end)

    (let c: Any iso, let foo_c: USize) = tuple()
    recv.val_interface(consume c)

    (let d: Any iso, let foo_d: USize) = tuple()
    recv.mutable_for_other_tuple(consume d)

    let foo_e: Foo val = Foo
    recv.interface_for_other_tuple(
      recover InterfaceForOtherTupleHold((Baz, (foo_e, Bar))) end)

    // For a bare lambda in the program, the compiler reports an error, because
    // it has to know whether the lambda has each type. So this one comes from C
    // code.
    let foo_f: Foo val = Foo
    let bar_f: Bar val = Bar
    recv.undecided((@codegentest_get_grow_fn(), (foo_f, bar_f)))

    let foo_g: Foo val = Foo
    recv.undecided((@codegentest_get_grow_fn(), (U8(1), foo_g)))

    let map = @gc_local(this)

    if immutable(map, foo_a) and immutable(map, foo_b) and
      immutable(map, foo_c) and immutable(map, foo_d) and
      immutable(map, digestof foo_e) and immutable(map, digestof foo_f) and
      immutable(map, digestof foo_g)
    then
      env.exitcode(1)
    end

  fun tag tuple(): (Any iso^, USize) =>
    recover
      let foo: Foo ref = Foo
      let r: Any ref = (foo, Bar)
      (r, digestof foo)
    end

  fun immutable(map: Pointer[None], address: USize): Bool =>
    @objectmap_has_object(map, address) and
      @objectmap_is_immutable(map, address)
