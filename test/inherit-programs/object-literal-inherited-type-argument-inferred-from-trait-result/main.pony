// Foo.f makes Cell(mk()) and sets it to None. f is written in Foo, where mk
// returns (U8 | None), so the cell is a Cell[(U8 | None)] even in an object
// literal whose mk returns U8. Expects "ok".
class Cell[A: Any val]
  var v: A
  new create(v': A) => v = v'
  fun ref set(v': A) => v = v'
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    let c = Cell(mk())
    c.set(None)
    "ok"
actor Main
  new create(env: Env) =>
    let o = object is Foo fun mk(): U8 => 3 end
    env.out.print(o.f())
