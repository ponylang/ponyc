primitive P
  fun f[A, B: Any ref](x: (A | B)): String =>
    match x
    | let c: B => "C"
    else
      "else"
    end
