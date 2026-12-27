// The members of a pattern's type have eq methods that take different types.
// Each value has to reach the eq of the pattern's object, stored as that eq
// takes it, whatever the other ones take.

class K
  let n: U8
  new val create(n': U8) => n = n'

interface TakesK
  fun eq(that: K tag): Bool
  fun takes_k(): None

interface TakesNumber
  fun eq(that: U8): Bool
  fun takes_number(): None

interface TakesNumberOrK
  fun eq(that: (U8 | K iso)): Bool
  fun takes_number_or_k(): None

interface TakesTuple
  fun eq(that: (None, U8)): Bool
  fun takes_tuple(): None

interface TakesTupleOrK
  fun eq(that: ((None, U8) | K iso)): Bool
  fun takes_tuple_or_k(): None

interface TakesNumberOrNone
  fun eq(that: (U8 | None)): Bool
  fun takes_number_or_none(): None

interface TakesNumberOrString
  fun eq(that: (U8 | String)): Bool
  fun takes_number_or_string(): None

class KOrNumber
  fun eq(that: (K tag | U8)): Bool =>
    match that | let n: U8 => n == 7 else false end
  fun takes_k() => None
  fun takes_number() => None

class NumberOrK
  fun eq(that: (U8 | K iso)): Bool =>
    match that | let n: U8 => n == 8 else false end
  fun takes_number_or_k() => None

class KOrTuple
  fun eq(that: (K tag | (None, U8))): Bool =>
    match that | (_, let n: U8) => n == 7 else false end
  fun takes_k() => None
  fun takes_tuple() => None

class TupleOrK
  fun eq(that: ((None, U8) | K iso)): Bool =>
    match that | (_, let n: U8) => n == 8 else false end
  fun takes_tuple_or_k() => None

class NumberOrNone
  fun eq(that: (U8 | None)): Bool =>
    match that | let n: U8 => n == 7 else false end
  fun takes_number_or_none() => None

class NumberOrString
  fun eq(that: (U8 | String)): Bool =>
    match that | let n: U8 => n == 8 else false end
  fun takes_number_or_string() => None

actor Main
  new create(env: Env) =>
    for n in [as U8: 7; 8].values() do
      env.out.print(n.string() + " number " +
        number(KOrNumber, n).string() + " " +
        number(NumberOrK, n).string())
      env.out.print(n.string() + " tuple " +
        tuple(KOrTuple, (None, n)).string() + " " +
        tuple(TupleOrK, (None, n)).string())
      env.out.print(n.string() + " part " +
        part(NumberOrNone, n).string() + " " +
        part(NumberOrString, n).string())
    end

  fun number(p: ((TakesK & TakesNumber) | TakesNumberOrK), x: U8): Bool =>
    match x | p => true else false end

  fun tuple(p: ((TakesK & TakesTuple) | TakesTupleOrK), x: (None, U8)): Bool =>
    match x | p => true else false end

  fun part(p: (TakesNumberOrNone | TakesNumberOrString), x: U8): Bool =>
    match x | p => true else false end
