use @pony_exitcode[None](code: I32)

class Outer
  embed m: MidAlias[U8] = Mid[U8]

class Mid[T]
  embed f: FinalAlias[T] = EmbedFinal[T]

class EmbedFinal[T]
  fun _final() =>
    @pony_exitcode(1)

type MidAlias[T] is Mid[T]
type FinalAlias[T] is EmbedFinal[T]

actor Main
  new create(env: Env) =>
    Outer
