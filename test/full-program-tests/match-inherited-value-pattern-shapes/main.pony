// A value pattern in an inherited body, in each place that a pattern can be: in
// a tuple or a sequence with one element, as the last expression of a sequence,
// deeper in a tuple, beside captures, and with a guard. The match tests for the
// U8 that the eq of T takes, and not for what the eq of C or P takes.

trait T
  fun one(x: (U8 | U16)): String =>
    match x
    | (this) => "eq"
    else "else" end
  fun seq(x: (U8 | U16)): String =>
    match x
    | (None; this) => "eq"
    else "else" end
  fun seq_in(x: ((U8 | U16), String)): String =>
    match x
    | ((None; this), "x") => "eq"
    else "else" end
  fun one_in(x: ((U8 | U16), String)): String =>
    match x
    | ((this), ("x")) => "eq"
    else "else" end
  fun deep(x: (String, ((U8 | U16), (U8 | U16)))): String =>
    match x
    | ("x", ((this), this)) => "eq"
    else "else" end
  fun mixed(x: ((U8 | U16), (U8 | U16))): String =>
    match x
    | (let a: U8, this) => "cap"
    | (this, let b: U16) => "eq and cap"
    | (_, this) => "dc"
    else "else" end
  fun behind_any(x: Any val): String =>
    match x
    | (this, this) => "pair"
    | this => "one"
    else "else" end
  fun guarded(x: (U8 | U16), g: Bool): String =>
    match x
    | this if g => "guard"
    | this => "eq"
    else "else" end
  fun eq(that: U8): Bool
class C is T
  new create() => None
  fun eq(that: (U8 | U16)): Bool => true
primitive P is T
  fun eq(that: Any box): Bool => true
actor Main
  new create(env: Env) =>
    for t in [as T box: C; P].values() do
      let s = recover String end
      s.append(t.one(U8(1)) + "," + t.one(U16(1)) + " | ")
      s.append(t.seq(U8(1)) + "," + t.seq(U16(1)) + " | ")
      s.append(t.seq_in((U8(1), "x")) + "," + t.seq_in((U16(1), "x")) + " | ")
      s.append(t.one_in((U8(1), "x")) + "," + t.one_in((U16(1), "x")) + " | ")
      s.append(t.deep(("x", (U8(1), U8(1)))) + "," + t.deep(("x", (U8(1), U16(1)))) + "," + t.deep(("x", (U16(1), U8(1)))) + " | ")
      s.append(t.mixed((U8(1), U8(1))) + "," + t.mixed((U8(1), U16(1))) + "," + t.mixed((U16(1), U8(1))) + "," + t.mixed((U16(1), U16(1))) + " | ")
      s.append(t.behind_any((U8(1), U8(1))) + "," + t.behind_any((U8(1), U16(1))) + "," + t.behind_any(U8(1)) + "," + t.behind_any(U16(1)) + "," + t.behind_any("a") + " | ")
      s.append(t.guarded(U8(1), true) + "," + t.guarded(U8(1), false) + "," + t.guarded(U16(1), true))
      env.out.print(consume s)
    end
