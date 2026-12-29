class RenameBindings
  let _x: U32 = 1

  fun scale(by: U32, plus: U32 = 0): U32 =>
    (_x * by) + plus

  fun other(by: U32): U32 => by

  fun calls() =>
    scale(where by = 2, plus = 1)
    scale(where plus = 3, by /* by = */ =
      4)
    scale(5 where plus = 6)
    scale(where by = other(where by = 1))
    other(where by = 2)

  fun later(): {(): U32} val =>
    {()(_x) => _x}

  fun explicit(): {(): U32} val =>
    {()(_x = _x) => _x}

  fun nested(arg: U32): U32 =>
    let f = {()(arg): U32 =>
      let g = {()(arg): U32 => arg}
      g()
    }
    f()

  fun use_nested(): U32 => nested(where arg = 1)

  fun shared(obj: (RenameFirst | RenameSecond)): U32 =>
    obj.take(where amount = 2)

class RenameFirst
  fun take(amount: U32): U32 => amount

class RenameSecond
  fun take(amount: U32): U32 => amount

  fun partial_call(): U32 =>
    let obj: RenameBindings = RenameBindings
    let scale = obj~scale(where by = 1)
    scale(2)
