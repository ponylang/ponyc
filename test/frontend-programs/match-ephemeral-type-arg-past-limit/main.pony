// The compiler lists the types with and without a ^ on each iso type in their
// type arguments, for up to 8 such types. For two types of one class it takes
// each type argument by itself. It needs no list if they differ only in a ^.
class C
class W[X]
trait T[X: #any*]

type Two[X: #any*] is (X, X)
type Four[X: #any*] is (Two[X], Two[X])
type Eight[X: #any*] is (Four[X], Four[X])

class Provides is T[(Eight[C iso], C iso, C ref)]
class ProvidesAll[X] is T[(Eight[C iso^], C iso)]
class Many[A, B, D, E, F, H]

primitive Accepted
  // 5 iso types in each, but one in each type argument.
  fun one_class(x: (Many[C iso, C iso, C iso, C iso, C iso, C ref] tag
    | Many[C iso, C iso, C iso, C iso, C iso, C val]))
  =>
    match x
    | let y: Many[C iso, C iso, C iso, C iso, C iso, C val] => None
    end

  // Past the limit, but W and C keep the types apart in every form.
  fun apart_in_every_form(x: (W[(Eight[C iso], W[U8])] tag
    | W[(Eight[C iso], C)]))
  =>
    match x | let y: W[(Eight[C iso], C)] => None end

primitive Rejected
  fun one_type_arg(x: (W[(Eight[C iso], C ref)] tag
    | W[(Eight[C iso], C val)]))
  =>
    match x | let y: W[(Eight[C iso], C val)] => None end

  fun two_definitions(x: (Provides tag | T[(Eight[C iso], C iso, C val)])) =>
    match x | let y: T[(Eight[C iso], C iso, C val)] => None end

  fun pattern_provides(x: (T[(Eight[C iso], C iso)] | None)) =>
    match x | let y: ProvidesAll[U8] => None end

actor Main
  new create(env: Env) => None
