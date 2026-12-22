struct S
  var a: U64 = 1

interface tag TakesIso
  be send_struct(x: S iso)
  be send_pointer(x: Pointer[U8] iso)
  be send_nullable(x: NullablePointer[S] iso)
  be one()

interface tag TakesVal
  be send_struct(x: S val)
  be send_pointer(x: Pointer[U8] val)
  be send_nullable(x: NullablePointer[S] val)
  be two()

// An iso argument can go to a val parameter.
actor ValReceiver
  let _env: Env

  new create(env: Env) =>
    _env = env

  be send_struct(x: S val) =>
    _env.out.print("struct " + x.a.string())

  be send_pointer(x: Pointer[U8] val) =>
    _env.out.print("pointer " + x.is_null().string())

  be send_nullable(x: NullablePointer[S] val) =>
    _env.out.print("nullable pointer " + x.is_none().string())

  be one() => None
  be two() => None

actor Main
  new create(env: Env) =>
    let receiver = ValReceiver(env)
    iso_first(receiver)
    val_first(receiver)

  fun iso_first(x: (TakesIso & TakesVal)) =>
    x.send_struct(recover iso S end)
    x.send_pointer(recover iso Pointer[U8] end)
    x.send_nullable(recover iso NullablePointer[S].none() end)

  fun val_first(x: (TakesVal & TakesIso)) =>
    x.send_struct(recover val S end)
    x.send_pointer(recover val Pointer[U8] end)
    x.send_nullable(recover val NullablePointer[S].none() end)
