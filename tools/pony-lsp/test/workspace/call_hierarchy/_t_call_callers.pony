primitive _TCallTarget
  fun target(): U32 => 1

class _TCallInitializers
  let _a: U32 = _TCallTarget.target()
  let _b: {(): U32} val = {() => _TCallTarget.target()}

  new create() =>
    None

  new other() =>
    _TCallTarget.target()

class _TCallInitializerOnly
  let _a: U32 = _TCallTarget.target()

trait _TCallInheritedLambda
  fun inherited(): U32 =>
    let f = {(): U32 => _TCallTarget.target()}
    f()

class _TCallInheritsLambda is _TCallInheritedLambda

class _TCallLambdas[A: Any val]
  fun nested(): U32 =>
    let f = {(x: U32): U32 =>
      let g = {(): U32 => _TCallTarget.target()}
      x + g()}
    f(_TCallTarget.target())

  fun generic(a: A): U32 =>
    let f = {(b: A): U32 => _TCallTarget.target()}
    f(a)

  fun partial_application(): U32 =>
    let f = _TCallTarget~target()
    f()

  fun object_literal(): U32 =>
    let o =
      object
        let field: U32 = _TCallTarget.target()

        fun in_object(): U32 =>
          let f = {(): U32 => _TCallTarget.target()}
          f() + _TCallTarget.target()
      end
    o.in_object()

  fun returned(): {(): U32} val =>
    {() => _TCallTarget.target()}

  fun specialized(): U32 =>
    0

  fun specialized(): U32 iftype A <: U8 =>
    _TCallTarget.target()

  fun actor_literal(): Any tag =>
    object
      let field: U32 = _TCallTarget.target()

      be behavior() =>
        _TCallTarget.target()
    end

  fun default_value(f: {(): U32} val = {() => _TCallTarget.target()}) =>
    None

  fun with_this(f: {(this->A!): U32} val, a: A) =>
    f(a)

  fun applied(x: U32, y: U32 = _TCallTarget.target()): U32 =>
    x + y

  fun partial_default(): U32 =>
    let f = this~applied(1)
    f()

primitive _TCallRecursiveDefault
  fun apply(k: {(): U8} val = {() => _TCallRecursiveDefault~apply()()}): U8 =>
    k()

class _TCallSpecialized
  fun call_specialized(x: _TCallLambdas[U8]): U32 =>
    x.specialized()
