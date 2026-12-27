use @printf[I32](fmt: Pointer[U8] tag, ...)

// A G[X iso!] is a G[X tag], and a G[X trn!] is a G[X box]. In generic code, a
// G[A!] is one of these. So an object that generic code makes as a G[A!] can be
// held as the other one, and each call has to run its method.
class X

primitive P[A]

trait Named
  fun name(): String

trait T[A] is Named
  fun name(): String

class G[A] is T[A]
  let _n: String
  new create(n: String) => _n = n
  fun name(): String => _n
  fun ref same(other: G[A]): G[A] => other

interface tag Ping
  be ping()

actor Act[A: Any #send]
  let _n: String
  new create(n: String) => _n = n
  be ping() => @printf("%s\n".cstring(), _n.cstring())
  be pair(p: (A, U64)) =>
    @printf("%s with pair %lu\n".cstring(), _n.cstring(), p._2)
  be maybe(p: (A | None)) =>
    let which = if p is None then "None" else "object" end
    @printf("%s with %s\n".cstring(), _n.cstring(), which.cstring())

primitive Make[A: Any #any]
  fun apply(n: String): G[A!] => G[A!](n)
  fun trait_of(n: String): T[A!] => G[A!](n)
  fun primitive_of(): P[A!] => P[A!]

primitive MakeAct[A: Any #send]
  fun apply(n: String): Act[A!] => Act[A!](n)

actor Main
  new create(env: Env) =>
    let t: G[X tag] = Make[X iso]("class tag")
    let b: G[X box] = Make[X trn]("class box")
    @printf("%s\n".cstring(), t.name().cstring())
    @printf("%s\n".cstring(), b.name().cstring())
    @printf("%s\n".cstring(), t.same(G[X tag]("same tag")).name().cstring())
    let tt: T[X tag] = Make[X iso].trait_of("trait tag")
    let tb: T[X box] = Make[X trn].trait_of("trait box")
    @printf("%s\n".cstring(), tt.name().cstring())
    @printf("%s\n".cstring(), tb.name().cstring())

    for x in [as Any ref: t; b; tt; tb].values() do
      match x
      | let y: G[X tag] => @printf("is tag\n".cstring())
      | let y: G[X box] => @printf("is box\n".cstring())
      else
        @printf("neither\n".cstring())
      end
    end

    let p: P[X tag] = Make[X iso].primitive_of()
    @printf("%s\n".cstring(),
      (if p is P[X tag] then "same" else "other" end).cstring())
    @printf("%s\n".cstring(),
      (if (digestof p) == (digestof P[X tag]) then "same digest"
      else "other digest" end).cstring())

    let a: Act[X tag] = MakeAct[X iso]("actor")
    a.ping()
    a.pair((X, 2))
    a.maybe(X)
    a.maybe(None)
