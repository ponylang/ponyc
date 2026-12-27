use @pony_exitcode[None](code: I32)

// An X iso! is an X tag, and an X trn! is an X box. So G[X iso!] and G[X tag]
// are one type, and so are G[X trn!] and G[X box]. A value of either one
// matches both. Each check sets one bit of the exit code.

class X

class G[A: #any*]

trait T[A: #any*]

class IsoAlias is T[X iso!]

interface I[A: #any*]
  fun f(): G[A] ref

class HasF
  fun f(): G[X iso!] ref => G[X iso!]

class Make[A: #any*]
  fun apply(): G[A!] ref => G[A!]
  fun tuple(): (G[A!] ref, U8) => (G[A!], 1)

primitive Name
  fun apply(a: Any ref): U8 =>
    match a
    | let _: G[X iso] ref => 1
    | let _: G[X iso^] ref => 2
    | let _: G[X tag] ref => 3
    | let _: G[X box] ref => 4
    | let _: G[X trn] ref => 5
    | let _: T[X tag] ref => 7
    | let _: I[X tag] ref => 8
    else
      0
    end

  fun in_tuple(a: (Any ref, U8)): U8 =>
    match a
    | (let _: G[X tag] ref, let _: U8) => 6
    else
      0
    end

  fun swapped(a: Any ref): U8 =>
    match a
    | let _: G[X iso!] ref => 1
    | let _: G[X trn!] ref => 2
    else
      0
    end

actor Main
  new create(env: Env) =>
    var code: I32 = 0

    if
      (Name(G[X iso!]) == 3) and (Name(G[X tag]) == 3) and
        (Name(G[X trn!]) == 4) and (Name(G[X box]) == 4)
    then
      code = code or 1
    end

    // For an X iso^, A! is an X iso.
    if
      (Name(Make[X iso]()) == 3) and (Name(Make[X trn]()) == 4) and
        (Name(Make[X iso^]()) == 1) and (Name(Make[X trn^]()) == 5)
    then
      code = code or 2
    end

    if
      (Name.swapped(G[X tag]) == 1) and (Name.swapped(G[X box]) == 2) and
        (Name.swapped(G[X iso]) == 0) and (Name.swapped(G[X trn]) == 0)
    then
      code = code or 4
    end

    if
      (Name.in_tuple(Make[X iso].tuple()) == 6) and (Name(IsoAlias) == 7) and
        (Name(HasF) == 8)
    then
      code = code or 8
    end

    @pony_exitcode(code)
