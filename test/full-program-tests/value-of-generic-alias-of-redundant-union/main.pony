"""
A generic alias can stand for a union with a member that a value doesn't
need. Whether it does depends on its type arguments. A value of the alias is
a value of the simplified union.
"""

type Bytes is (Array[U8] val | Array[U8] box)
type Pair is ((String val, USize) | (String box, USize))
type Add is ({(U8): U8} val | {(U8): U8} box)
type Same[A] is A
type OrBox[A] is (A | Array[U8] box)

class Holder
  let pair: Same[Pair]
  new create() => pair = ("x", 2)

actor Main
  new create(env: Env) =>
    let bytes: Same[Bytes] = [1; 2]
    var sum: U8 = 0
    for b in bytes.values() do sum = sum + b end
    env.out.print("sum " + sum.string())

    let either: OrBox[Array[U8] val] = [3; 4]
    env.out.print("either " + either.size().string())

    (let text, let number) = Holder.pair
    env.out.print("pair " + (text.size() + number).string())

    let add: Same[Add] = {(x) => x + 1}
    env.out.print("add " + add(4).string())
