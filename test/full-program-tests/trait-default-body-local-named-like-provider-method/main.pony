use @pony_exitcode[None](code: I32)

// A parameter or local in a trait's default method can have the same name as a
// method of a type that provides the trait. The default method uses its own
// parameter or local (#6797).

trait T
  fun read(): U8 =>
    let y: U8 = 1
    y

  fun param(y: U8): U8 => y

  fun captured_by_match(a: (U8 | None)): U8 =>
    match a
    | let y: U8 => y
    else
      0
    end

  fun captured(): String =>
    let name = "local"
    let l = {()(name): String => name}
    let o =
      object
        let n: String = name
        fun apply(): String => n
      end
    l() + o()

trait S is T

class C is S
  fun y(): U8 => 2
  fun name(): String => "method"

trait G[A: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U32 val =>
    let g: U8 = 7
    g

class D[A: Any val] is G[A]
  fun g(): U8 => 9

actor E is T
  be y() => None
  be run(main: Main, code: I32) => main.finish(code, read())

actor Main
  new create(env: Env) =>
    var code: I32 = 1
    if (C.read() != 1) or (C.y() != 2) or (C.param(5) != 5)
      or (C.captured_by_match(6) != 6)
    then
      code = code or 2
    end
    if (C.captured() != "locallocal") or (C.name() != "method") then
      code = code or 4
    end
    if (D[U32].f() != 7) or (D[U8].f() != 0) or (D[U32].g() != 9) then
      code = code or 8
    end
    let o = object is T fun y(): U8 => 2 end
    if (o.read() != 1) or (o.y() != 2) then code = code or 32 end
    E.run(this, code)

  be finish(code: I32, read: U8) =>
    @pony_exitcode(if read != 1 then code or 16 else code end)
