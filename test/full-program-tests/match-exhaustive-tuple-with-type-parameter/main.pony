"""
The last case of an exhaustive `match` runs without a check of the value. So each
value must have a case, for each type argument.
"""
class A
primitive N1
primitive N2

primitive P
  fun members[U: (U8 | Bool | A ref)](u: U, n: (N1 | N2)): String =>
    match \exhaustive\ (u, n)
    | (let x: U8, N1) => "u8 n1"
    | (true, _) => "true"
    | (let a: A, let m: (N1 | N2)) => "a"
    | (let x: U8, N2) => "u8 n2"
    | (false, N1) => "false n1"
    | (false, N2) => "false n2"
    end

  fun whole_and_members[U: (Bool | A val)](u: U, n: (N1 | N2)): String =>
    match \exhaustive\ (n, u)
    | (N1, let x: U) => "whole"
    | (N2, true) => "true"
    | (N2, false) => "false"
    | (N2, let a: A val) => "a"
    end

class Viewed[U: (Bool | A ref)]
  let _u: U

  new create(u: U) => _u = consume u

  fun apply(b: Bool): String =>
    match \exhaustive\ (_u, b)
    | (true, false) => "true false"
    | (false, false) => "false false"
    | (let a: A box, false) => "a false"
    | (let x: Bool, true) => "bool true"
    | (let a: this->A, true) => "a true"
    end

actor Main
  let _env: Env
  var _failed: Bool = false

  new create(env: Env) =>
    _env = env
    let a: A val = recover A end

    check("u8 n1", P.members[U8](1, N1))
    check("u8 n2", P.members[U8](1, N2))
    check("true", P.members[Bool](true, N2))
    check("false n1", P.members[Bool](false, N1))
    check("false n2", P.members[Bool](false, N2))
    check("a", P.members[A](A, N2))
    check("a", P.members[(U8 | A)](A, N1))
    check("u8 n2", P.members[(U8 | A)](U8(3), N2))
    check("false n2", P.members[(Bool | A)](false, N2))

    check("whole", P.whole_and_members[Bool](true, N1))
    check("true", P.whole_and_members[Bool](true, N2))
    check("false", P.whole_and_members[Bool](false, N2))
    check("whole", P.whole_and_members[A val](a, N1))
    check("a", P.whole_and_members[(Bool | A val)](a, N2))

    check("true false", Viewed[Bool](true)(false))
    check("false false", Viewed[Bool](false)(false))
    check("a false", Viewed[A](A)(false))
    check("bool true", Viewed[(Bool | A)](true)(true))
    check("a true", Viewed[(Bool | A)](A)(true))

    if not _failed then env.exitcode(1) end

  fun ref check(expected: String, actual: String) =>
    if actual != expected then
      _failed = true
      _env.err.print("expected " + expected + ", got " + actual)
    end
