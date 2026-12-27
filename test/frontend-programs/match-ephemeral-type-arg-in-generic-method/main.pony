// A pair with a type parameter is an error where the method is defined when no
// type argument can make the pattern match. No code uses these methods.
class C

class G[X: #any*, Y]
trait T[X: #any*]
class K[X] is T[C iso]
trait Pair[X, Y]
class Bang[X, Y] is Pair[G[X!, U8], Y]
class Hold[X]
interface Methods[X, Y, Z]
  fun first(): (G[X!, U8] | G[Y, U8])
  fun second(): G[Z, U8]

interface Method[X]
  fun f(): G[X, U8] val
class Has[A]
  fun f(): G[C iso^, U8] val => f()

primitive P
  fun pattern_provides[A](x: (T[C iso^] | None)) =>
    match x | let y: K[A] => None end

  // Bang[C iso^, A] provides Pair[G[C iso, U8], A].
  fun through_an_alias[A](x: (Bang[C iso, A] tag | None)) =>
    match x | let y: Pair[G[C iso, U8], A] => None end

  // The two interfaces have the same methods when C has a ^ in one place.
  fun type_args_together[A](x: (Hold[Methods[C iso, None, A]] tag | None)) =>
    match x | let y: Hold[Methods[None, C iso, A]] => None end

  // The ^ is in the type of a method.
  fun method_type[A](x: (Has[A] | None)) =>
    match x | let y: Method[C iso] => None end

  // The ^ is on a type argument beside the type parameter.
  fun operand_ephemeral[A](x: (G[C iso^, A] | None)) =>
    match x | let y: G[C iso, A] => None end

  fun pattern_ephemeral[A](x: (G[C iso, A] | None)) =>
    match x | let y: G[C iso^, A] => None end

  // The ^ is in a tuple with a view.
  fun beside_this(x: (G[(C iso^, this->C ref), U8] box | None)) =>
    match x | let y: G[(C iso, this->C ref), U8] box => None end

// Another class could provide both traits.
primitive Accepted
  fun beside_this(x: (T[(C iso^, this->C ref)] box | None)) =>
    match x | let y: T[(C iso, this->C ref)] box => None end

actor Main
  new create(env: Env) => None
