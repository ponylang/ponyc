"""
Runs methods on the result of `.>` through `fun trn` and `fun iso` methods, with
type-parameter and viewpoint receivers. The exit code is the sum of what the
methods return.
"""
use @pony_exitcode[None](code: I32)

class Value
  let n: I32 = 8
  fun trn trn_method() => None
  fun iso iso_method() => None
  fun box get(): I32 => n
  fun tag get_tag(): I32 => 8

class Cell[A]
  var item: A
  new create(a: A) => item = consume a

primitive Chains[A: Value trn, I: Value iso]
  fun on_trn(x: A): I32 => (consume x).>trn_method().get()
  fun on_iso(x: I): I32 => (consume x).>trn_method().get()
  fun iso_method(x: I): I32 => (consume x).>iso_method().get_tag()
  fun on_viewpoint(x: iso->A): I32 => (consume x).>trn_method().get()
  fun on_field(c: Cell[A] trn): I32 => (consume c).item.>trn_method().get()

  fun captured(x: A): I32 =>
    {()(y = (consume x).>trn_method()): I32 => y.get() }()

  fun out_of_iftype[B: Value #any](x: A): I32 =>
    let y = iftype A <: B then (consume x).>trn_method() else None end
    match y
    | let v: Value box => v.get()
    else
      0
    end

actor Main
  new create(env: Env) =>
    let c = Chains[Value trn, Value iso]
    let sum =
      c.on_trn(recover Value end) +
      c.on_iso(recover Value end) +
      c.iso_method(recover Value end) +
      c.on_viewpoint(recover Value end) +
      c.on_field(recover Cell[Value trn](recover Value end) end) +
      c.captured(recover Value end) +
      c.out_of_iftype[Value trn](recover Value end)
    @pony_exitcode(sum)
