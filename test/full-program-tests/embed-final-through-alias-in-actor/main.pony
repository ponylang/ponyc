use @pony_exitcode[None](code: I32)

class EmbedFinal
  fun _final() =>
    @pony_exitcode(1)

type EmbedFinalAlias is EmbedFinal

actor Holder
  embed c: EmbedFinalAlias = EmbedFinal

actor Main
  new create(env: Env) =>
    Holder
