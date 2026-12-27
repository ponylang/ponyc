// The compiler accepts any pattern for an unconstrained type parameter. This
// type argument makes the case unsafe: it could bind a tag as a ref. Without
// the error, the `as` would raise an error for a G ref, which it can convert
// safely.
class G

primitive P
  fun f[A](x: (G ref | A)): G ref ? =>
    x as G ref

actor Main
  new create(env: Env) =>
    try P.f[G tag](G)? end
