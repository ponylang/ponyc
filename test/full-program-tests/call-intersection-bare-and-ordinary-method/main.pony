// No type implements both Ordinary and Bare, but a program can have the type of
// their intersection. A call on it is an error, unless generic code gets the
// type as a type argument. Such a call must not change the methods of the types
// that implement one of them.
trait val Ordinary
  fun f(x: U8): U8

trait val Bare
  fun @f(x: U8): U8

class val OnlyOrdinary is Ordinary
  let _y: U8 = 1
  fun f(x: U8): U8 => x + _y

class val OnlyBare is Bare
  fun @f(x: U8): U8 => x + 10

class val InUnion is Bare
  fun @f(x: U8): U8 => x + 20

trait val Generic
  fun g[T: Any val](x: T): U8

trait val NotGeneric
  fun g(x: U8): U8

class val OnlyGeneric is Generic
  fun g[T: Any val](x: T): U8 => 3

primitive Call
  fun bare_first(x: ((Bare & Ordinary) | None)): U8 =>
    match x
    | let y: (Bare & Ordinary) => InGeneric.bare[(Bare & Ordinary)](y)
    else
      0
    end

  fun ordinary_first(x: ((Ordinary & Bare) | None)): U8 =>
    match x
    | let y: (Ordinary & Bare) => InGeneric.ordinary[(Ordinary & Bare)](y)
    else
      0
    end

  fun union(x: ((Bare & Ordinary) | InUnion)): U8 =>
    InGeneric.bare[((Bare & Ordinary) | InUnion)](x)

  fun not_generic(x: ((NotGeneric & Generic) | None)): U8 =>
    match x
    | let y: (NotGeneric & Generic) =>
      InGeneric.not_generic[(NotGeneric & Generic)](y)
    else
      0
    end

// No object satisfies the intersection in these unions, so the object is always
// an OnlyBare or an OnlyOrdinary. The call has to run its method, whichever
// member of the intersection comes first.
primitive InGeneric
  fun bare[X: Bare](x: X): U8 => x.f(1)
  fun ordinary[X: Ordinary](x: X): U8 => x.f(1)
  fun not_generic[X: NotGeneric](x: X): U8 => x.g(1)

actor Main
  new create(env: Env) =>
    env.out.print(Call.bare_first(None).string())
    env.out.print(Call.ordinary_first(None).string())
    env.out.print(Call.union(InUnion).string())
    env.out.print(Call.not_generic(None).string())

    let ordinary: Ordinary = OnlyOrdinary
    let bare: Bare = OnlyBare
    let generic: Generic = OnlyGeneric
    env.out.print(ordinary.f(1).string())
    env.out.print(bare.f(1).string())
    env.out.print(generic.g[U8](9).string())

    let b: OnlyBare = OnlyBare
    env.out.print(InGeneric.bare[((Bare & Ordinary) | OnlyBare)](b).string())
    env.out.print(InGeneric.bare[((Ordinary & Bare) | OnlyBare)](b).string())
    let o: OnlyOrdinary = OnlyOrdinary
    env.out.print(
      InGeneric.ordinary[((Bare & Ordinary) | OnlyOrdinary)](o).string())
    env.out.print(
      InGeneric.ordinary[((Ordinary & Bare) | OnlyOrdinary)](o).string())
