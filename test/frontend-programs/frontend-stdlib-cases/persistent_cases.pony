use "collections/persistent"

primitive SC03P1
primitive SC03P2

class val SC03W[Z: Any val]
  new val create() => None

class val SC03H[Z: Any val]
  new val create() => None

class val SC03Other
  new val create() => None

type SC03Two[X: Any val, Y: Any val] is (X | Y)
type SC03Same is SC03Two[SC03W[(SC03P1 | SC03P2)], SC03W[(SC03P2 | SC03P1)]]

class val SC03Maker
  let made: (SC03H[SC03Same] | SC03Other)

  new val create() =>
    made = SC03Other

  new val of[V: Any val](v: V) =>
    made = match SC03H[V] | let h: SC03H[SC03Same] => h else SC03Other end

primitive SC03F
  fun make[V: Any val](): (SC03H[V] | SC03Other) =>
    SC03H[V]

  fun is_v[V: Any val](x: (V | SC03Other)): String =>
    match x
    | let v: V => "V"
    | let o: SC03Other => "Other"
    end

primitive SC03Run
  fun apply(out: _SyncOut) =>
    out.push("generic-call-keeps-union-of-one-type-as-argument",
      match SC03F.make[SC03Same]()
      | let h: SC03H[SC03Same] => "H"
      | let o: SC03Other => "Other"
      end)

    out.push("generic-call-keeps-union-of-one-type-as-argument", SC03F.is_v[SC03Same](SC03W[(SC03P1 | SC03P2)]))
    out.push("generic-call-keeps-union-of-one-type-as-argument", SC03F.is_v[SC03Same](SC03W[(SC03P2 | SC03P1)]))

    let is_v = SC03F~is_v[SC03Same]()
    out.push("generic-call-keeps-union-of-one-type-as-argument", is_v(SC03W[(SC03P2 | SC03P1)]))

    out.push("generic-call-keeps-union-of-one-type-as-argument",
      match SC03Maker.of[SC03Same](SC03W[(SC03P1 | SC03P2)]).made
      | let h: SC03H[SC03Same] => "H"
      | let o: SC03Other => "Other"
      end)

    let mapped = Lists[U8]([1; 2]).map[SC03Same]({(x) => SC03W[(SC03P1 | SC03P2)] })
    out.push("generic-call-keeps-union-of-one-type-as-argument",
      match mapped
      | let c: Cons[SC03Same] => "Cons"
      | let n: Nil[SC03Same] => "Nil"
      end)

trait val SC04Bar
  fun bar(): String

class val SC04Baz is SC04Bar
  new val create() => None
  fun bar(): String => "baz"

class val SC04C1
  new val create() => None

primitive SC04P
  fun f[A: Any val](a: A): String =>
    iftype A <: SC04Bar val then
      let v = Vec[A].push(a)
      let k = {()(vv = v): USize => vv.size()} val
      let n = v~size()
      k().string() + n().string()
    else
      "no"
    end

primitive SC04Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-capture-of-a-generic-value-in-a-branch", SC04P.f[SC04Baz](SC04Baz))
    out.push("iftype-capture-of-a-generic-value-in-a-branch", SC04P.f[SC04C1](SC04C1))
