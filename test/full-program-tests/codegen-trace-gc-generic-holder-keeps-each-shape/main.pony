// Hold[X iso] and Hold[X iso^] share their code, and its traces have the types
// of only one of them. An A! is an X iso! in the first and an X iso in the
// second. The traces still have to follow the fields of each object that a Hold
// holds. The number is the set of the bits of the marks that were freed.
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class X
  let mark: Mark

  new iso create(bit: I32) =>
    mark = Mark(bit)

class Mark
  let _bit: I32

  new create(bit: I32) =>
    _bit = bit

  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() or _bit)

trait T[A: Any #any]

class Box[A: Any #any] is T[A]
  let mark: Mark

  new create(bit: I32) =>
    mark = Mark(bit)

struct S[A: Any #any]
  let mark: Mark

  new create(bit: I32) =>
    mark = Mark(bit)

class val Data
  let mark: Mark

  new val create(bit: I32) =>
    mark = Mark(bit)

class Hold[A: Any #any]
  let known: Array[A!]
  let abstract: (T[A!] | None)
  let struct_in_tuple: ((U8, S[A!]) | (U16, None))
  let nested: ((None, (U8, Box[A!])) | (None, (U16, None)) | (U32, None))

  // The first element tells the two tuples apart. If a trace took a Box[A!] for
  // a Box[X trn] too, it would treat the Data as a tag.
  let beside: ((Box[A!], Data val) | (Box[X trn], Data tag))

  new create(known': Array[A!], abstract': T[A!], struct': S[A!],
    nested': Box[A!], beside': Box[A!], data: Data)
  =>
    known = known'
    abstract = abstract'
    struct_in_tuple = (U8(1), struct')
    nested = (None, (U8(1), nested'))
    beside = (beside', data)

actor Main
  let _env: Env
  let _first: Hold[X iso] = Hold[X iso](Array[X iso!], Box[X iso!](1),
    S[X iso!](2), Box[X iso!](4), Box[X iso!](8), Data(16))
  let _second: Hold[X iso^] = Hold[X iso^]([X(32)], Box[X iso](64),
    S[X iso](128), Box[X iso](256), Box[X iso](512), Data(1024))

  new create(env: Env) =>
    _env = env
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      collect(n - 1)
    else
      _env.out.print("freed " + @pony_get_exitcode().string())
      @pony_exitcode(0)
    end
