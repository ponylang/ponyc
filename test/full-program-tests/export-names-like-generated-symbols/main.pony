"""
C calls a method of a `\c_api\` type in a package by the package's name, the
type's name and the method's name, with an underscore after the first two. The
packages here have names that look like the start of a symbol that ponyc makes,
and their methods have names that look like the end of it. Most of these symbols
are for a type of the program or of builtin. `__pony_thunk` is for the function
that passes a struct by value to `Lib_by_value`. Each call from C has to run the
exported method.

The program also uses its own types, so that ponyc makes those symbols. The exit
code is 3 if everything works, and 100 plus the number of the first wrong call
if C runs something else.
"""

use "R_box_go"
use "P_"
use "Prim_"
use "Q_"
use "Array_"
use "__pony_thunk"
use @wrong_call[I32]()
use @Lib_by_value[I64](p: Pair \by_value\)

struct Pair
  var a: I64 = 1
  var b: I64 = 2

class val _W
  let name: String = "w"
  new val create() => None

class val _X
  let name: String = "x"
  new val create() => None

class val _Y
  let name: String = "y"
  new val create() => None

class val _Z
  let name: String = "z"
  new val create() => None

class P[A: Any val]
  let a: A
  new create(a': A) => a = a'
  fun go(x: I64): I64 => x * 100

primitive R
  fun go_Num_f(x: I64): I64 => x * 100

primitive Prim[A: Any val]
  fun go(x: I64): I64 => x * 100

actor Q[A: Any val]
  let _a: A
  new create(a: A) => _a = a

  be check(main: Main, ok: Bool) =>
    main.finish(ok, @wrong_call())

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    let p = P[_X](_X)
    let not_exported = p.go(1) + R.go_Num_f(1) + Prim[_W].go(1)
    let ys: Array[_Y] val = [_Y; _Y]
    let y = try ys(1)?.name else "" end
    let any: Any val = Prim[_W]
    let found = match any | let _: Prim[_W] => true else false end

    Q[_Z](_Z).check(this, (not_exported == 300) and (p.a.name == "x") and
      (y == "y") and found and (@Lib_by_value(Pair) == 12))

  be finish(ok: Bool, wrong_call: I32) =>
    _env.exitcode(
      if wrong_call != 0 then 100 + wrong_call elseif ok then 3 else 2 end)
