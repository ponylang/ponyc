interface \nodoc\ _Go
  fun box apply(n: USize, step: USize = 2, applies: _Applies): USize

class \nodoc\ _Applies
  var _next: (_Go | None) = None

  fun ref setup() => _next = this~go()

  fun box go(n: USize, step: USize = 1, applies: _Applies): USize =>
    // This allocation makes the method one that can collect. The optimizer
    // could move an array of a constant size to the stack.
    let array = Array[USize]((n % 8) + 64)
    if n < step then return array.size() + 42 end
    match applies._next
    | let next: _Go => next(n - step where applies = applies)
    else
      0
    end
