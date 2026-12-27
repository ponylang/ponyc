// Do not declare @llabs, @memcmp, or @qsort in this package; F01-F06 test FFI
// resolution against `lib`'s declarations. F07T uses @abs instead of @llabs
// for the same reason.
use @abs[I32](x: I32)
use l = "lib"

class F01Up is l.F01Sorter

class F01Down is l.F01Sorter
  fun @compare(a: Pointer[U8] tag, b: Pointer[U8] tag): I32 =>
    -(F01Up.compare(a, b))

class F02C is l.F02T

class F03C is (l.F03T & l.F03I)

class F04C is l.F04T

class F05C is l.F05T

class F06C is l.F06T

trait F07T
  fun env(): Env

  be go() =>
    env().out.print(
      "trait-ffi-in-default-behaviour: " + @abs(-5).string())

actor Main is F07T
  let _env: Env

  new create(env': Env) =>
    _env = env'

    let up: String ref = "bca".clone()
    F01Up.sort(up)
    let down: String ref = "bca".clone()
    F01Down.sort(down)
    _env.out.print(
      "trait-ffi-addressof-method-of-this: " + up.clone() + " " +
      down.clone())

    let t2: l.F02T = F02C
    _env.out.print(
      "trait-ffi-in-default-argument: " + F02C.f().string() + " " +
      t2.f().string() + " " + t2.f(7).string())

    let t3: l.F03T = F03C
    let i3: l.F03I = F03C
    _env.out.print(
      "trait-ffi-in-default-method: " + F03C.f().string() + " " +
      t3.f().string() + " " + F03C.h().string() + " " + i3.h().string())

    _env.out.print(
      "trait-ffi-in-lambda-in-default-method: " + F04C.f()().string())

    _env.out.print(
      "trait-ffi-in-object-literal: " + F05C.f().g().string())

    _env.out.print(
      "trait-ffi-in-object-literal-field-initializer: " +
      F06C.f().g().string())

    go()

  fun env(): Env => _env
