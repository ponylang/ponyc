// With `type Id[X] is X`, generic code that writes `Id[Z] val` treats the
// value as a `val`. When `Z` is a tuple, the capability applies to each
// element, so the elements are `val` however the code is reached: by a direct
// call, through an interface, or through a method group's `iftype` variant.
type Id[X] is X

class Foo

interface I
  fun go[Z: Any iso](x: Z): Any ref

class C is I
  fun go[Z: Any iso](x: Z): Any ref =>
    let y: Id[Z] val = consume x
    Array[Id[Z] val] .> push(y) .> push(y)

primitive D
  fun go[Z: Any iso](x: Z): Any ref => Array[None]
  fun go[Z: Any iso](x: Z): Any ref iftype Z <: Any iso =>
    let y: Id[Z] val = consume x
    Array[Id[Z] val] .> push(y) .> push(y)

actor Main
  new create(env: Env) =>
    let i: I = C
    check(env, C.go[(Foo iso, Foo iso)]((Foo, Foo)))
    check(env, i.go[(Foo iso, Foo iso)]((Foo, Foo)))
    check(env, D.go[(Foo iso, Foo iso)]((Foo, Foo)))

  fun check(env: Env, a: Any ref) =>
    match a
    | let _: Array[(Foo val, Foo val)] ref => env.out.print("val")
    | let _: Array[(Foo iso, Foo iso)] ref => env.out.print("iso")
    else
      env.out.print("other")
    end
