use @pony_exitcode[None](code: I32)

// G[String iso!] is another type than G[String iso], and G[String trn!] is
// another type than G[String trn], so a value of the first never matches the
// second. Each check sets one bit of the exit code.

class G[A]

class Make[A]
  fun plain(): G[A!] ref => G[A!]
  fun union(): G[(A! | U8)] ref => G[(A! | U8)]
  fun tuple(): G[(A!, U8)] ref => G[(A!, U8)]
  fun nested(): G[G[A!]] ref => G[G[A!]]

primitive Name
  fun apply(a: Any ref): U8 =>
    match a
    | let _: G[String iso] ref => 1
    | let _: G[String iso!] ref => 2
    | let _: G[String trn] ref => 3
    | let _: G[String trn!] ref => 4
    | let _: G[(String iso | U8)] ref => 5
    | let _: G[(String iso! | U8)] ref => 6
    | let _: G[(String iso, U8)] ref => 7
    | let _: G[(String iso!, U8)] ref => 8
    | let _: G[G[String iso]] ref => 9
    | let _: G[G[String iso!]] ref => 10
    else
      0
    end

primitive Method
  fun name[A](): U8 => Name(G[A])
  fun aliased[A](): U8 => name[A!]()

actor Main
  new create(env: Env) =>
    var code: I32 = 0

    if
      (Name(G[String iso]) == 1) and (Name(G[String iso!]) == 2) and
        (Name(G[String trn]) == 3) and (Name(G[String trn!]) == 4)
    then
      code = code or 1
    end

    let iso_make: Make[String iso] ref = Make[String iso]
    if
      (Name(iso_make.plain()) == 2) and
        (Name(Make[String trn].plain()) == 4)
    then
      code = code or 2
    end

    if
      (Name(iso_make.union()) == 6) and (Name(iso_make.tuple()) == 8) and
        (Name(iso_make.nested()) == 10)
    then
      code = code or 4
    end

    // A type argument of a method.
    if
      (Method.name[String iso]() == 1) and
        (Method.aliased[String iso]() == 2) and
        (Method.name[String trn]() == 3) and
        (Method.aliased[String trn]() == 4)
    then
      code = code or 8
    end

    @pony_exitcode(code)
