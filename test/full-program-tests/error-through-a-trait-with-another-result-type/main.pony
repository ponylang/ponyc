// The trait's methods return a tuple or a number by value. Except in `same`,
// that tuple or number, or one inside the tuple, is boxed in the results of
// `C`'s methods. After an error there is no box, so the forwarding method must
// not unbox the result. `same` returns the same type everywhere, so its
// forwarding method returns the result and the error flag as they are. The
// methods of `D` aren't partial, so their forwarding methods only add the error
// flag.
class val Foo

trait val T
  fun tuple(i: U8): (Any val, U8) ?
  fun nested(i: U8): ((Any val, U8), U8) ?
  fun number(i: U8): U64 box ?
  fun boxed_number(i: U8): (U64 box, Any val) ?
  fun same(p: (Foo, U8)): U8 ?

class val C is T
  fun tuple(i: U8): ((Foo, U8) | (String, U8)) ? =>
    match i
    | 0 => (Foo, 1)
    | 1 => ("s", 2)
    else
      error
    end

  fun nested(i: U8): (((Foo, U8) | (String, U8)), U8) ? =>
    match i
    | 0 => ((Foo, 3), 4)
    | 1 => (("s", 5), 6)
    else
      error
    end

  fun number(i: U8): (U64 ref | U64 val) ? =>
    if i < 2 then i.u64() + 7 else error end

  fun boxed_number(i: U8)
    : (((U64 ref | U64 val), Foo) | ((U64 ref | U64 val), String)) ?
  =>
    match i
    | 0 => (U64(13), Foo)
    | 1 => (U64(14), "s")
    else
      error
    end

  fun same(p: Any val): U8 ? =>
    match p
    | (let x: Foo, let i: U8) => if i < 2 then i + 16 else error end
    else
      99
    end

class val D is T
  fun tuple(i: U8): (Any val, U8) => (Foo, 9)
  fun nested(i: U8): ((Any val, U8), U8) => ((Foo, 10), 11)
  fun number(i: U8): U64 => 12
  fun boxed_number(i: U8): (U64 box, Any val) => (U64(15), Foo)
  fun same(p: (Foo, U8)): U8 => 18

actor Main
  new create(env: Env) =>
    let all: Array[T] = [C; D]

    for t in all.values() do
      for i in [as U8: 0; 1; 2].values() do
        env.out.print(try t.tuple(i)?._2.string() else "error" end)
        env.out.print(
          try
            ((_, let x), let y) = t.nested(i)?
            x.string() + " " + y.string()
          else
            "error"
          end)
        env.out.print(try t.number(i)?.string() else "error" end)
        env.out.print(try t.boxed_number(i)?._1.string() else "error" end)
        env.out.print(try t.same((Foo, i))?.string() else "error" end)
      end
    end
