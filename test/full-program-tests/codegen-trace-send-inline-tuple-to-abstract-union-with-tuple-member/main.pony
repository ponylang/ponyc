use "lib:codegen-trace-additional"

use @raw_cast[Foo ref](obj: Foo tag)
use @gc_foreign_has_object[Bool](target: Main, obj: Any tag)
use @pony_exitcode[None](code: I32)

// Owner sends a ((String val, Foo val), U32) to a
// (((T tag | Any val | (String val, Foo tag)), U32) | None) parameter. The send
// boxes the tuple with its own type, so the box holds the inner tuple inline.
// Code can match the String out of the Any val member, but not the Foo as val:
// the (String val, Foo tag) member could hold it. So Owner's send traces the
// String and not the Foo's field, and Main has to trace the inline tuple's
// elements the same way when it receives it.

trait T
  fun t(): U8

class Foo
  let s: String = recover val String .> append("foo") end

actor Owner
  new create(main: Main) =>
    let s: String val = recover val String .> append("payload") end
    let x: ((String val, Foo val), U32) = ((s, recover val Foo end), 7)
    main.take(x)

actor Main
  new create(env: Env) =>
    Owner(this)

  be take(x: (((T tag | Any val | (String val, Foo tag)), U32) | None)) =>
    var code: I32 = 0
    match x
    | ((let s: String val, let f: Foo tag), _) =>
      if @gc_foreign_has_object(this, s) then code = code + 1 end
      if not @gc_foreign_has_object(this, @raw_cast(f).s) then
        code = code + 2
      end
    end
    @pony_exitcode(code)
