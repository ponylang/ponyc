// Each type argument gives these methods their own code. T.f's case is unsafe
// for two of its three type arguments, so it is reported for both. Copy
// inherits the method, and one report covers its C box and P's. Q.f's match
// type is the same for both of its type arguments, but its pattern type isn't,
// so that case is reported twice too. Q.g has two unsafe cases with the same
// types on one line, and both are reported.
class C
class G[A]

trait T
  fun f[A](x: (A | C ref)): String =>
    match x
    | let r: C ref => "ref"
    else
      "else"
    end

primitive P is T
primitive Copy is T

primitive Q
  fun f[A, B](x: (A | C ref | G[U8] ref | G[U16] ref)): String =>
    match x
    | let r: (C ref | G[B] ref) => "ref"
    else
      "else"
    end

  fun g[A](x: (A | C ref), y: (A | C ref)): (U8 | None) =>
    match x | let r: C ref => 1 else match y | let r: C ref => 2 end end

actor Main
  new create(env: Env) =>
    P.f[C box](C)
    P.f[C tag](C)
    P.f[U8](C)
    Copy.f[C box](C)
    Q.f[C box, U8](C)
    Q.f[C box, U16](C)
    Q.g[C box](C, C)
