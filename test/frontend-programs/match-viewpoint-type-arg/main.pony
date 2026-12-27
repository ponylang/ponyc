// box->U8 val is U8 val, so with A and B both U8, the operand is a
// Pair[U8, U8] and so is the pattern.
class Pair[X, Y]

trait T
class C is T
class Foo

primitive P
  fun f[A: Any val, B: Any val](x: (Pair[A, box->A] | None)): String =>
    match x
    | let y: Pair[box->B, B] => "matched"
    else
      "no match"
    end

  fun trn_box[V: Foo #read](w: V->C trn): String =>
    match w
    | let y: T box => "trn_box"
    end

  fun iftype_val[V: Foo #read](w: V->C box): String =>
    iftype V <: Foo val then
      match w
      | let y: T val => "iftype_val"
      end
    else
      "skipped"
    end

  fun iftype_union[V: Foo #read](w: V->C ref): String =>
    iftype V <: (Foo ref | Foo val) then
      match w
      | let y: (T ref | T val) => "iftype_union"
      else
        "no match"
      end
    else
      "skipped"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8, U8](Pair[U8, U8]))
    env.out.print(P.trn_box[Foo ref](recover trn C end))
    env.out.print(P.trn_box[Foo val](recover val C end))
    env.out.print(P.trn_box[Foo box](C))
    env.out.print(P.iftype_val[Foo val](recover val C end))
    env.out.print(P.iftype_val[Foo box](C))
    env.out.print(P.iftype_union[Foo ref](C))
    env.out.print(P.iftype_union[Foo val](recover val C end))
