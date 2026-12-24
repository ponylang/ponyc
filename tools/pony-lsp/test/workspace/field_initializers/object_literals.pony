primitive _ObjectLiterals
  fun apply() =>
    object
      let first: U8 =
        if true then
          1
        else
          2
        end
      var second: U8 = first + 1
      fun get(): U8 => second
    end

  fun nested() =>
    object
      let outer: Any ref =
        object
          let inner: U8 = 5
          fun get(): U8 => inner
        end
      fun get() => None
    end

  fun only_fields() =>
    object
      let third: U8 =
        if true then 1 else 2 end
      var fourth: U8 = 3 + 4
    end

  fun captures(n: U8) =>
    let lambda = {()(a = n + 1): U8 => a }
    _take(lambda)
    _take({()(b: U8 = n): U8 => b })
    _take({()(n): U8 => n })
    _take({()(_ = object let x: U8 = 1 end) => None })

  fun _take(a: Any) => None

  fun actor_in_variable() =>
    let literal = object
      let fifth: U8 = 1
      be run() => None
    end
    _take(literal)
