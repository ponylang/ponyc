// The compiler accepts any pattern for an unconstrained type parameter. This
// type argument makes the case unsafe: the compiler doesn't tell a G[X iso]
// from a G[X iso^] in a match yet (ponylang/ponyc#8005), so the case could bind
// a tag as a ref. Without the error, the `as` would raise an error for a G ref,
// which it can convert safely.
class X
class G[A: #any*]

primitive P
  fun f[A](x: (G[X iso^] ref | A)): G[X iso^] ref ? =>
    x as G[X iso^] ref

actor Main
  new create(env: Env) =>
    try P.f[G[X iso] tag](G[X iso^])? end
