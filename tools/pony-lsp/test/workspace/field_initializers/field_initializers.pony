"""
Fields with initializers. The compiler moves an initializer out of its field and
copies it into each constructor of the type.
"""

class _TwoConstructors
  let first: U8 =
    if true then
      1
    else
      2
    end
  let second: U8 = first
  let third: U8

  new create(arg: U8) =>
    third = arg

  new other() =>
    third = 1

class _NoConstructor
  var only: U8 =
    if true then
      1
    else
      2
    end

class _SpecializedConstructor[A: Any val]
  embed list: Array[U8] = Array[U8]

  new create(a: A) =>
    None

  new create(a: A) iftype A <: U8 =>
    None

primitive _ActorLiteral
  fun apply() =>
    object
      let field: U8 =
        if true then
          1
        else
          2
        end
      be run() => None
    end

class _WithDocstring
  let list: Array[U8] = [
    1
    2
  ]
  """
  The docstring comes after the initializer.
  """

  new create() => None
  new other() => None

class _WithLiterals
  let lambda: {(U8): U8} val =
    {(x: U8): U8 =>
      if x > 1 then
        x
      else
        1
      end
    }
  let actor_literal: Any tag =
    object
      let nested: U8 =
        if true then
          1
        else
          2
        end
      be run() => None
    end

  new create() => None
  new other() => None

class _WithCapture
  fun apply(n: U8): Any tag =>
    object
      let captured: U8 =
        if n > 1 then
          n
        else
          1
        end
      be run() => None
    end
