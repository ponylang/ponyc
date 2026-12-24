// A type with a union of tuples as its type argument is the same type at run
// time as one with the tuple that the union is equivalent to: for a match, for
// `is`, and for the behaviours of an actor.

interface val I1
  fun f(a: U8): U8

interface val I2
  fun f(b: U8): U8

primitive P is (I1 & I2)
  fun f(x: U8): U8 => x

class Box[A: Any val]
  let a: A
  new create(a': A) => a = a'

primitive Single[A: Any val]

actor Cell[A: Any val]
  let _out: OutStream
  let _text: {(A): String} val

  new create(out: OutStream, text: {(A): String} val) =>
    _out = out
    _text = text

  be before(x: U64) => _out.print("before " + x.string())
  be put(x: A) => _out.print("put " + _text(x))
  be behind(x: U64) => _out.print("behind " + x.string())

type Union[X: Any val] is (X | (I1, U32))

primitive Make
  fun box_of[X: Any val](x: X): Box[Union[X]] => Box[Union[X]](x)

  fun nested[X: Any val](x: X): Any ref =>
    Box[(Union[X], U8)]((x, 1))

  fun cell[X: Any val](
    out: OutStream,
    text: {(Union[X]): String} val)
    : Cell[Union[X]]
  =>
    Cell[Union[X]](out, text)

  fun same_primitive[X: Any val](): Bool =>
    let x: Any val = Single[Union[X]]
    let y: Any val = Single[(I1, U32)]
    x is y

actor Main
  new create(env: Env) =>
    let b: Box[(I1, U32)] = Make.box_of[(I2, U32)]((P, 77))
    let v: (Box[(I1, U32)] | String) = b
    env.out.print(
      match v
      | let c: Box[(I1, U32)] => "box " + c.a._2.string()
      | let s: String => "string"
      end)

    let x: Any ref = b
    match x
    | let c: Box[(I1, U32)] => env.out.print("any " + c.a._2.string())
    else
      env.out.print("else")
    end

    match Make.nested[(I2, U32)]((P, 78))
    | let c: Box[((I1, U32), U8)] =>
      env.out.print("nested " + c.a._1._2.string())
    else
      env.out.print("else")
    end

    env.out.print(Make.same_primitive[(I2, U32)]().string())

    let cell: Cell[(I1, U32)] = Make.cell[(I2, U32)](env.out,
      {(t: Union[(I2, U32)]): String =>
        match t | (_, let n: U32) => n.string() end })
    cell.before(1)
    cell.put((P, 79))
    cell.behind(2)
