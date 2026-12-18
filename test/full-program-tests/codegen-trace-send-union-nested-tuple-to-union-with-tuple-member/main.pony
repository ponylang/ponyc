use "lib:codegen-trace-additional"

use @raw_cast[Foo ref](obj: Foo tag)
use @gc_local_snapshot[Pointer[None]](target: Main)
use @gc_local_snapshot_destroy[None](obj_map: Pointer[None])
use @objectmap_has_object[Bool](obj_map: Pointer[None], obj: Any tag)
use @objectmap_has_object_rc[Bool](obj_map: Pointer[None], obj: Any tag, rc: USize)
use @pony_exitcode[None](code: I32)

// Main sends a tuple, as a (T tag | Any val), to a
// (T tag | Any val | ((String val, Foo tag), Foo tag)) parameter. The tuple is
// boxed with the type ((String ref, Foo ref), Foo ref) and recovered as val.
// Receiver can match the String out of the inner tuple as val, but neither Foo
// as val: the ((String val, Foo tag), Foo tag) member could hold them. So
// Main's send traces the String and not the Foos' fields.

trait T
  fun t(): U8

class Foo
  let s: String = recover val String .> append("foo") end

actor Receiver
  be take(main: Main,
    x: (T tag | Any val | ((String val, Foo tag), Foo tag)))
  =>
    match x
    | ((let s: String val, let f: Foo tag), let g: Foo tag) =>
      main.check(s, f, g)
    end

actor Main
  var map_before: Pointer[None] = Pointer[None]

  new create(env: Env) =>
    let x: Any val = recover val
      let r: Any ref = ((String .> append("payload"), Foo), Foo)
      r
    end
    let y: (T tag | Any val) = x
    Receiver.take(this, y)
    map_before = @gc_local_snapshot(this)

  be check(s: String val, f: Foo tag, g: Foo tag) =>
    var code: I32 = 0
    if @objectmap_has_object_rc(map_before, s, USize(1)) then
      code = code + 1
    end
    if (not @objectmap_has_object(map_before, @raw_cast(f).s)) and
      (not @objectmap_has_object(map_before, @raw_cast(g).s))
    then
      code = code + 2
    end
    @gc_local_snapshot_destroy(map_before)
    @pony_exitcode(code)
