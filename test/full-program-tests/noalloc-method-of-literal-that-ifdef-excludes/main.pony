// A release build must not reject this program. On Windows, a ULong fits in the
// pointer, so the method of the literals in Calls makes no box for the result.
// On other platforms, the ifdef excludes the code of the literals, and their
// methods are only traps.

use @printf[I32](fmt: Pointer[U8] tag, ...)

trait LongOrName
  fun \noalloc\ @m(a: ULong): (String | ULong)

interface LongOrNameOrNone
  fun @m(a: ULong): (String | ULong | None)

interface LongOrNameToo
  fun @m(a: ULong): (String | ULong)

class Name is LongOrName
  new create() => None
  fun \noalloc\ @m(a: ULong): String => "abc"

primitive Calls
  fun \noalloc\ name(x: LongOrName, n: ULong): U32 =>
    match x.m(n) | let s: String => s.size().u32() | let y: ULong => y.u32() end
  fun \noalloc\ name_too(x: LongOrNameToo, n: ULong): U32 => either(x, n)
  fun either(x: LongOrNameToo, n: ULong): U32 =>
    match x.m(n) | let s: String => s.size().u32() | let y: ULong => y.u32() end
  fun name_or_none(x: (LongOrName & LongOrNameOrNone), n: ULong): U32 =>
    match x.m(n) | let s: String => s.size().u32() else 0 end

  fun left_out(n: ULong): U32 =>
    let x =
      ifdef windows then
        object ref is LongOrName
          fun \noalloc\ @m(a: ULong): ULong => a
        end
      else
        return n.u32()
      end
    name(x, n)

  fun left_out_too(n: ULong): U32 =>
    let x =
      ifdef windows then
        object ref
          fun @m(a: ULong): ULong => a
        end
      else
        return n.u32()
      end
    name_too(x, n)

actor Main
  new create(env: Env) =>
    let n: ULong = 7
    // Keep these calls first. With these calls last, a release build rejects
    // Calls.name_too (ponylang/ponyc#8695).
    print("left out", Calls.left_out(n), Calls.left_out_too(n))
    print("name", Calls.name(Name, n), Calls.name_too(Name, n))
    print("both", Calls.name_or_none(Name, n), 0)

  fun print(name: String, a: U32, b: U32) =>
    @printf("%s %u %u\n".cstring(), name.cstring(), a, b)
