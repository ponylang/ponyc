// With U8 for B, (B | U8) and (U8 | B) are unions of U8 with itself, which
// must be the plain U8. One member is the type parameter and the other is
// written as U8, in either order. The program must compile and print "written"
// twice.
primitive P
  fun parameter_first[B: Any val](b: B): String =>
    let x: (B | U8) = b
    match x
    | let y: U8 => "written"
    else "other" end

  fun written_first[B: Any val](b: B): String =>
    let x: (U8 | B) = b
    match x
    | let y: U8 => "written"
    else "other" end

actor Main
  new create(env: Env) =>
    env.out.print(P.parameter_first[U8](1))
    env.out.print(P.written_first[U8](1))
