use @pony_exitcode[None](code: I32)

class Disposable
  new create() =>
    None

  fun dispose() =>
    None

  fun value(): I32 =>
    4

class Foo
  let x: I32

  new create() =>
    let body_local = {(): I32 => let x: I32 = 1; x}
    let match_capture = {(y: I32): I32 => match y | let x: I32 => x end}
    let for_name =
      {(): I32 =>
        var total: I32 = 0
        for x in [as I32: 1; 2].values() do total = total + x end
        total
      }
    let with_name = {(): I32 => with x = Disposable do x.value() end}
    let field_init_local =
      {(): I32 =>
        let o = object
          let y: I32 = (let x: I32 = 6; x)
        end
        o.y
      }
    x = body_local() + match_capture(2) + for_name() + with_name() +
      field_init_local()

actor Main
  new create(env: Env) =>
    @pony_exitcode(Foo.x)
