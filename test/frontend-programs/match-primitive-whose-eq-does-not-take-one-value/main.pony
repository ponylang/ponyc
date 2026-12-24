// A pattern can't call an eq that doesn't take one argument.
primitive Zero
  fun eq(): Bool => true
  fun ne(): Bool => false

primitive Two
  fun eq(that: Two, more: U8 = 0): Bool => this is that
  fun ne(that: Two, more: U8 = 0): Bool => not eq(that)

actor Main
  new create(env: Env) =>
    none_taken(Zero)
    two_taken(Two)

  fun none_taken(x: (Zero | U8)) =>
    match x
    | Zero => None
    | let n: U8 => None
    end

  fun two_taken(x: (Two | U8)) =>
    match x
    | Two => None
    | let n: U8 => None
    end
