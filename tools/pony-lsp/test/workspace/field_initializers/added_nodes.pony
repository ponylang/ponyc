class _InLiterals
  fun one_letter_names(): Any =>
    let o = object
      let k: U8 = 1 + 1
      let j: Array[U8] = [2; 2]
      fun apply(): U8 => k
    end
    o

  fun without_methods() =>
    let o = object
      let k: U8 = 1 + 1
    end

  fun used_variable(n: U8) =>
    let o = object
      fun apply(): U8 =>
        n + 1
    end

  fun used_in_actor(n: U8) =>
    let o = object
      let k: U8 = n + 1
      be run() => None
    end

  fun captures(n: U8) =>
    let l = {()(a = n + 1, _ = n + 2, b /* : */ : U8 = n + 3): U8 =>
      a + b
    }

  fun type_argument() =>
    let a = [as {(U8): U8} val: {(x: U8): U8 => x }]

class _LiteralInField
  let field: Any ref =
    object
      let k: U8 = 1 + 1
    end

  new create() => None
  new other() => None

class _Operator
  let sum: U8 = 1 + 1

  fun generic[A: Any val](a: A): Any =>
    object
      let k: A = a
    end

  fun used_twice(n: U8) =>
    let o = object
      be apply() => run(n)
      be run(x: U8) => None
    end
