class R
  let n: U8

  new create(n': U8) =>
    n = n'

interface AnyVal
  fun box get(): Any val
  fun box one() => None

interface RefPair
  fun box get(): (R ref, U8)
  fun box two() => None

interface ValPairOrNone
  fun box get(): ((R val, U8) | None)
  fun box one() => None

interface ValRefPairOrString
  fun val get(): ((R ref, U8) | String)
  fun box two() => None

class C
  new create() => None
  fun box get(): (R iso^, U8) => (recover iso R(7) end, 5)
  fun box one() => None
  fun box two() => None

interface A
  fun box a(): U8

interface D
  fun box d(): U8

interface E
  fun box e(): U8

class ADE
  new create() => None
  fun box a(): U8 => 1
  fun box d(): U8 => 2
  fun box e(): U8 => 4

type AliasOfA is A
type AliasOfBoth is (AliasOfA & D)

// The result types aren't related, and the intersection starts with an alias.
interface ReturnsAlias
  fun ref get(): (AliasOfA & D)
  fun ref get_or_none(): (AliasOfBoth | None)
  fun box one() => None

interface ReturnsE
  fun ref get(): E
  fun ref get_or_none(): (E | None)
  fun box two() => None

class MakesADE
  new create() => None
  fun ref get(): ADE => ADE
  fun ref get_or_none(): ADE => ADE
  fun box one() => None
  fun box two() => None

primitive Aliases
  fun first(x: (ReturnsAlias ref & ReturnsE ref)): U8 =>
    x.get().a() + x.get().d() + or_zero(x.get_or_none())

  fun last(x: (ReturnsE ref & ReturnsAlias ref)): U8 =>
    x.get().e() + match x.get_or_none() | let y: E => y.e() | None => 0 end

  fun or_zero(x: (AliasOfBoth | None)): U8 =>
    match x
    | let y: AliasOfBoth => y.d()
    | None => 0
    end

actor Main
  new create(env: Env) =>
    env.out.print(any_val(C).string())
    env.out.print(any_val_swapped(C).string())
    env.out.print(pair_or_none(C).string())
    env.out.print(pair_or_none_swapped(C).string())
    env.out.print(Aliases.first(MakesADE).string())
    env.out.print(Aliases.last(MakesADE).string())

  fun any_val(x: (AnyVal ref & RefPair ref)): U8 =>
    match x.get()
    | (let r: R val, let u: U8) => r.n + u
    else
      0
    end

  fun any_val_swapped(x: (RefPair ref & AnyVal ref)): U8 =>
    match x.get()
    | (let r: R ref, let u: U8) => r.n + u
    end

  fun pair_or_none(x: (ValPairOrNone ref & ValRefPairOrString ref)): U8 =>
    match x.get()
    | (let r: R val, let u: U8) => r.n + u
    | None => 0
    end

  fun pair_or_none_swapped(x: (ValRefPairOrString ref & ValPairOrNone ref)): U8
  =>
    match x.get()
    | (let r: R val, let u: U8) => r.n + u
    | None => 0
    end
