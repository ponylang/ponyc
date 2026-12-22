use "collections/persistent"

// Same is one type, but a union of two ways to write it. A method that is
// called with it has to name its types the way that the caller does. If it used
// one member of the union instead, the matches below would take the wrong arm.
primitive P1
primitive P2

class val W[Z: Any val]
  new val create() => None

class val H[Z: Any val]
  new val create() => None

class val Other
  new val create() => None

type Two[X: Any val, Y: Any val] is (X | Y)
type Same is Two[W[(P1 | P2)], W[(P2 | P1)]]

class val Maker
  let made: (H[Same] | Other)

  new val create() =>
    made = Other

  new val of[V: Any val](v: V) =>
    made = match H[V] | let h: H[Same] => h else Other end

primitive F
  fun make[V: Any val](): (H[V] | Other) =>
    H[V]

  fun is_v[V: Any val](x: (V | Other)): String =>
    match x
    | let v: V => "V"
    | let o: Other => "Other"
    end

actor Main
  new create(env: Env) =>
    env.out.print(
      match F.make[Same]()
      | let h: H[Same] => "H"
      | let o: Other => "Other"
      end)

    env.out.print(F.is_v[Same](W[(P1 | P2)]))
    env.out.print(F.is_v[Same](W[(P2 | P1)]))

    let is_v = F~is_v[Same]()
    env.out.print(is_v(W[(P2 | P1)]))

    env.out.print(
      match Maker.of[Same](W[(P1 | P2)]).made
      | let h: H[Same] => "H"
      | let o: Other => "Other"
      end)

    let mapped = Lists[U8]([1; 2]).map[Same]({(x) => W[(P1 | P2)] })
    env.out.print(
      match mapped
      | let c: Cons[Same] => "Cons"
      | let n: Nil[Same] => "Nil"
      end)
