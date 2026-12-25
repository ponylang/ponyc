"""
The union in each signature is one tuple. A method of an object literal can
read the signature of a method that is declared later, or that comes from a
trait, and has to see the same tuple.
"""

trait Provided
  fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (1, 2)]

trait HasLiteral
  fun sum(): USize =>
    let literal = object
      fun sum(): USize => try let t = pairs()(1)?; t._1 + t._2 else 99 end
      fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (3, 4)]
    end
    literal.sum()

class Inherits is HasLiteral

trait box Sum
  fun sum(): USize

actor Main
  new create(env: Env) =>
    let later = object
      fun sum(): USize => try (let a, let b) = pairs()(1)?; a + b else 99 end
      fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (5, 6)]
    end
    env.out.print("later " + later.sum().string())

    let provided = object is Provided end
    try
      (let a, let b) = provided.pairs()(1)?
      env.out.print("provided " + (a + b).string())
    end

    let calls = object is Provided
      fun sum(): USize => try let t = pairs()(1)?; t._1 + t._2 else 99 end
    end
    env.out.print("calls provided " + calls.sum().string())

    env.out.print("in provided method " + Inherits.sum().string())
    env.out.print("in default argument " + default().string())
    env.out.print("around it in default argument " + around().string())

  fun default(
    s: Sum = object box is Sum
      fun sum(): USize => try let t = pairs()(1)?; t._1 + t._2 else 99 end
      fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (7, 8)]
    end)
    : USize
  =>
    s.sum()

  fun around(n: USize = (
    let literal = object
      fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (7, 9)]
    end
    try let t = literal.pairs()(1)?; t._1 + t._2 else 99 end))
    : USize
  =>
    n
