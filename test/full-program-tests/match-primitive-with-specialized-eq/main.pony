// With A as U8, the match calls the specialization of eq in P, which returns
// false. So the case P[A] doesn't take every P[A], and a value can go past it.
// P[U16] can't select that specialization, so the case P[U16] takes every one.
primitive P[A: Any val]
  fun eq(that: P[A]): Bool iftype A <: U8 => false
  fun eq(that: P[A]): Bool => this is that
  fun ne(that: P[A]): Bool => not eq(that)

// Each definition of eq compares the value with the primitive.
primitive Same[A: Any val]
  fun eq(that: Same[A]): Bool iftype A <: U8 => this is that
  fun eq(that: Same[A]): Bool => this is that
  fun ne(that: Same[A]): Bool => not eq(that)

// Shadow[U8] always selects the specialization, so the other definition doesn't
// count for it.
primitive Shadow[A: Any val]
  fun eq(that: Shadow[A]): Bool iftype A <: U8 => this is that
  fun eq(that: Shadow[A]): Bool => false
  fun ne(that: Shadow[A]): Bool => not eq(that)

// Like Same, and the definitions are provided.
trait val ComparesThis[A: Any val]
  fun eq(that: Any val): Bool iftype A <: U8 => this is that
  fun eq(that: Any val): Bool => this is that
  fun ne(that: Any val): Bool => not eq(that)

primitive Provided[A: Any val] is ComparesThis[A]

class val Q
  let s: String
  new val create(s': String) => s = s'

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    known(Q("known"))
    known(P[U8])
    generic[U16](P[U16])
    generic[U8](Q("generic"))
    generic[U8](P[U8])
    _env.out.print(not_selected(P[U16]))
    _env.out.print(not_selected(None))
    _env.out.print(always_selected(Shadow[U8]))
    _env.out.print(always_selected(None))
    _env.out.print(all_same[U8](Same[U8]))
    _env.out.print(all_same[U16](Same[U16]))
    _env.out.print(all_same[U16](None))
    _env.out.print(all_provided[U8](Provided[U8]))
    _env.out.print(all_provided[U16](None))
    _env.out.print("end")

  fun not_selected(x: (P[U16] | None)): String =>
    match \exhaustive\ x
    | P[U16] => "P"
    | None => "none"
    end

  fun always_selected(x: (Shadow[U8] | None)): String =>
    match \exhaustive\ x
    | Shadow[U8] => "shadow"
    | None => "none"
    end

  fun all_same[A: Any val](x: (Same[A] | None)): String =>
    match \exhaustive\ x
    | Same[A] => "same"
    | None => "none"
    end

  fun all_provided[A: Any val](x: (Provided[A] | None)): String =>
    match \exhaustive\ x
    | Provided[A] => "provided"
    | None => "none"
    end

  fun known(x: (P[U8] | Q)) =>
    match x
    | P[U8] => _env.out.print("P")
    | let q: Q => _env.out.print(q.s)
    end

  fun generic[A: Any val](x: (P[A] | Q)) =>
    match x
    | P[A] => _env.out.print("P")
    | let q: Q => _env.out.print(q.s)
    end
