use @pony_exitcode[None](code: I32)

// With these type arguments, each object has the pattern's type as it is
// written. With others, the two would differ in a ^.
class iso C
class G[X: Any #any*]
trait T[X: Any #any*]
trait T2[X: Any #any] is T[X]
class K[X: Any #any*] is T[X]
class Both[X: Any #any] is (T[C iso^] & T2[X])
class D
class Two[X: Any #any*, Y: Any #any]
class H[X: Any #any]
  fun f(x: (Two[C iso^, D box] | Two[C iso, X])): None => None
interface I[X: Any #any]
  fun f(x: Two[X, D box]): None

primitive P
  fun class_arg[A: C #send*](x: (G[A] ref | None)): Bool =>
    match x | let y: G[C iso^] ref => true else false end

  fun trait_arg[A: C #send*](x: (K[A] ref | None)): Bool =>
    match x | let y: T[C iso^] ref => true else false end

  // Both[C iso] provides T[C iso] through T2.
  fun two_ways[A: Any #any](x: (Both[A] ref | None)): Bool =>
    match x | let y: T[C iso] ref => true else false end

  // A val->C iso^ and a val->C iso are both a C val.
  fun viewed[A: Any #read](x: (G[A->C iso^] ref | None)): Bool =>
    match x | let y: G[A->C iso] ref => true else false end

  // An H[D box] is an I[C iso], and a box->D ref is a D box.
  fun viewed_in_method[A: D #read](x: (H[A->D ref] ref | None)): Bool =>
    match x | let y: I[C iso] ref => true else false end

actor Main
  new create(env: Env) =>
    if not P.class_arg[C iso^](G[C iso^]) then
      @pony_exitcode(1)
    elseif not P.trait_arg[C iso^](K[C iso^]) then
      @pony_exitcode(2)
    elseif not P.two_ways[C iso](Both[C iso]) then
      @pony_exitcode(3)
    elseif not P.viewed[D val](G[C val]) then
      @pony_exitcode(4)
    elseif not P.viewed_in_method[D box](H[D box]) then
      @pony_exitcode(5)
    end
