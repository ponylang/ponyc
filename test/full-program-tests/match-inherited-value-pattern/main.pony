// The body of a trait's method is checked with the eq of the trait. The eq of
// the class can take more types, but the match in the inherited body only
// passes it the values that the trait's eq takes. Reads.eq takes a Counter
// box, and matches only has a Counter tag.

class Counter
  var n: U64 = 42

trait Same
  fun matches(x: (Same box | Counter tag)): Bool =>
    match x
    | this => true
    else
      false
    end

  fun eq(that: Same box): Bool => true

class Reads is Same
  let _env: Env
  new create(env: Env) => _env = env

  fun eq(that: (Same box | Counter box)): Bool =>
    match that
    | let c: Counter box => _env.exitcode(1)
    end
    true

// The class gives the type argument of the trait, so the pattern a has the type
// of the class's eq in the inherited body.
interface EqByte
  fun eq(that: U8): Bool

trait Generic[A: EqByte #read]
  fun matches(x: (U8 | Counter tag), a: A): Bool =>
    match x
    | a => true
    else
      false
    end

class ReadsByte
  let _env: Env
  new create(env: Env) => _env = env

  fun eq(that: (U8 | Counter box)): Bool =>
    match that
    | let c: Counter box => _env.exitcode(7)
    end
    true

class UsesReadsByte is Generic[ReadsByte]
  new create() => None

trait TakesByte
  fun matches(x: (U8 | U16 | String)): Bool =>
    match x
    | this => true
    else
      false
    end

  fun eq(that: U8): Bool

class NumberOrString is TakesByte
  new create() => None
  fun eq(that: (U8 | U16 | String)): Bool => true

class Anything is TakesByte
  new create() => None
  fun eq(that: Any box): Bool => true

actor Main
  new create(env: Env) =>
    let reads = Reads(env)
    if reads.matches(Counter) then env.exitcode(2) end
    if not reads.matches(Reads(env)) then env.exitcode(3) end

    for n in [as TakesByte: NumberOrString; Anything].values() do
      if not n.matches(U8(1)) then env.exitcode(4) end
      if n.matches(U16(1)) then env.exitcode(5) end
      if n.matches("1") then env.exitcode(6) end
    end

    let generic = UsesReadsByte
    if generic.matches(Counter, ReadsByte(env)) then env.exitcode(8) end
    if not generic.matches(U8(1), ReadsByte(env)) then env.exitcode(9) end
