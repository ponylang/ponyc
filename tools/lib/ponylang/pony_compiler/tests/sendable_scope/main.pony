class Narrowing[A, B]
  fun narrowed(
    a: A,
    b: B,
    array: Array[A] val,
    pair: (A, U8),
    view: this->A)
    : U8
  =>
    iftype A <: Any val then
      1
    else
      2
    end

  fun no_value(a: A) =>
    let b = consume a

actor Main
  new create(env: Env) =>
    None
