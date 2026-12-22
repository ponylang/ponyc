// An alias for an intersection can be the first member of another
// intersection. The members after it still count: `q` is a method of the last
// member, and a type that isn't a `K` doesn't match.
interface I
  fun box o(): U32

interface J
  fun box p(): U32

interface K
  fun box q(): U32

type AB is (I val & J val)
type ABRef is (I ref & J ref)
type Again is AB
type Cap[A: Any val] is (Has[A] val & J val)

interface Has[A: Any val]
  fun box o(): A

class val C
  new val create() => None
  fun box o(): U32 => 1
  fun box p(): U32 => 2
  fun box q(): U32 => 3

class val OnlyAB is (I & J)
  new val create() => None
  fun box o(): U32 => 1
  fun box p(): U32 => 2

class RefHolder
  let x: (ABRef & K ref) = recover ref C2 end

  fun box viewpoint(): U32 => x.o() + x.p() + x.q()

class C2 is (I & J & K)
  fun box o(): U32 => 1
  fun box p(): U32 => 2
  fun box q(): U32 => 3

class Views[A: Any #read]
  let x: (A->ABRef & A->K ref)

  new create(x': (A->ABRef & A->K ref)) => x = x'
  fun box get(): this->(A->ABRef & A->K ref) => x

class Holder[A: Any val]
  let x: (AB & K val)
  let y: (Cap[A] & K val)

  new create(x': (AB & K val), y': (Cap[A] & K val)) =>
    x = x'
    y = y'

  fun box field(): U32 => x.o() + x.p() + x.q()
  fun box generic(): (A, U32) => (y.o(), y.p() + y.q())

trait Narrows[T: Any val]
  fun box g(t: T): U32 =>
    iftype T <: K val then
      let u = t
      u.q()
    else
      0
    end

  fun box h(t: T): U32 =>
    let u = iftype T <: K val then t else return 0 end
    u.q()

class WithAlias is Narrows[(AB & K val)]
class WithAliasOnly is Narrows[AB]

primitive P
  fun local(c: C): U32 =>
    let x: (AB & K val) = c
    x.o() + x.p() + x.q()

  fun alias_of_alias(c: C): U32 =>
    let x: (Again & K val) = c
    x.o() + x.p() + x.q()

  fun tuple(t: ((AB & K val), U32)): U32 =>
    t._1.o() + t._1.p() + t._1.q()

  fun union(x: ((AB & K val) | None)): U32 =>
    match x
    | let y: (AB & K val) => y.o() + y.p() + y.q()
    | None => 0
    end

  fun generic_viewpoint[A: Any #read](v: Views[A]): U32 =>
    v.get().o() + v.get().p() + v.get().q()

  fun is_k(x: Any val): String =>
    match x
    | let _: (AB & K val) => "K"
    else
      "not K"
    end

actor Main
  new create(env: Env) =>
    let c = C
    env.out.print("local " + P.local(c).string())
    env.out.print("alias of an alias " + P.alias_of_alias(c).string())
    env.out.print("tuple " + P.tuple((c, 0)).string())
    env.out.print("union " + P.union(c).string())
    env.out.print("match " + P.is_k(c) + ", " + P.is_k(OnlyAB))
    env.out.print("viewpoint " + RefHolder.viewpoint().string())

    env.out.print("generic viewpoint " +
      P.generic_viewpoint[Any box](Views[Any box](recover box C2 end)).string())

    let h = Holder[U32](c, c)
    env.out.print("field " + h.field().string())
    (let a, let b) = h.generic()
    env.out.print("generic " + (a + b).string())

    env.out.print("inherited " + (WithAlias.g(c) + WithAlias.h(c)).string())
    env.out.print("inherited, not a K " +
      (WithAliasOnly.g(c) + WithAliasOnly.h(c)).string())
