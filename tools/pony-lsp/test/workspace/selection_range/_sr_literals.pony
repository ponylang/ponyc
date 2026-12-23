trait _SrLiteralTrait
  fun inherited(): U32 =>
    1

class _SrLiterals
  fun with_lambda(): {(U32): U32} val =>
    let k: U32 = 1
    {(n: U32): U32 =>
      if n > 1 then
        n
      else
        2
      end
    }

  fun with_object(): Stringable =>
    object is Stringable
      fun string(): String iso^ =>
        let f = {(): String =>
          "a"
        }
        f().clone()
    end

  fun with_inherited(): _SrLiteralTrait val =>
    object is _SrLiteralTrait
      fun own(): U32 =>
        2
    end

  fun with_constructor(): Any val =>
    object
      fun value(): U32 => 1
      new make() =>
        if true then
          None
        end
    end

  fun with_inferred(): U32 =>
    _apply({(x) =>
      x + 1
    })

  fun with_partial(): {(): U32} =>
    this~with_inferred()

  fun _apply(f: {(U32): U32} val): U32 =>
    f(1)

class _SrLiteralsEnd
