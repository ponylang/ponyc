// The two members of each operand differ only in the type argument of a
// struct. A struct's memory holds no type descriptor, but the boxed tuple's
// descriptor holds the struct's, so match and as can tell the two apart.
struct val Box[A: Any val]
  let v: A
  new val create(v': A) => v = v'

struct Counter[A]
  var n: U64 = 7

type Tagged is (Counter[U8] tag, U8)
type Writable is (Counter[U16] ref, U8)

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    by_match((Box[U64](42), 1))
    by_match((Box[String]("text"), 2))
    by_as((Box[U64](42), 1))
    by_as((Box[String]("text"), 2))

    let mine: Counter[U8] ref = Counter[U8]
    let shared: Counter[U8] tag = mine
    write((shared, 1))
    _env.out.print("the tagged counter holds " + mine.n.string())
    write((Counter[U16], 2))

  fun by_match(x: ((Box[U64] val, U8) | (Box[String] val, U8))) =>
    match x
    | (let s: Box[String] val, let n: U8) =>
      _env.out.print("match: String " + s.v)
    | (let u: Box[U64] val, let n: U8) =>
      _env.out.print("match: U64 " + u.v.string())
    end

  fun by_as(x: ((Box[U64] val, U8) | (Box[String] val, U8))) =>
    try
      (let s: Box[String] val, let n: U8) = x as (Box[String] val, U8)
      _env.out.print("as: String " + s.v)
    else
      _env.out.print("as: not a String")
    end

  fun write(x: (Tagged | Writable)) =>
    match x
    | (let c: Counter[U16] ref, let n: U8) =>
      c.n = 9
      _env.out.print("wrote " + c.n.string())
    else
      _env.out.print("not writable")
    end
