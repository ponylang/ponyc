use @pony_exitcode[None](code: I32)

// Types that inherit a specialization whose guard relates to the constraints of
// the method's type parameters. A clause follows from the others or contradicts
// them, or the guard changes a constraint's capability or makes a member of it
// redundant. _TTwice's guard always holds when both type arguments are String.
// _NTwoSets and _NTwiceTwoSets provide one trait under two sets of type
// arguments. _NTwoSets gets the specialization with a body from both sets, with
// different guards. _NTwiceTwoSets gets it from only one set. For each guard,
// the other set gives a declaration without a body, so the types that provide
// _NTwoSets and _NTwiceTwoSets write the method themselves. Calls through those
// two, _TBetween, _TwiceBetween, _NTwiceDefault and _NParameter go through a
// trait that inherits the specialization too.

trait val _TImplied[P: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: U8 and X <: U8 => 1

primitive _CImplied[P: Any val] is _TImplied[P]

trait val _TImpliedByMethod[P: Any val]
  fun f[X: Any val, Y: X](): U8 => 0
  fun f[X: Any val, Y: X](): U8 iftype X <: P and P <: U8 and Y <: U8 => 1

trait val _TBetween[Q: Any val] is _TImpliedByMethod[Q]

primitive _CImpliedByMethod[P: Any val] is _TBetween[P]

trait val _TContradicts[P: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: U8 and X <: String => 1

primitive _CContradicts[P: Any val] is _TContradicts[P]

trait val _TContradictsNested[P: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: Array[U8] val and X <: Array[String] val => 1

primitive _CContradictsNested[P: Any val] is _TContradictsNested[Array[P] val]

trait val _TCapability[P: Any #any]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype P <: U8 and Y <: X => 1

primitive _CCapability[P: Any #any] is _TCapability[P]

trait val _TTwice[P: Any #any, Q: Any #any]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype X <: P and Q <: X => 1

trait val _TwiceBetween[P: Any #any] is _TTwice[P, P]

primitive _CTwice is _TwiceBetween[String]

trait val _TTwiceTwoSets[P: Any #any, Q: Any #any, Z: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype Z <: String and X <: P and Q <: X
  fun f[X: P, Y: X](): U8 iftype Z <: U8 and X <: P and Q <: X =>
    iftype Z <: U8 then 1 else 2 end

trait val _NTwiceTwoSets[P: Any #any] is
  (_TTwiceTwoSets[P, P, String] & _TTwiceTwoSets[P, P, U8])
  fun f[X: P, Y: X](): U8 => 3

primitive _CTwiceTwoSets is _NTwiceTwoSets[String]
  fun f[X: String, Y: X](): U8 => 3
  fun f[X: String, Y: X](): U8 iftype X <: String => 1

primitive _IsU8
  fun apply[Z: Any val](): U8 => iftype Z <: U8 then 1 else 2 end

trait val _TTwiceDefault[P: Any #any, Q: Any #any, Z: Any val]
  fun f[X: P, Y: X](n: U8 = _IsU8[Z]()): U8 => 0
  fun f[X: P, Y: X](n: U8 = _IsU8[Z]()): U8 iftype X <: P and Q <: X => n

trait val _NTwiceDefault[P: Any #any, Z: Any val] is _TTwiceDefault[P, P, Z]

primitive _CTwiceDefaultU8 is _NTwiceDefault[String, U8]

primitive _CTwiceDefaultU16 is _NTwiceDefault[String, U16]

trait val _TParameter[P: Any val]
  fun f[X: P](x: X, n: U8): (X, U8) => (x, n)
  fun f[X: P](x: X, n: U8): (X, U8) iftype P <: U8 and X <: U8 => (x, n + 1)

trait val _NParameter[P: Any val] is _TParameter[P]

primitive _CParameter[P: Any val] is _NParameter[P]

primitive _CParameterU8 is _NParameter[U8]

trait val _TRedundant[P: Any val]
  fun f[X: (P | Stringable val)](): U8 => 0
  fun f[X: (P | Stringable val)](): U8 iftype P <: U8 and X <: Stringable val =>
    1

primitive _CRedundant[P: Any val] is _TRedundant[P]

trait val _TDefault[P: Any val]
  fun f[X: P](n: U8 = 7): U8 => n
  fun f[X: P](n: U8 = 7): U8 iftype P <: U8 and X <: U8 => n + 1

primitive _CDefault[P: Any val] is _TDefault[P]

trait val _TTwoSets[P: Any val, A: Any val, Z: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype Z <: String and P <: U8 and X <: U8
  fun f[X: P](): U8 iftype P <: A and X <: A => iftype A <: U8 then 1 else 2 end
  fun f[X: P](): U8 iftype Z <: U8 and P <: String and X <: String

trait val _NTwoSets[P: Any val] is
  (_TTwoSets[P, U8, U8] & _TTwoSets[P, String, String])
  fun f[X: P](): U8 => 3

primitive _CTwoSets[P: Any val] is _NTwoSets[P]
  fun f[X: P](): U8 => 3
  fun f[X: P](): U8 iftype P <: U8 and X <: U8 => 1
  fun f[X: P](): U8 iftype P <: String and X <: String => 2

class val _NotStringable

primitive _Convert
  fun implied[P: Any val](c: _CImplied[P]): _TImplied[P] => c

actor Main
  new create(env: Env) =>
    let implied_u8 = _Convert.implied[U8](_CImplied[U8])
    let implied_u16 = _Convert.implied[U16](_CImplied[U16])
    let by_method: _TImpliedByMethod[U8] = _CImpliedByMethod[U8]
    let contradicts: _TContradicts[U8] = _CContradicts[U8]
    let twice: _TTwice[String, String] = _CTwice
    let between: _TBetween[U8] = _CImpliedByMethod[U8]
    let twice_between: _TwiceBetween[String] = _CTwice
    let default_u8: _NTwiceDefault[String, U8] = _CTwiceDefaultU8
    let default_u16: _NTwiceDefault[String, U16] = _CTwiceDefaultU16
    let parameter: _NParameter[U8] = _CParameter[U8]
    let parameter_u8: _NParameter[U8] = _CParameterU8
    let parameter_u16: _NParameter[U16] = _CParameter[U16]
    let twice_two_sets: _NTwiceTwoSets[String] = _CTwiceTwoSets
    let two_sets_u8: _NTwoSets[U8] = _CTwoSets[U8]
    let two_sets_string: _NTwoSets[String] = _CTwoSets[String]
    let two_sets_u16: _NTwoSets[U16] = _CTwoSets[U16]

    let results = [as Bool:
      _CImplied[U8].f[U8]() == 1
      implied_u8.f[U8]() == 1
      _CImplied[U16].f[U16]() == 0
      implied_u16.f[U16]() == 0
      _CImpliedByMethod[U8].f[U8, U8]() == 1
      by_method.f[U8, U8]() == 1
      _CImpliedByMethod[U8].f[U16, U16]() == 0
      by_method.f[U16, U16]() == 0
      between.f[U8, U8]() == 1
      between.f[U16, U16]() == 0
      _CContradicts[U8].f[U8]() == 0
      contradicts.f[U8]() == 0
      _CContradicts[String].f[String]() == 0
      _CContradictsNested[U8].f[Array[U8] val]() == 0
      _CCapability[U8].f[U8, U8]() == 1
      _CCapability[_NotStringable ref].f[
        _NotStringable ref, _NotStringable ref]() == 0
      _CTwice.f[String, String]() == 1
      twice.f[String, String]() == 1
      twice_between.f[String, String]() == 1
      twice_two_sets.f[String, String]() == 1
      _CTwiceDefaultU8.f[String, String]() == 1
      _CTwiceDefaultU16.f[String, String]() == 2
      default_u8.f[String, String]() == 1
      default_u8.f[String, String](5) == 5
      default_u16.f[String, String]() == 2
      parameter.f[U8](4, 2)._2 == 3
      parameter_u8.f[U8](4, 2)._2 == 3
      parameter_u16.f[U16](4, 2)._2 == 2
      _CRedundant[U8].f[String]() == 1
      _CRedundant[U16].f[String]() == 0
      _CDefault[U8].f[U8]() == 8
      _CDefault[U16].f[U16]() == 7
      two_sets_u8.f[U8]() == 1
      two_sets_string.f[String]() == 2
      two_sets_u16.f[U16]() == 3
    ]

    for (i, ok) in results.pairs() do
      if not ok then
        @pony_exitcode(I32(1) + i.i32())
        return
      end
    end
