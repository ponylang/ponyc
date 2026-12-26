// The types in each match differ in a capability, and also have many iso types
// in their type arguments. The match must compile and tell them apart, also in
// a generic method and wherever the type argument that differs is.
class C
class W[X]
class G[A, B, D, E, F, H, I]
trait T[A, B, D, E, F]
class K[A, B, D, E, F] is T[A, B, D, E, F]
class Pair[X, Y]
type Five is (C iso, C iso, C iso, C iso, C iso)
type FiveOf[X] is (X, X, X, X, X)

class Other
trait Provided[X, Y]
class Provides[X: Any #any, Y: Any #any] is Provided[W[X!], Y]

interface Plain[X, Y]
  fun f(): (W[X], W[Y])
interface Bang[X, Y]
  fun f(): (W[X!], W[Y])
class Three[X, Y, Z: #any*]

trait T0[X, A, B, D, E, F]
trait T1[X, A, B, D, E, F] is T0[X, A, B, D, E, F]
trait T2[X, A, B, D, E, F] is T1[X, A, B, D, E, F]
trait T3[X, A, B, D, E, F] is T2[X, A, B, D, E, F]
class Deep[X, A, B, D, E, F] is T3[X, A, B, D, E, F]
type Many[X, Y] is G[X, C iso, C iso, C iso, C iso, C iso, W[Y] val]

primitive Generic
  fun one_definition[X: Any val](x: (Many[X, C val] val | Many[X, C ref] ref))
    : String
  =>
    match x
    | let y: Many[X, C val] val => "val"
    | let y: Many[X, C ref] ref => "ref"
    end

  fun in_a_tuple[X: Any val](
    x: (Pair[(X, C iso, C iso, C iso, C iso), W[C val]] val
      | Pair[(X, C iso, C iso, C iso, C iso), W[C ref]] ref))
    : String
  =>
    match x
    | let y: Pair[(X, C iso, C iso, C iso, C iso), W[C val]] val => "val"
    | let y: Pair[(X, C iso, C iso, C iso, C iso), W[C ref]] ref => "ref"
    end

  fun two_definitions[X: Any val](
    x: (K[X, C iso, C iso, C iso, W[C val]] val
      | K[X, C iso, C iso, C iso, W[C ref]] tag))
    : String
  =>
    match x
    | let y: T[X, C iso, C iso, C iso, W[C val]] val => "val"
    else
      "other"
    end

  // The second type arguments differ in every form. The tuples have ten iso
  // types together.
  fun beside_a_tuple[X: Any val](
    x: (Three[(X, C iso, C iso, C iso, C iso, C iso), Bang[C iso, X], C iso] tag
      | Three[(X, C iso, C iso, C iso, C iso, C iso), Plain[C ref, X], C iso^]
        val))
    : String
  =>
    match x
    | let y: Three[(X, C iso, C iso, C iso, C iso, C iso), Plain[C ref, X],
      C iso^] val => "val"
    else
      "other"
    end

  // Ten iso types, but C and Other differ in every form.
  fun other_class[X: Any #any](
    x: (Provides[FiveOf[C iso], X] tag
      | Provided[W[FiveOf[Other iso]], X] ref))
    : String
  =>
    match x
    | let y: Provided[W[FiveOf[Other iso]], X] ref => "ref"
    else
      "other"
    end

  fun many_traits[X: Any val](
    x: (Deep[X, C iso, C iso, C iso, C iso, W[C val]] val
      | Deep[X, C iso, C iso, C iso, C iso, W[C ref]] tag))
    : String
  =>
    match x
    | let y: T0[X, C iso, C iso, C iso, C iso, W[C val]] val => "val"
    else
      "other"
    end

primitive Order
  fun first(x: (Pair[C val, Five] val | Pair[C ref, Five] ref)): String =>
    match x
    | let y: Pair[C val, Five] val => "val"
    | let y: Pair[C ref, Five] ref => "ref"
    end

  fun last(x: (Pair[Five, C val] val | Pair[Five, C ref] ref)): String =>
    match x
    | let y: Pair[Five, C val] val => "val"
    | let y: Pair[Five, C ref] ref => "ref"
    end

class FallThrough
  var _kept: (Any ref | None) = None

  fun ref _keep(x: Any ref): Bool =>
    _kept = x
    false

  fun ref apply[X: Any val](x: (Many[X, C val] iso | Many[X, C ref] iso))
    : String
  =>
    match consume x
    | let y: Many[X, C val] ref if _keep(y) => "val"
    | let y: Many[X, C ref] iso => "ref"
    else
      "none"
    end

  fun ref many_traits[X: Any val](
    x: (Deep[X, C iso, C iso, C iso, C iso, W[C val]] iso
      | Deep[X, C iso, C iso, C iso, C iso, W[C ref]] iso))
    : String
  =>
    match consume x
    | let y: T0[X, C iso, C iso, C iso, C iso, W[C val]] ref if _keep(y) =>
      "val"
    | let y: Deep[X, C iso, C iso, C iso, C iso, W[C ref]] iso => "ref"
    else
      "none"
    end

actor Main
  new create(env: Env) =>
    env.out.print(Generic.one_definition[U8](
      recover val Many[U8, C val] end))
    env.out.print(Generic.one_definition[U8](Many[U8, C ref]))
    env.out.print(Generic.in_a_tuple[U8](
      recover val Pair[(U8, C iso, C iso, C iso, C iso), W[C val]] end))
    env.out.print(Generic.in_a_tuple[U8](
      Pair[(U8, C iso, C iso, C iso, C iso), W[C ref]]))
    env.out.print(Generic.two_definitions[U8](
      recover val K[U8, C iso, C iso, C iso, W[C val]] end))
    env.out.print(Generic.two_definitions[U8](
      K[U8, C iso, C iso, C iso, W[C ref]]))
    env.out.print(Generic.beside_a_tuple[U8](
      Three[(U8, C iso, C iso, C iso, C iso, C iso), Bang[C iso, U8], C iso]))
    env.out.print(Generic.other_class[U8](Provides[FiveOf[C iso], U8]))
    env.out.print(Generic.many_traits[U8](
      recover val Deep[U8, C iso, C iso, C iso, C iso, W[C val]] end))
    env.out.print(Generic.many_traits[U8](
      Deep[U8, C iso, C iso, C iso, C iso, W[C ref]]))
    env.out.print(Order.first(recover val Pair[C val, Five] end))
    env.out.print(Order.first(Pair[C ref, Five]))
    env.out.print(Order.last(recover val Pair[Five, C val] end))
    env.out.print(Order.last(Pair[Five, C ref]))
    env.out.print(FallThrough[U8](recover Many[U8, C ref] end))
    env.out.print(FallThrough[U8](recover Many[U8, C val] end))
    env.out.print(FallThrough.many_traits[U8](
      recover Deep[U8, C iso, C iso, C iso, C iso, W[C ref]] end))
