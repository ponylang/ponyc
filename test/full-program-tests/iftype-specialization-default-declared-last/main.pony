use @pony_exitcode[None](code: I32)

class C[A: Any val]
  fun f(): U8 iftype A <: U8 => 1
  fun f(): U8 iftype A <: U16 => 2
  fun f(): U8 iftype A <: U32 => 3
  fun f(): U8 => 4

actor Main
  new create(env: Env) =>
    var r: I32 = 0
    if C[U8].f() == 1 then r = r + 1 end
    if C[U16].f() == 2 then r = r + 2 end
    if C[U32].f() == 3 then r = r + 4 end
    if C[U64].f() == 4 then r = r + 8 end
    @pony_exitcode(r)
