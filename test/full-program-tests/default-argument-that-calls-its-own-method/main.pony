// A default argument can call its own method through a trait, with the argument
// omitted again. Each object's own default argument runs. The exit code counts
// the calls that are left, because a default argument can't use the object.
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

trait val _One
  fun f(x: U32 = 1000): U32

primitive _Only is _One
  fun f(x: U32 = _Next.one()): U32 => x + 1

trait val _Several
  fun f(x: U32 = 1000): U32

primitive _A is _Several
  fun f(x: U32 = _Next.several()): U32 => x + 1

primitive _B is _Several
  fun f(x: U32 = _Next.several()): U32 => x + 10

primitive _Next
  fun one(): U32 =>
    if _left() == 0 then 0 else _pick_one().f() end

  fun several(): U32 =>
    let left = _left()
    if left == 0 then 0 else _pick(left).f() end

  fun _left(): I32 =>
    let left = @pony_get_exitcode()
    if left > 0 then @pony_exitcode(left - 1) end
    left

  fun _pick_one(): _One => _Only
  fun _pick(n: I32): _Several => if (n % 2) == 0 then _A else _B end

actor Main
  new create(env: Env) =>
    @pony_exitcode(5)
    let one: _One = _Only
    env.out.print(one.f().string())
    @pony_exitcode(5)
    let several: _Several = _A
    env.out.print(several.f().string())
