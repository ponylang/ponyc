// Two packages each have a recursive alias named List, and the two are
// different types. A type that has one as a type argument has to stay apart
// from the same type with the other.
//
// The two aliases named Deep are different types as well. An Array[Deep] and an
// Array[(None | Array[two.Deep])] are the same up to the place where the alias
// repeats.
use "one"
use two = "two"

primitive Q
  fun f[A](): String =>
    iftype A <: List then "one" else "two" end

actor Main
  new create(env: Env) =>
    env.out.print(Q.f[(Array[List] | None)]())
    env.out.print(Q.f[(Array[two.List] | None)]())

    let x: Any ref = Array[List]
    match x
    | let a: Array[two.List] => env.out.print("two")
    | let a: Array[List] => env.out.print("one")
    end

    let deep: Any ref = Array[Deep]
    match deep
    | let a: Array[(None | Array[two.Deep])] => env.out.print("two")
    | let a: Array[Deep] => env.out.print("one")
    end
