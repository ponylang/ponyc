use @pony_exitcode[None](code: I32)

// Each function in P compiles for a type parameter that can be `iso` or `trn`,
// so each must also succeed when the type argument is `Inner iso` or
// `Inner trn`. Each check sets one bit of the exit code.

class Inner

type Eph[X] is X^

primitive P
  fun box_arrow[T: Inner #send](x: T): Bool =>
    match consume x
    | let y: box->T^ => true
    end

  fun any_box_arrow[T: Inner #any](x: T): Bool =>
    match consume x
    | let y: box->T^ => true
    end

  fun val_arrow[T: Inner #send](x: T): Bool =>
    match consume x
    | let y: val->T^ => true
    end

  fun this_arrow[T: Inner #send](x: T): Bool =>
    match consume x
    | let y: this->T^ => true
    end

  fun share_left[B: Any #share, T: Inner #send](x: (Inner val | None))
    : Bool
  =>
    match x
    | let y: (B->T^ | None) => true
    else
      false
    end

  fun aliased[T: Inner #send](x: T): Bool =>
    match consume x
    | let y: Eph[T!] => true
    end

  fun plain[T: Inner #send](x: T): Bool =>
    match consume x
    | let y: T => true
    end

  fun cast[T: Inner #send](x: (T | None)): Bool =>
    try
      (consume x) as T^
      true
    else
      false
    end

actor Main
  new create(env: Env) =>
    var code: I32 = 0

    if P.box_arrow[Inner iso](recover Inner end) then code = code or 1 end
    if P.val_arrow[Inner iso](recover Inner end) then code = code or 2 end
    if P.this_arrow[Inner iso](recover Inner end) then code = code or 4 end
    if P.share_left[Inner val, Inner iso](recover Inner end) then
      code = code or 8
    end
    if P.aliased[Inner iso](recover Inner end) then code = code or 16 end
    if P.plain[Inner iso](recover Inner end) then code = code or 32 end
    if P.cast[Inner iso](recover Inner end) then code = code or 64 end
    if P.any_box_arrow[Inner trn](recover Inner end) then code = code or 128 end

    @pony_exitcode(code)
