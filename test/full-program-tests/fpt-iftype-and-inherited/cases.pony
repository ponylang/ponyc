primitive II01P
  fun f[A: Stringable val](a: A): String =>
    var w = while true do
      iftype A <: U8 then break a else break "s" end
    else
      "s"
    end
    w = U8(200)
    match w
    | let s: String => "string: " + s
    else
      "other"
    end

primitive II01Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-break-value-from-a-branch", II01P.f[String]("a"))

interface II02I
  fun box n_ii02(): U8

class II02C
  fun box n_ii02(): U8 => 1

primitive II02P
  fun different[X: Any #any](): Bool =>
    iftype X <: (II02C #read & II02I box) then true else false end

  fun same[X: Any #any](): Bool =>
    iftype X <: (II02C val & II02I val) then true else false end

class II02G[X: Any #any]
  fun met(): Bool => false
  fun met(): Bool iftype X <: (II02C #read & II02I box) => true

primitive II02Run
  fun apply(out: _SyncOut) =>
    let ok =
      (not II02P.different[II02C val]()) and II02P.same[II02C val]() and (not II02G[II02C val].met())
    out.exit("iftype-condition-exact-member-capability", if ok then 1 else 0 end)

class II03W[X]

interface II03LoopI
  fun f_ii03(): II03LoopI

interface II03Has
  fun has_ii03(): U8

interface II03Lacks
  fun lacks_ii03(): U8

class II03GrowBare[X]
  fun f_ii03(): II03GrowBare[II03W[X]] => II03GrowBare[II03W[X]]
  fun has_ii03(): U8 => 1

primitive II03Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-condition-that-one-clause-decides", "and, second is false: " + and_second[II03GrowBare[U8]]())
    out.push("iftype-condition-that-one-clause-decides", "and, first is false: " + and_first[II03GrowBare[U8]]())
    out.push("iftype-condition-that-one-clause-decides", "or, second is true: " + or_second[II03GrowBare[U8]]())
    out.push("iftype-condition-that-one-clause-decides", "or, first is true: " + or_first[II03GrowBare[U8]]())

  fun and_second[A](): String iftype A <: II03LoopI and A <: II03Lacks => "holds"
  fun and_second[A](): String => "doesn't hold"
  fun and_first[A](): String iftype A <: II03Lacks and A <: II03LoopI => "holds"
  fun and_first[A](): String => "doesn't hold"
  fun or_second[A](): String iftype A <: II03LoopI or A <: II03Has => "holds"
  fun or_second[A](): String => "doesn't hold"
  fun or_first[A](): String iftype A <: II03Has or A <: II03LoopI => "holds"
  fun or_first[A](): String => "doesn't hold"

class II04C

primitive II04Which
  fun apply[A: II04C #any*](): String =>
    let a =
      iftype A <: II04C iso then "iso"
      elseif A <: II04C iso^ then "iso^"
      elseif A <: II04C trn then "trn"
      elseif A <: II04C trn^ then "trn^"
      else "other" end
    let aliased =
      iftype A! <: II04C iso then "iso"
      elseif A! <: II04C iso^ then "iso^"
      elseif A! <: II04C trn then "trn"
      elseif A! <: II04C trn^ then "trn^"
      else "other" end
    let ephemeral =
      iftype A^ <: II04C iso then "iso"
      elseif A^ <: II04C iso^ then "iso^"
      elseif A^ <: II04C trn then "trn"
      elseif A^ <: II04C trn^ then "trn^"
      else "other" end
    a + " " + aliased + " " + ephemeral

primitive II04Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-condition-with-ephemeral-type-arg", II04Which[II04C iso]())
    out.push("iftype-condition-with-ephemeral-type-arg", II04Which[II04C iso^]())
    out.push("iftype-condition-with-ephemeral-type-arg", II04Which[II04C trn]())
    out.push("iftype-condition-with-ephemeral-type-arg", II04Which[II04C trn^]())
    out.push("iftype-condition-with-ephemeral-type-arg", II04Which[II04C ref]())
    out.push("iftype-condition-with-ephemeral-type-arg", II04Which[II04C val]())
    out.push("iftype-condition-with-ephemeral-type-arg", II04Which[II04C tag]())

primitive II05P
  fun g[A: (U8 | String)](a: A,
    s: (A | None) = iftype A <: U8 then U8(7) else None end): String
  =>
    match s
    | None => "none"
    else
      "some"
    end

primitive II05Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-default-argument-fits-per-branch", II05P.g[U8](1))
    out.push("iftype-default-argument-fits-per-branch", II05P.g[String]("s"))

primitive II06F[A: (U8 | U16)]
  fun apply(a: A): String =>
    (iftype A <: U8 then a else 250 + 10 end).string()

primitive II06G
  fun f[A: (U8 | U16)](a: A): String =>
    let y = iftype A <: U16 then a else 300 end
    y.string()

primitive II06Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-else-literal-has-the-then-branch-type", II06F[U8](3))
    out.push("iftype-else-literal-has-the-then-branch-type", II06F[U16](3))
    out.push("iftype-else-literal-has-the-then-branch-type", II06G.f[U16](3))
    out.push("iftype-else-literal-has-the-then-branch-type", II06G.f[U8](3))

interface val II07Grow1[A]
  fun f_ii07(): II07Grow1[Array[A]]

interface val II07Grow2[A]
  fun f_ii07(): II07Grow2[Array[A]]

primitive II07P[A: Any #any]
  fun f_ii07(): U8 => 1
  fun f_ii07(): U8 iftype A <: Array[II07Grow1[U8]] ref => 2
  fun f_ii07(): U8 iftype A <: Array[II07Grow2[U8]] val => 3

primitive II07Q[A: Any #any]
  fun f_ii07(): U8 => 4
  fun f_ii07(): U8 iftype A <: Array[Array[II07Grow1[U8]] val] val => 5
  fun f_ii07(): U8 iftype A <: Array[Array[II07Grow2[U8]] box] val => 6

primitive II07Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-guards-that-only-the-capability-tells-apart", II07P[U8].f_ii07().string())
    out.push("iftype-guards-that-only-the-capability-tells-apart", II07P[Array[II07Grow1[U8]] ref].f_ii07().string())
    out.push("iftype-guards-that-only-the-capability-tells-apart", II07P[Array[II07Grow2[U8]] val].f_ii07().string())
    out.push("iftype-guards-that-only-the-capability-tells-apart", II07Q[U8].f_ii07().string())
    out.push("iftype-guards-that-only-the-capability-tells-apart", II07Q[Array[Array[II07Grow1[U8]] val] val].f_ii07().string())
    out.push("iftype-guards-that-only-the-capability-tells-apart", II07Q[Array[Array[II07Grow2[U8]] box] val].f_ii07().string())

class II08Cell[A: Any #any*]

interface val II08I
  fun f_ii08(x: U8 = 1): U8

interface val II08I2
  fun f_ii08(x: U8 = 2): U8

interface val II08G[B: Any val]
  fun f_ii08(x: U8 = iftype B <: U8 then 1 else 2 end): U8

trait val II08J
  fun f_ii08(x: U8): U8

trait val II08T[A: Any #any*] is II08J
  fun f_ii08(x: U8): U8
  fun f_ii08(x: U8 = 7): U8 iftype A <: II08Cell[String iso] ref

class val II08K1 is II08T[II08Cell[String iso] ref]
  new val create() => None
  fun f_ii08(x: U8 = 5): U8 => x + 10

class val II08K2 is II08T[II08Cell[String iso^] ref]
  new val create() => None
  fun f_ii08(x: U8): U8 => x + 20

type II08T1 is II08T[II08Cell[String iso] ref] val
type II08T2 is II08T[II08Cell[String iso^] ref] val

class val II08I3 is (II08I & II08J)
  new val create() => None
  fun f_ii08(x: U8 = 3): U8 => x + 100

class val II08I4 is (II08I & II08J)
  new val create() => None
  fun f_ii08(x: U8 = 4): U8 => x + 100

interface val II08Has
  fun get_ii08(): II08I val

trait val II08HasJ
  fun get_ii08(): II08J val

trait val II08W[A: Any #any*] is II08HasJ
  fun get_ii08(): II08T[A] val

class val II08W1 is II08W[II08Cell[String iso] ref]
  new val create() => None
  fun get_ii08(): II08T1 => II08K1

class val II08W2 is II08W[II08Cell[String iso^] ref]
  new val create() => None
  fun get_ii08(): II08T2 => II08K2

class II08Holder[A: Any #any*]
  new create() => None
  fun apply(x: II08T[II08Cell[A] ref] val): U8 => II08P.in_iftype[II08T[II08Cell[A] ref] val](x)

class II08Matcher[X: II08J val]
  new create() => None

  fun apply(x: X): U8 =>
    iftype X <: II08I val then
      let u: (II08I val | Array[U8] val) = x

      match u
      | let i: II08I val => i.f_ii08()
      | let a: Array[U8] val => a.size().u8()
      end
    else
      0
    end

primitive II08P
  fun in_iftype[X: II08J val](x: X): U8 =>
    iftype X <: II08I val then
      let i: II08I val = x
      i.f_ii08()
    else
      0
    end

  fun with_argument[X: II08J val](x: X): U8 =>
    iftype X <: II08I val then
      let i: II08I val = x
      i.f_ii08(3)
    else
      0
    end

  fun second_interface[X: II08J val](x: X): U8 =>
    iftype X <: II08I2 val then
      let i: II08I2 val = x
      i.f_ii08()
    else
      0
    end

  fun generic_interface[X: II08J val](x: X): U8 =>
    iftype X <: II08G[U16] val then
      let i: II08G[U16] val = x
      i.f_ii08()
    else
      0
    end

  fun in_tuple[X: II08J val, Y: II08J val](x: X): U8 =>
    iftype (X, Y) <: (II08I val, II08J val) then
      let i: II08I val = x
      i.f_ii08()
    else
      0
    end

  fun guarded[X: II08J val](x: X): U8 => 0
  fun guarded[X: II08J val](x: X): U8 iftype X <: II08I val =>
    let i: II08I val = x
    i.f_ii08()

  fun matched[X: II08J val](x: X): U8 =>
    match x
    | let i: II08I val => i.f_ii08()
    else
      0
    end

  fun intersection[X: II08J val](x: X): U8 =>
    match x
    | let i: (II08J val & II08I val) => i.f_ii08()
    else
      0
    end

  fun type_argument[A: Any #any*](x: II08T[A] val): U8 =>
    iftype A <: II08Cell[String iso] ref then
      let i: II08I val = x
      i.f_ii08()
    else
      0
    end

  fun tuple_in_union[X: II08J val](x: ((X, U8) | (II08K1, II08K1))): U8 =>
    iftype X <: II08I val then
      let i: ((II08I val, U8) | (II08K1, II08K1)) = x
      let t: (II08I val, (U8 | II08K1)) = i
      t._1.f_ii08()
    else
      0
    end

  fun result[X: II08HasJ val](x: X): U8 =>
    iftype X <: II08Has val then
      let h: II08Has val = x
      h.get_ii08().f_ii08()
    else
      0
    end

class II08Main
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    print("iftype", II08P.in_iftype[II08T2](II08K2), II08P.in_iftype[II08T1](II08K1))
    print("argument", II08P.with_argument[II08T2](II08K2), II08P.with_argument[II08T1](II08K1))
    print("second interface", II08P.second_interface[II08T2](II08K2),
      II08P.second_interface[II08T1](II08K1))
    print("generic interface", II08P.generic_interface[II08T2](II08K2),
      II08P.generic_interface[II08T1](II08K1))
    print("tuple", II08P.in_tuple[II08T2, II08T2](II08K2), II08P.in_tuple[II08T1, II08T1](II08K1))
    print("guard", II08P.guarded[II08T2](II08K2), II08P.guarded[II08T1](II08K1))
    print("match", II08P.matched[II08T2](II08K2), II08P.matched[II08T1](II08K1))
    print("intersection", II08P.intersection[II08T2](II08K2), II08P.intersection[II08T1](II08K1))
    print("type argument", II08P.type_argument[II08Cell[String iso^] ref](II08K2),
      II08P.type_argument[II08Cell[String iso] ref](II08K1))
    print("tuple in union", II08P.tuple_in_union[II08T2]((II08K2, 0)),
      II08P.tuple_in_union[II08T1]((II08K1, 0)))
    print("result", II08P.result[II08W[II08Cell[String iso^] ref] val](II08W2),
      II08P.result[II08W[II08Cell[String iso] ref] val](II08W1))
    print("generic class", II08Holder[String iso^](II08K2), II08Holder[String iso](II08K1))
    print("last case", II08Matcher[II08T2](II08K2), II08Matcher[II08T1](II08K1))
    print("others", II08P.in_iftype[II08I3 val](II08I3), II08P.in_iftype[II08I4 val](II08I4))

  fun ref print(name: String, k2: U8, k1: U8) =>
    _out.push("iftype-in-types-that-differ-in-ephemerality", name + ": " + k2.string() + " " + k1.string())

primitive II08Run
  fun apply(out: _SyncOut) =>
    II08Main(out)

interface II09Sized
  fun size_ii09(): USize

interface II09Named
  fun name_ii09(): String

interface II09Holder[X] is II09Sized
  fun size_ii09(): USize => 1

class II09Both[X] is (II09Holder[X] & II09Named)
  fun name_ii09(): String => "both"

class II09Only[X] is II09Holder[X]

trait II09Tr[A: Any #any]
  fun f(x: A): String =>
    iftype A <: II09Sized #read then
      match \exhaustive\ x
      | let n: II09Named box => n.name_ii09()
      | let s: II09Sized box => "sized"
      end
    else
      "not sized"
    end

class II09Impl[Y] is II09Tr[II09Holder[Y] ref]

primitive II09Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-inherited-match-exhaustive", II09Impl[U8].f(II09Both[U8]))
    out.push("iftype-inherited-match-exhaustive", II09Impl[U8].f(II09Only[U8]))

interface II10Sized
  fun size_ii10(): USize

interface II10Holder[X] is II10Sized
  fun size_ii10(): USize => 1

class II10Only[X] is II10Holder[X]

trait II10Tr[A: Any val]
  fun f(x: (A | None)): String =>
    iftype A <: II10Sized #any then
      match \exhaustive\ x
      | let a: A => "a"
      | None => "none"
      end
    else
      "not sized"
    end

class II10Impl[Y] is II10Tr[II10Holder[Y] val]

primitive II10Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-inherited-match-type-param-pattern", II10Impl[U8].f(recover val II10Only[U8] end))
    out.push("iftype-inherited-match-type-param-pattern", II10Impl[U8].f(None))

interface II11Sized
  fun size_ii11(): USize

interface II11Named
  fun name_ii11(): String

interface II11Holder[X] is II11Sized
  fun size_ii11(): USize => 1

class II11Both[X] is (II11Holder[X] & II11Named)
  fun name_ii11(): String => "both"

class II11Only[X] is II11Holder[X]

trait II11Tr[A: Any val]
  fun f(x: A): String =>
    iftype A <: II11Sized #any then
      match x
      | let n: II11Named val => n.name_ii11()
      else
        "sized"
      end
    else
      "not sized"
    end

class II11Impl[Y] is II11Tr[II11Holder[Y] val]

primitive II11Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-inherited-match-with-else", II11Impl[U8].f(recover val II11Both[U8] end))
    out.push("iftype-inherited-match-with-else", II11Impl[U8].f(recover val II11Only[U8] end))

trait II12Animal
  fun sound(): String

class II12Dog is II12Animal
  fun sound(): String => "woof"

class II12Bag[X]
  let _x: X

  new create(x: X) =>
    _x = consume x

  fun box item(): this->X => _x

primitive II12Say
  fun one[X: II12Animal box](bag: II12Bag[X] ref): String => bag.item().sound()

  fun two[X: II12Animal box, Y: II12Bag[X] ref](bag: Y): String =>
    one[X](bag) + " " + one[X](bag)

trait II12Speaker[A: Any #any, B: II12Bag[A] ref]
  fun guarded(bag: B): String iftype A <: II12Animal box => II12Say.two[A, B](bag)
  fun guarded(bag: B): String => "guarded: none"

  fun branch(bag: B): String =>
    iftype A <: II12Animal box then II12Say.two[A, B](bag) else "branch: none" end

class II12Same[A: Any #any, B: II12Bag[A] ref] is II12Speaker[A, B]
class II12Swapped[B: Any #any, A: II12Bag[B] ref] is II12Speaker[B, A]
class II12Closed is II12Speaker[II12Animal box, II12Bag[II12Animal box] ref]
class II12Eight is II12Speaker[U8, II12Bag[U8] ref]

primitive II12InMethod
  fun apply[A: Any #any, B: II12Bag[A] ref](bag: B): String =>
    let after: B =
      iftype A <: II12Animal box then
        let inner: B = bag
        inner
      else
        bag
      end

    iftype A <: II12Animal box then
      let say = {(b: B): String => iftype A <: II12Animal box then
        II12Say.one[A](b) else "lambda: none" end}
      say(after)
    else
      "method: none"
    end

primitive II12Run
  fun apply(out: _SyncOut) =>
    let dog = II12Bag[II12Animal box](II12Dog)
    let same: II12Same[II12Animal box, II12Bag[II12Animal box] ref] box =
      II12Same[II12Animal box, II12Bag[II12Animal box] ref]
    let swapped: II12Swapped[II12Animal box, II12Bag[II12Animal box] ref] box =
      II12Swapped[II12Animal box, II12Bag[II12Animal box] ref]

    out.push("iftype-narrows-dependent-type-parameters", same.guarded(dog))
    out.push("iftype-narrows-dependent-type-parameters", same.branch(dog))
    out.push("iftype-narrows-dependent-type-parameters", swapped.guarded(dog))
    out.push("iftype-narrows-dependent-type-parameters", swapped.branch(dog))
    out.push("iftype-narrows-dependent-type-parameters", II12Closed.guarded(dog))
    out.push("iftype-narrows-dependent-type-parameters", II12Closed.branch(dog))
    out.push("iftype-narrows-dependent-type-parameters", II12InMethod[II12Animal box, II12Bag[II12Animal box] ref](dog))

    let byte = II12Bag[U8](8)
    out.push("iftype-narrows-dependent-type-parameters", II12Eight.guarded(byte))
    out.push("iftype-narrows-dependent-type-parameters", II12Eight.branch(byte))
    out.push("iftype-narrows-dependent-type-parameters", II12InMethod[U8, II12Bag[U8] ref](byte))

class II13Thing
  new create() => None

primitive II13P
  fun f[A: Any #read](a: A): String =>
    let w = iftype A <: Stringable #read then a else II13Thing end
    match w
    | let s: String box => "string " + s
    | let s: Stringable box => "stringable " + s.string()
    else
      "no"
    end

primitive II13Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-capability-set-made-concrete", II13P.f[String box]("x"))
    out.push("iftype-result-capability-set-made-concrete", II13P.f[U8 val](3))
    out.push("iftype-result-capability-set-made-concrete", II13P.f[II13Thing box](II13Thing))

primitive II14P
  fun f[A: Stringable val](a: A, store: Bool): String =>
    var w = iftype A <: U8 then a else "x" end
    if store then w = U8(200) end
    match w
    | let s: String => "string: " + s
    else
      "other"
    end

primitive II14Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-holds-a-condition-type-value", II14P.f[String]("a", true))
    out.push("iftype-result-holds-a-condition-type-value", II14P.f[String]("a", false))

primitive II15P
  fun f[A: (U8 | U16)](a: A, b: A, first: Bool): A =>
    if first then
      return iftype A <: U8 then a else b end
    end
    if not first then
      return (iftype A <: U8 then b else a end)
    end
    a

  fun take[A: (U8 | U16)](a: A): A => a

  fun g[A: (U8 | U16)](a: A, b: A): A =>
    let x: A = iftype A <: U8 then a else b end
    take[A](iftype A <: U8 then a else x end)

primitive II15Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-return-fits-declared-type-per-branch", II15P.f[U8](3, 201, true).string())
    out.push("iftype-return-fits-declared-type-per-branch", II15P.f[U8](3, 201, false).string())
    out.push("iftype-return-fits-declared-type-per-branch", II15P.f[U16](700, 3, false).string())
    out.push("iftype-return-fits-declared-type-per-branch", II15P.f[U16](3, 700, true).string())
    out.push("iftype-return-fits-declared-type-per-branch", II15P.g[U16](3, 700).string())
    out.push("iftype-return-fits-declared-type-per-branch", II15P.g[U16](700, 3).string())

trait val II16Inherited
  fun f[M: Any val, N: Any val](): (U8 | String) iftype N <: U16 => "n"
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](): (U8 | String) => 0

primitive II16InheritsGroup is II16Inherited

trait val II16Ordered
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8
  fun f[M: Any val, N: Any val](): String iftype N <: U16
  fun f[M: Any val, N: Any val](): (U8 | String)

primitive II16AndGuardFirst is II16Ordered
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 and N <: U16 => 7
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](): String iftype N <: U16 => "n"
  fun f[M: Any val, N: Any val](): (U8 | String) => 0

primitive II16TupleGuardFirst is II16Ordered
  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 8
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](): String iftype N <: U16 => "n"
  fun f[M: Any val, N: Any val](): (U8 | String) => 0

primitive II16Is
  fun u8(x: (U8 | String), expected: U8): Bool =>
    match x
    | let n: U8 => n == expected
    else false
    end

  fun string(x: (U8 | String), expected: String): Bool =>
    match x
    | let s: String => s == expected
    else false
    end

primitive II16Run
  fun apply(out: _SyncOut) =>
    let inherited: II16Inherited = II16InheritsGroup
    let and_first: II16Ordered = II16AndGuardFirst
    let tuple_first: II16Ordered = II16TupleGuardFirst

    let ok =
      II16Is.string(inherited.f[U8, U16](), "n") and
      II16Is.u8(inherited.f[U8, U32](), 42) and
      II16Is.u8(and_first.f[U8, U16](), 7) and
      II16Is.u8(tuple_first.f[U8, U16](), 8) and
      II16Is.string(and_first.f[U32, U16](), "n") and
      II16Is.string(tuple_first.f[U32, U16](), "n")

    out.exit("iftype-specialization-earlier-overlapping", if ok then 0 else 1 end)

class II17Unconstrained
  fun one[A](): U8 => 0
  fun one[A](): U8 iftype A <: U8 => 1
  fun one[A](): U8 iftype A <: String => 2

  fun two[A, B](): U8 => 0
  fun two[A, B](): U8 iftype B <: A => 1
  fun two[A, B](): U8 iftype A <: U8 and B <: U16 => 2
  fun two[A, B](): U8 iftype B <: String => 3

  fun dependent[A, B: A](): U8 => 0
  fun dependent[A, B: A](): U8 iftype A <: (U8 | U16) => 1
  fun dependent[A, B: A](): U8 iftype B <: String => 2

  fun either[A](): U8 => 0
  fun either[A](): U8 iftype A <: U8 or A <: U16 => 1

class II17OfClass[A]
  fun f[B](): U8 => 0
  fun f[B](): U8 iftype B <: A => 1
  fun f[B](): U8 iftype B <: String => 2

class II17Sets
  fun any[A: Any #any](): U8 => 0
  fun any[A: Any #any](): U8 iftype A <: Array[U8] ref => 1
  fun any[A: Any #any](): U8 iftype A <: Array[U8] val => 2
  fun any[A: Any #any](): U8 iftype A <: Array[U8] tag => 3

  fun read[A: Stringable #read](a: A): USize => 0
  fun read[A: Stringable #read](a: A): USize iftype A <: String val =>
    a.size()
  fun read[A: Stringable #read](a: A): USize iftype A <: String box =>
    a.size() * 10

  fun share[A: Any #share](): U8 => 0
  fun share[A: Any #share](): U8 iftype A <: U8 => 1

  fun send[A: Any #send](): U8 => 0
  fun send[A: Any #send](): U8 iftype A <: String iso => 1

  fun alias[A: Any #alias, B: A](): U8 => 0
  fun alias[A: Any #alias, B: A](): U8 iftype A <: String ref => 1

trait II17HasSpecialization
  fun f[A](): U8 => 0
  fun f[A](): U8 iftype A <: (U8 | U16) => 1

  fun g[A: Any #read](): U8 => 0
  fun g[A: Any #read](): U8 iftype A <: (U8 | U16) => 1

class II17Inherits is II17HasSpecialization

class II17Adds is II17HasSpecialization
  fun f[A](): U8 iftype A <: U8 => 2
  fun g[A: Any #read](): U8 iftype A <: U8 => 2

trait II17OfShareable[X: Any #share]
  fun f[A: X, B: Array[A] #read](b: B): U8 => 0
  fun f[A: X, B: Array[A] #read](b: B): U8 iftype B <: Array[A] val => 1

class II17OfVal[Y: Any val] is II17OfShareable[Y]

class II17Main
  let _out: _SyncOut
  var _check: I32 = 0
  var _failed: Bool = false

  new create(out: _SyncOut) =>
    _out = out
    let u = II17Unconstrained
    check(u.one[U8](), 1)
    check(u.one[String](), 2)
    check(u.one[String ref](), 0)
    check(u.two[U8, U8](), 1)
    check(u.two[U8, U16](), 2)
    check(u.two[U8, String](), 3)
    check(u.two[U16, U8](), 0)
    check(u.dependent[U8, U8](), 1)
    check(u.dependent[String, String](), 2)
    check(u.either[U16](), 1)
    check(u.either[U32](), 0)

    check(II17OfClass[U8].f[U8](), 1)
    check(II17OfClass[U8].f[String](), 2)
    check(II17OfClass[U8].f[U16](), 0)

    let s = II17Sets
    check(s.any[Array[U8] ref](), 1)
    check(s.any[Array[U8] val](), 2)
    check(s.any[Array[U8] tag](), 3)
    check(s.any[Array[U8] iso](), 0)
    check(s.read[String val]("abc").u8(), 3)
    check(s.read[String box]("abc").u8(), 30)
    check(s.read[U8](1).u8(), 0)
    check(s.share[U8](), 1)
    check(s.share[String](), 0)
    check(s.send[String iso](), 1)
    check(s.send[String val](), 0)
    check(s.alias[String ref, String ref](), 1)
    check(s.alias[String box, String box](), 0)

    let i: II17HasSpecialization = II17Inherits
    let a: II17HasSpecialization = II17Adds
    check(i.f[U8](), 1)
    check(i.f[String](), 0)
    check(i.g[U16](), 1)
    check(i.g[String box](), 0)
    check(a.f[U8](), 2)
    check(a.f[U16](), 1)
    check(a.f[String](), 0)
    check(a.g[U8](), 2)
    check(a.g[U16](), 1)
    check(a.g[String box](), 0)

    let v: II17OfVal[(U8 | U16)] = II17OfVal[(U8 | U16)]
    check(v.f[U8, Array[U8] val](recover val Array[U8] end), 1)
    check(v.f[U8, Array[U8] ref](Array[U8]), 0)

    if not _failed then _out.push("iftype-specialization-of-open-type-parameter", "ok") end

  fun ref check(value: U8, expected: U8) =>
    _check = _check + 1

    if (value != expected) and not _failed then
      _failed = true
      _out.exit("iftype-specialization-of-open-type-parameter", _check)
    end

primitive II17Run
  fun apply(out: _SyncOut) =>
    II17Main(out)

class II18C[A: Any val]
  new create() => None
  fun f(): String iftype A <: Array[U8] val => "first"
  fun f(): U8 iftype A <: Any val => 2
  fun f(): (U8 | String) => 0

primitive II18G[T: Any val]
  fun apply(c: II18C[Array[T] val]): (U8 | String) =>
    c.f()

primitive II18Run
  fun apply(out: _SyncOut) =>
    let ok =
      match II18G[U8](II18C[Array[U8] val])
      | let s: String => s == "first"
      else false
      end and
      match II18G[U16](II18C[Array[U16] val])
      | let n: U8 => n == 2
      else false
      end

    out.exit("iftype-specialization-undecided-guard", if ok then 0 else 1 end)

primitive II19P1
  fun f[M: Any val](): U8 iftype M <: U8 => 1
  fun f[M: Any val](): (U8 | String) => 0

primitive II19P2
  fun f[M: Any val](): String iftype M <: U8 => "two"
  fun f[M: Any val](): (U8 | String) => 0

class II19Q1[X: Any val]
  fun g(): U8 iftype X <: U8 => 1
  fun g(): (U8 | String) => 0

class II19Q2[X: Any val]
  fun g(): String iftype X <: U8 => "two"
  fun g(): (U8 | String) => 0

interface val II19I
  fun h_ii19[M: Any val](): U8 iftype M <: U8
  fun h_ii19[M: Any val](): (U8 | String)

interface val II19J
  fun j_ii19(): U8

primitive II19R
  fun h_ii19[M: Any val](): U8 iftype M <: U8 => 7
  fun h_ii19[M: Any val](): (U8 | String) => "d"
  fun j_ii19(): U8 => 0

primitive II19Generic[X: Any val]
  fun apply(q: (II19Q1[X] | II19Q2[X])): (U8 | String) =>
    q.g()

primitive II19Is
  fun u8(x: (U8 | String), expected: U8): Bool =>
    match x
    | let n: U8 => n == expected
    else false
    end

  fun string(x: (U8 | String), expected: String): Bool =>
    match x
    | let s: String => s == expected
    else false
    end

primitive II19Run
  fun apply(out: _SyncOut) =>
    let p1: (II19P1 | II19P2) = II19P1
    let p2: (II19P1 | II19P2) = II19P2
    let r: (II19I & II19J) = II19R

    let ok =
      II19Is.u8(p1.f[U8](), 1) and
      II19Is.string(p2.f[U8](), "two") and
      II19Is.u8(p2.f[U16](), 0) and
      II19Is.u8(II19Generic[U8](II19Q1[U8]), 1) and
      II19Is.string(II19Generic[U8](II19Q2[U8]), "two") and
      II19Is.u8(II19Generic[U16](II19Q2[U16]), 0) and
      II19Is.u8(r.h_ii19[U8](), 7) and
      II19Is.string(r.h_ii19[U16](), "d")

    out.exit("iftype-specialization-union-receiver", if ok then 0 else 1 end)

type II20Id[X: Any #any*] is X
type II20Aliased[X: Any #any*] is X!
type II20Consumed[X: Any #any*] is X^
type II20Pair[X: Any #any*, Y: Any #any*] is (X, Y)
type II20Want is II20Pair[U8, String val]
type II20Tags is II20Pair[Any tag, Any tag]

trait val II20Specialized[A: Any #any]
  fun guarded(): Bool => false
  fun guarded(): Bool iftype II20Id[A] <: String val => true

  fun plain(): Bool => false
  fun plain(): Bool iftype A <: String val => true

class val II20Inherits[A: Any #any] is II20Specialized[A]

trait val II20SpecializedPair[A: Any #any, B: Any #any]
  fun guarded(): Bool => false
  fun guarded(): Bool iftype (A, B) <: II20Want => true

  fun plain(): Bool => false
  fun plain(): Bool iftype (A, B) <: (U8, String val) => true

class val II20InheritsPair[A: Any #any, B: Any #any] is II20SpecializedPair[A, B]

primitive II20P[A: Any #any]
  fun one(): (Bool, Bool) =>
    (iftype II20Id[A] <: String val then true else false end,
      iftype A <: String val then true else false end)

  fun aliased(): (Bool, Bool) =>
    (iftype II20Aliased[A] <: Any tag then true else false end,
      iftype A! <: Any tag then true else false end)

  fun two[B: Any #any](): (Bool, Bool) =>
    (iftype II20Pair[B, A] <: (U8, String val) then true else false end,
      iftype (B, A) <: (U8, String val) then true else false end)

  fun right[B: Any #any](): (Bool, Bool) =>
    (iftype (B, A) <: II20Want then true else false end,
      iftype (B, A) <: (U8, String val) then true else false end)

  fun right_aliased[B: Any #any](): (Bool, Bool) =>
    (iftype (B!, A!) <: II20Tags then true else false end,
      iftype (B!, A!) <: (Any tag, Any tag) then true else false end)

  fun two_aliased[B: Any #any](): (Bool, Bool) =>
    (iftype II20Pair[B, A]! <: (Any tag, Any tag) then true else false end,
      iftype (B!, A!) <: (Any tag, Any tag) then true else false end)

  fun in_literal(): (Bool, Bool) =>
    let o =
      object val
        fun alias_subject(): Bool =>
          iftype II20Aliased[A] <: Any tag then true else false end

        fun plain_subject(): Bool =>
          iftype A! <: Any tag then true else false end
      end
    (o.alias_subject(), o.plain_subject())

  fun consumed_in_literal(): (Bool, Bool) =>
    let o =
      object val
        fun alias_subject(): Bool =>
          iftype II20Consumed[A] <: String iso^ then true else false end

        fun plain_subject(): Bool =>
          iftype A^ <: String iso^ then true else false end
      end
    (o.alias_subject(), o.plain_subject())

class II20Main
  var _code: I32 = 0
  var _test: I32 = 0

  new create(out: _SyncOut) =>
    check((true, true), II20P[String].one())
    check((false, false), II20P[U8].one())
    check((true, true), II20P[String].two[U8]())
    check((false, false), II20P[U8].two[String]())
    check((true, true), II20P[String].right[U8]())
    check((false, false), II20P[U8].right[String]())
    check((false, false), II20P[String].right[U16]())
    check((true, true), II20P[String iso].aliased())
    check((false, false), II20P[String ref].aliased())
    check((true, true), II20P[String iso].in_literal())
    check((false, false), II20P[String ref].in_literal())
    check((true, true), II20P[String iso].two_aliased[String iso]())
    check((false, false), II20P[String iso].two_aliased[String ref]())
    check((true, true), II20P[String iso].right_aliased[String iso]())
    check((false, false), II20P[String iso].right_aliased[String ref]())
    check((true, true), II20P[String iso].consumed_in_literal())
    check((false, false), II20P[String val].consumed_in_literal())
    check((true, true),
      (II20Inherits[String].guarded(), II20Inherits[String].plain()))
    check((false, false), (II20Inherits[U8].guarded(), II20Inherits[U8].plain()))
    let pair = II20InheritsPair[U8, String]
    check((true, true), (pair.guarded(), pair.plain()))
    let other = II20InheritsPair[U16, String]
    check((false, false), (other.guarded(), other.plain()))
    if _code == 0 then out.push("iftype-type-alias", "ok") else out.exit("iftype-type-alias", _code) end

  fun ref check(expected: (Bool, Bool), actual: (Bool, Bool)) =>
    _test = _test + 1

    if (_code == 0) and
      ((expected._1 != actual._1) or (expected._2 != actual._2))
    then
      _code = _test
    end

primitive II20Run
  fun apply(out: _SyncOut) =>
    II20Main(out)

interface II21RotI[A, B]
  fun f_ii21(): II21RotI[B, A]

class II21Rot[A, B, C]
  new create() => None
  fun f_ii21(): II21Rot[B, C, A] => II21Rot[B, C, A]

primitive II21Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-with-reordered-type-arguments", is_rot[II21Rot[U8, U16, U32]]())
    out.push("iftype-with-reordered-type-arguments", is_rot[U8]())

  fun is_rot[A](): String =>
    iftype A <: II21RotI[I8, I16] then "yes" else "no" end

primitive _II22P0
primitive _II22P1
primitive _II22P2
primitive _II22P3
primitive _II22P4
primitive _II22P5
primitive _II22P6
primitive _II22P7
primitive _II22P8
primitive _II22P9
primitive _II22P10
primitive _II22P11
primitive _II22P12
primitive _II22P13
primitive _II22P14
primitive _II22P15
primitive _II22P16

trait val _II22T[A: Any val]
  fun f(): U32 => 100
  fun f(): U32 iftype A <: _II22P0 => 0
  fun f(): U32 iftype A <: _II22P1 => 1
  fun f(): U32 iftype A <: _II22P2 => 2
  fun f(): U32 iftype A <: _II22P3 => 3
  fun f(): U32 iftype A <: _II22P4 => 4
  fun f(): U32 iftype A <: _II22P5 => 5
  fun f(): U32 iftype A <: _II22P6 => 6
  fun f(): U32 iftype A <: _II22P7 => 7
  fun f(): U32 iftype A <: _II22P8 => 8
  fun f(): U32 iftype A <: _II22P9 => 9
  fun f(): U32 iftype A <: _II22P10 => 10
  fun f(): U32 iftype A <: _II22P11 => 11
  fun f(): U32 iftype A <: _II22P12 => 12
  fun f(): U32 iftype A <: _II22P13 => 13
  fun f(): U32 iftype A <: _II22P14 => 14
  fun f(): U32 iftype A <: _II22P15 => 15
  fun f(): U32 iftype A <: _II22P16 => 16

trait val _II22N[A: Any val] is _II22T[A]

primitive _II22C[A: Any val] is _II22N[A]

primitive II22Run
  fun apply(out: _SyncOut) =>
    out.push("inherited-group-of-many-specializations", _II22C[_II22P0].f().string())
    out.push("inherited-group-of-many-specializations", _II22C[_II22P8].f().string())
    out.push("inherited-group-of-many-specializations", _II22C[_II22P16].f().string())
    out.push("inherited-group-of-many-specializations", _II22C[U8].f().string())

interface val II23S
  fun s_ii23(): U8

class val II23D is II23S
  fun s_ii23(): U8 => 0

class val II23E is II23S
  fun s_ii23(): U8 => 0

trait II23Chain[B: Any val]
  fun f[X, Y: X, Z: Y](): U8 => 0
  fun f[X, Y: X, Z: Y](): U8 iftype Y <: II23D and B <: U8 => 1
  fun f[X, Y: X, Z: Y](): U8 iftype X <: Z => 2

trait II23Pair[B: Any val]
  fun f[X, Y: X](): U8 => 0
  fun f[X, Y: X](): U8 iftype X <: II23D and B <: U8 => 1
  fun f[X, Y: X](): U8 iftype X <: Y => 2

trait II23Both[B: Any val]
  fun f[X, Y, Z: Y](): U8 => 0
  fun f[X, Y, Z: Y](): U8 iftype Y <: II23D and B <: U8 => 1
  fun f[X, Y, Z: Y](): U8 iftype Y <: X and X <: Z => 2

trait II23Other[B: Any val]
  fun f[X: Any val, Y: X, Z: Any val](): U8 => 0
  fun f[X: Any val, Y: X, Z: Any val](): U8 iftype X <: Z and B <: U8 => 1
  fun f[X: Any val, Y: X, Z: Any val](): U8 iftype Z <: II23D and Y <: II23S => 2

primitive II23ChainU8 is II23Chain[U8]
primitive II23PairU8 is II23Pair[U8]
primitive II23BothU8 is II23Both[U8]
primitive II23OtherU8 is II23Other[U8]

primitive II23Run
  fun apply(out: _SyncOut) =>
    var failed: I32 = 0
    if II23ChainU8.f[II23E, II23E, II23E]() != 2 then failed = failed + 1 end
    if II23PairU8.f[II23E, II23E]() != 2 then failed = failed + 2 end
    if II23BothU8.f[II23E, II23E, II23E]() != 2 then failed = failed + 4 end
    if II23OtherU8.f[II23E, II23E, II23D]() != 2 then failed = failed + 8 end

    if II23ChainU8.f[II23D, II23D, II23D]() != 1 then failed = failed + 16 end
    if II23PairU8.f[II23D, II23D]() != 1 then failed = failed + 32 end
    if failed == 0 then out.push("inherited-iftype-specialization-after-an-overlapping-one", "ok") else out.exit("inherited-iftype-specialization-after-an-overlapping-one", failed) end

trait val _II24TImplied[P: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: U8 and X <: U8 => 1

primitive _II24CImplied[P: Any val] is _II24TImplied[P]

trait val _II24TImpliedByMethod[P: Any val]
  fun f[X: Any val, Y: X](): U8 => 0
  fun f[X: Any val, Y: X](): U8 iftype X <: P and P <: U8 and Y <: U8 => 1

trait val _II24TBetween[Q: Any val] is _II24TImpliedByMethod[Q]

primitive _II24CImpliedByMethod[P: Any val] is _II24TBetween[P]

trait val _II24TContradicts[P: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: U8 and X <: String => 1

primitive _II24CContradicts[P: Any val] is _II24TContradicts[P]

trait val _II24TContradictsNested[P: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: Array[U8] val and X <: Array[String] val => 1

primitive _II24CContradictsNested[P: Any val] is _II24TContradictsNested[Array[P] val]

trait val _II24TCapability[P: Any #any]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype P <: U8 and Y <: X => 1

primitive _II24CCapability[P: Any #any] is _II24TCapability[P]

trait val _II24TTwice[P: Any #any, Q: Any #any]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype X <: P and Q <: X => 1

trait val _II24TwiceBetween[P: Any #any] is _II24TTwice[P, P]

primitive _II24CTwice is _II24TwiceBetween[String]

trait val _II24TTwiceTwoSets[P: Any #any, Q: Any #any, Z: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype Z <: String and X <: P and Q <: X
  fun f[X: P, Y: X](): U8 iftype Z <: U8 and X <: P and Q <: X =>
    iftype Z <: U8 then 1 else 2 end

trait val _II24NTwiceTwoSets[P: Any #any] is
  (_II24TTwiceTwoSets[P, P, String] & _II24TTwiceTwoSets[P, P, U8])
  fun f[X: P, Y: X](): U8 => 3

primitive _II24CTwiceTwoSets is _II24NTwiceTwoSets[String]
  fun f[X: String, Y: X](): U8 => 3
  fun f[X: String, Y: X](): U8 iftype X <: String => 1

primitive _II24IsU8
  fun apply[Z: Any val](): U8 => iftype Z <: U8 then 1 else 2 end

trait val _II24TTwiceDefault[P: Any #any, Q: Any #any, Z: Any val]
  fun f[X: P, Y: X](n: U8 = _II24IsU8[Z]()): U8 => 0
  fun f[X: P, Y: X](n: U8 = _II24IsU8[Z]()): U8 iftype X <: P and Q <: X => n

trait val _II24NTwiceDefault[P: Any #any, Z: Any val] is _II24TTwiceDefault[P, P, Z]

primitive _II24CTwiceDefaultU8 is _II24NTwiceDefault[String, U8]

primitive _II24CTwiceDefaultU16 is _II24NTwiceDefault[String, U16]

trait val _II24TParameter[P: Any val]
  fun f[X: P](x: X, n: U8): (X, U8) => (x, n)
  fun f[X: P](x: X, n: U8): (X, U8) iftype P <: U8 and X <: U8 => (x, n + 1)

trait val _II24NParameter[P: Any val] is _II24TParameter[P]

primitive _II24CParameter[P: Any val] is _II24NParameter[P]

primitive _II24CParameterU8 is _II24NParameter[U8]

trait val _II24TRedundant[P: Any val]
  fun f[X: (P | Stringable val)](): U8 => 0
  fun f[X: (P | Stringable val)](): U8 iftype P <: U8 and X <: Stringable val =>
    1

primitive _II24CRedundant[P: Any val] is _II24TRedundant[P]

trait val _II24TDefault[P: Any val]
  fun f[X: P](n: U8 = 7): U8 => n
  fun f[X: P](n: U8 = 7): U8 iftype P <: U8 and X <: U8 => n + 1

primitive _II24CDefault[P: Any val] is _II24TDefault[P]

trait val _II24TTwoSets[P: Any val, A: Any val, Z: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype Z <: String and P <: U8 and X <: U8
  fun f[X: P](): U8 iftype P <: A and X <: A => iftype A <: U8 then 1 else 2 end
  fun f[X: P](): U8 iftype Z <: U8 and P <: String and X <: String

trait val _II24NTwoSets[P: Any val] is
  (_II24TTwoSets[P, U8, U8] & _II24TTwoSets[P, String, String])
  fun f[X: P](): U8 => 3

primitive _II24CTwoSets[P: Any val] is _II24NTwoSets[P]
  fun f[X: P](): U8 => 3
  fun f[X: P](): U8 iftype P <: U8 and X <: U8 => 1
  fun f[X: P](): U8 iftype P <: String and X <: String => 2

class val _II24NotStringable

primitive _II24Convert
  fun implied[P: Any val](c: _II24CImplied[P]): _II24TImplied[P] => c

primitive II24Run
  fun apply(out: _SyncOut) =>
    let implied_u8 = _II24Convert.implied[U8](_II24CImplied[U8])
    let implied_u16 = _II24Convert.implied[U16](_II24CImplied[U16])
    let by_method: _II24TImpliedByMethod[U8] = _II24CImpliedByMethod[U8]
    let contradicts: _II24TContradicts[U8] = _II24CContradicts[U8]
    let twice: _II24TTwice[String, String] = _II24CTwice
    let between: _II24TBetween[U8] = _II24CImpliedByMethod[U8]
    let twice_between: _II24TwiceBetween[String] = _II24CTwice
    let default_u8: _II24NTwiceDefault[String, U8] = _II24CTwiceDefaultU8
    let default_u16: _II24NTwiceDefault[String, U16] = _II24CTwiceDefaultU16
    let parameter: _II24NParameter[U8] = _II24CParameter[U8]
    let parameter_u8: _II24NParameter[U8] = _II24CParameterU8
    let parameter_u16: _II24NParameter[U16] = _II24CParameter[U16]
    let twice_two_sets: _II24NTwiceTwoSets[String] = _II24CTwiceTwoSets
    let two_sets_u8: _II24NTwoSets[U8] = _II24CTwoSets[U8]
    let two_sets_string: _II24NTwoSets[String] = _II24CTwoSets[String]
    let two_sets_u16: _II24NTwoSets[U16] = _II24CTwoSets[U16]

    let results = [as Bool:
      _II24CImplied[U8].f[U8]() == 1
      implied_u8.f[U8]() == 1
      _II24CImplied[U16].f[U16]() == 0
      implied_u16.f[U16]() == 0
      _II24CImpliedByMethod[U8].f[U8, U8]() == 1
      by_method.f[U8, U8]() == 1
      _II24CImpliedByMethod[U8].f[U16, U16]() == 0
      by_method.f[U16, U16]() == 0
      between.f[U8, U8]() == 1
      between.f[U16, U16]() == 0
      _II24CContradicts[U8].f[U8]() == 0
      contradicts.f[U8]() == 0
      _II24CContradicts[String].f[String]() == 0
      _II24CContradictsNested[U8].f[Array[U8] val]() == 0
      _II24CCapability[U8].f[U8, U8]() == 1
      _II24CCapability[_II24NotStringable ref].f[
        _II24NotStringable ref, _II24NotStringable ref]() == 0
      _II24CTwice.f[String, String]() == 1
      twice.f[String, String]() == 1
      twice_between.f[String, String]() == 1
      twice_two_sets.f[String, String]() == 1
      _II24CTwiceDefaultU8.f[String, String]() == 1
      _II24CTwiceDefaultU16.f[String, String]() == 2
      default_u8.f[String, String]() == 1
      default_u8.f[String, String](5) == 5
      default_u16.f[String, String]() == 2
      parameter.f[U8](4, 2)._2 == 3
      parameter_u8.f[U8](4, 2)._2 == 3
      parameter_u16.f[U16](4, 2)._2 == 2
      _II24CRedundant[U8].f[String]() == 1
      _II24CRedundant[U16].f[String]() == 0
      _II24CDefault[U8].f[U8]() == 8
      _II24CDefault[U16].f[U16]() == 7
      two_sets_u8.f[U8]() == 1
      two_sets_string.f[String]() == 2
      two_sets_u16.f[U16]() == 3
    ]

    for (i, ok) in results.pairs() do
      if not ok then
        out.exit("inherited-iftype-specialization-related-type-params", I32(1) + i.i32())
        return
      end
    end
    out.push("inherited-iftype-specialization-related-type-params", "ok")

trait val II25Num
  new val create()
  fun n(): U32

primitive II25P8 is II25Num
  fun n(): U32 => 8

primitive II25P16 is II25Num
  fun n(): U32 => 16

trait _II25Unguarded
  fun f(): U32 => 11

trait _II25Last[P, Q] is _II25Unguarded
  fun f(): U32 iftype P <: Q => 23

trait _II25FirstOne[P, Q] is _II25Last[P, Q]
  fun f(): U32 iftype Q <: P => 12

trait _II25FirstTwo[P, Q] is _II25Last[P, Q]
  fun f(): U32 iftype Q <: P => 22

class _II25OwnSpecialization[Z: Any val, Y: Any val] is
  (_II25FirstOne[Z, Y] & _II25FirstTwo[Z, Y])
  new create() => None
  fun f(): U32 iftype Y <: Z => 99

trait _II25RelatedOne[P, Q]
  fun f(): U32 => 51
  fun f(): U32 iftype Q <: P => 42
  fun f(): U32 iftype P <: Q => 43

trait _II25RelatedTwo[P, Q] is _II25RelatedOne[P, Q]
  fun f(): U32 iftype P <: Q => 53

trait _II25Related[Z: II25Num val, Y: II25Num val] is
  (_II25RelatedOne[Z, Y] & _II25RelatedTwo[Z, Y])

class _II25TakesRelated[Z: II25Num val, Y: II25Num val] is _II25Related[Z, Y]
  new create() => None

// Do not reorder: declare _II25First, _II25Early, and _II25Late in this order.
class _II25First is _II25Early[II25P8]
  new create() => None

trait _II25Early[A: II25Num val] is _II25Late[A]

trait _II25Late[A: II25Num val]
  fun f(): U32 => 31
  fun f(): U32 iftype A <: II25P8 => 32

primitive II25Run
  fun apply(out: _SyncOut) =>
    out.push("inherited-method-of-one-trait-taken-twice", "own first " + _II25OwnSpecialization[II25P8, II25P8].f().string())
    out.push("inherited-method-of-one-trait-taken-twice", "own second " + _II25OwnSpecialization[II25P8, II25Num].f().string())
    out.push("inherited-method-of-one-trait-taken-twice", "own unguarded " + _II25OwnSpecialization[II25P8, II25P16].f().string())
    out.push("inherited-method-of-one-trait-taken-twice", "related first " + _II25TakesRelated[II25P8, II25P8].f().string())
    out.push("inherited-method-of-one-trait-taken-twice", "related unguarded " + _II25TakesRelated[II25P8, II25P16].f().string())
    out.push("inherited-method-of-one-trait-taken-twice", "early " + _II25First.f().string())

interface val II26Pick[Q: Any val]
  fun pick_ii26[Y: Q](y: Y): Q

class val II26Give[A: Any val]
  new val create() => None
  fun pick_ii26[Y: A](y: Y): Y => y

trait II26T
  fun f[Z: Any val](z: (None | U8 | U16 | U32), p0: U64 = 0): String =>
    "default"

  fun f[Z: Any val](z: (None | U8 | U16 | U32), p0: U64 = 0): String
    iftype Z <: II26Give[Z] val
  =>
    "trait 1"

  fun f[Z: Any val](z: (None | U8 | U16 | U32), p0: U64 = 0): String
    iftype Z <: II26Pick[Z] val
  =>
    "trait 2"

class II26C is II26T
  new create() => None

  fun f[Z: Any val](z: (None | U8 | U16 | U32), p0: U64 = 0): String
    iftype Z <: II26Pick[Z] val
  =>
    "local"

primitive II26Run
  fun apply(out: _SyncOut) =>
    let t: II26T = II26C
    out.push("specialization-guards-of-inherited-generic-methods", t.f[U8](None))

actor II27Tag

primitive II27Run
  fun apply(out: _SyncOut) =>
    out.exit("tuple-iftype-per-element", (f[(USize, II27Tag tag)]() * 10) + f[(USize, String val)]())

  fun f[A: Any #any](): I32 =>
    iftype A <: Any #read then 1 else 2 end
