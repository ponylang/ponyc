// The types in each match hold an iso type in a type argument. A type that can
// take a ^ or not must not make the match an error when something else decides
// it, or when the capabilities fit.
class X
class Y

trait T[A: #any*]
  fun ref name(): String

class IsY is T[Y iso]
  fun ref name(): String => "IsY"

// A recursive alias that holds a ^.
class B[A: #any*]
type Rec is (None | X iso^ | B[Rec])

class IsRec is T[Rec]
  fun ref name(): String => "IsRec"

// The result types of the two interfaces differ in a ^. Plain and Eph are two
// definitions, so they are also two types at run time.
interface Plain
  fun f(): X iso
interface Eph
  fun f(): X iso^

class IsPlain[A] is T[Plain]
  fun ref name(): String => "IsPlain"
class IsEph is T[Eph]
  fun ref name(): String => "IsEph"

class G[A: #any*]

interface Pair[A, D]
  fun ref get(): (G[A] | G[D] | None)

class NoPair
  fun ref get(): None => None

trait Marker
  fun ref mark(): String

trait Nine[A, D, E, F, H, I, J, K, L]
  fun ref nine(): String

class HasNine is (Marker & Nine[X iso, X iso, X iso, X iso, X iso, X iso,
  X iso, X iso, X iso])
  fun ref mark(): String => "marker"
  fun ref nine(): String => "nine"

class NoMarker
  fun ref other() => None

class Lines is Iterator[String iso^]
  fun ref has_next(): Bool => false
  fun ref next(): String iso^ => recover String end

primitive Match
  fun recursive_alias(x: (IsRec tag | IsY)): String =>
    match x
    | let t: T[Y iso] => t.name()
    else
      "not a T[Y iso]"
    end

  fun other_methods(x: (IsPlain[X iso] tag | IsEph)): String =>
    match x
    | let t: T[Eph] => t.name()
    else
      "not a T[Eph]"
    end

  fun type_args_apart(x: (Pair[(X iso, X ref), (X iso, X ref)] | None))
    : String
  =>
    match x
    | let p: Pair[(X iso, X val), (X iso, X val)] => "pair"
    else
      "none"
    end

  fun nine_iso_types(x: (Marker | NoMarker)): String =>
    match x
    | let n: Nine[X iso, X iso, X iso, X iso, X iso, X iso, X iso, X iso,
      X iso] => n.nine()
    else
      "not nine"
    end

  fun type_param[A: Any #any](x: G[A^]): String =>
    match x
    | let g: G[A] => "G"
    else
      "none"
    end

  fun class_beside_its_trait(x: (Iterator[String iso] | Lines | None))
    : String
  =>
    match x
    | let l: Lines => "lines"
    | let i: Iterator[String iso] => "iterator"
    | None => "none"
    end

actor Main
  new create(env: Env) =>
    env.out.print(Match.recursive_alias(IsRec))
    env.out.print(Match.recursive_alias(IsY))
    env.out.print(Match.other_methods(IsPlain[X iso]))
    env.out.print(Match.other_methods(IsEph))
    env.out.print(Match.type_args_apart(None))
    env.out.print(Match.nine_iso_types(HasNine))
    env.out.print(Match.nine_iso_types(NoMarker))
    env.out.print(Match.type_param[U8](G[U8]))
    env.out.print(Match.class_beside_its_trait(None))
    env.out.print(Match.class_beside_its_trait(Lines))
