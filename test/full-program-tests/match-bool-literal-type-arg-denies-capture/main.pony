// An unsafe case with a Bool literal. The earlier cases take every value with
// that literal that the case could safely take. The values with the other
// literal are left, and the case can't match them.
class C
class D
primitive K
class Loose
  fun eq(that: (Any box | U8)): Bool => true

primitive P
  fun capture[A](x: ((A | C ref), Bool)): String =>
    match x
    | (let b: C box, true) => "box true"
    | (let r: (C ref | D ref), true) => "ref true"
    else
      "else"
    end

  fun two_cases[A](x: ((A | C ref), Bool, (D | K))): String =>
    match x
    | (let c: C tag, true, let d: D) => "D"
    | (let c: C tag, true, let k: K) => "K"
    | (let c: C ref, true, _) => "dead"
    else
      "else"
    end

  fun wider[A](x: ((A | C ref), Bool, U8)): String =>
    match x
    | (let c: C tag, false, let n: U8) => "false"
    | (let c: C ref, false, let n: (U8 | U16)) => "dead"
    else
      "else"
    end

  fun value[A](x: ((A | U8), Bool)): String =>
    match x
    | (let u: U8, true) => "u8 true"
    | (let a: C tag, true) => "tag true"
    | (Loose, true) => "loose true"
    else
      "else"
    end

  fun nested[A](x: (((A | C ref), Bool), U8)): String =>
    match x
    | ((let b: C box, true), let n: U8) => "nested box"
    | ((let r: (C ref | D ref), true), let n: U8) => "nested ref"
    else
      "else"
    end

  fun nested_value[A](x: (((A | U8), Bool), U8)): String =>
    match x
    | ((let u: U8, true), let n: U8) => "nested u8"
    | ((let a: C tag, true), let n: U8) => "nested tag"
    | ((Loose, true), let n: U8) => "nested loose"
    else
      "else"
    end

  fun other_size[A](x: (((A | C ref), Bool) | (C ref, Bool, U8))): String =>
    match x
    | (let b: C box, true) => "pair box"
    | (let r: (C ref | D ref), true) => "pair ref"
    else
      "else"
    end

  fun beside_trait[A](x: ((A | C ref), (Bool | U8 | Stringable val))): String =>
    match x
    | (let b: C box, true) => "beside box"
    | (let r: (C ref | D ref), true) => "beside ref"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.capture[D box]((C, true)))
    env.out.print(P.capture[D box]((D, true)))
    env.out.print(P.capture[D box]((C, false)))
    env.out.print(P.two_cases[C val]((C, true, D)))
    env.out.print(P.two_cases[C val]((C, true, K)))
    env.out.print(P.two_cases[C val]((C, false, K)))
    env.out.print(P.wider[C val]((C, false, 1)))
    env.out.print(P.wider[C val]((C, true, 1)))
    env.out.print(P.value[C tag]((U8(1), true)))
    env.out.print(P.value[C tag]((C, true)))
    env.out.print(P.value[C tag]((C, false)))
    env.out.print(P.nested[D box](((C, true), 1)))
    env.out.print(P.nested[D box](((D, true), 1)))
    env.out.print(P.nested[D box](((C, false), 1)))
    env.out.print(P.nested_value[C tag](((U8(1), true), 1)))
    env.out.print(P.nested_value[C tag](((C, true), 1)))
    env.out.print(P.nested_value[C tag](((C, false), 1)))
    env.out.print(P.other_size[D box]((C, true)))
    env.out.print(P.other_size[D box]((D, true)))
    env.out.print(P.other_size[D box]((C, true, 1)))
    env.out.print(P.beside_trait[D box]((C, true)))
    env.out.print(P.beside_trait[D box]((D, true)))
    env.out.print(P.beside_trait[D box]((C, "s")))
