// The type arguments of each type hold many iso types together. The matches in
// Rejected can't match, because one of the two types has a ^ on eight or nine of
// them.
class C
class W[X]
class G[X: #any*, Y]
trait T[X: #any*]

type Two[X: #any*] is (X, X)
type Four[X: #any*] is (Two[X], Two[X])
type Eight[X: #any*] is (Four[X], Four[X])

class Provides is T[(Eight[C iso], C iso, C ref)]
class ProvidesAll[X] is T[(Eight[C iso^], C iso)]
class Many[A, B, D, E, F, H]

primitive Accepted
  fun one_class(x: (Many[C iso, C iso, C iso, C iso, C iso, C ref] tag
    | Many[C iso, C iso, C iso, C iso, C iso, C val]))
  =>
    match x
    | let y: Many[C iso, C iso, C iso, C iso, C iso, C val] => None
    end

  fun other_type(x: (W[(Eight[C iso], W[U8])] tag
    | W[(Eight[C iso], C)]))
  =>
    match x | let y: W[(Eight[C iso], C)] => None end

  fun one_type_arg(x: (W[(Eight[C iso], C ref)] tag
    | W[(Eight[C iso], C val)]))
  =>
    match x | let y: W[(Eight[C iso], C val)] => None end

  fun two_definitions(x: (Provides tag | T[(Eight[C iso], C iso, C val)])) =>
    match x | let y: T[(Eight[C iso], C iso, C val)] => None end

primitive Rejected
  fun pattern_provides(x: (T[(Eight[C iso], C iso)] | None)) =>
    match x | let y: ProvidesAll[U8] => None end

  fun beside_type_param[A](x: (G[(Eight[C iso^], C iso^), A] | None)) =>
    match x | let y: G[(Eight[C iso], C iso), A] => None end

actor Main
  new create(env: Env) => None
