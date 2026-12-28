use @pony_os_stderr[Pointer[U8]]()
use @pony_os_std_print[None](
  file: Pointer[None] tag, buffer: Pointer[U8] tag, size: USize)
use @pony_os_std_flush[None](file: Pointer[None] tag)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

actor Main
  new create(env: Env) =>
    _Runner(env)

actor _Runner
  let _env: Env
  var _idx: USize = 0
  var _current_label: String = ""
  var _failed: Bool = false
  var _finished: Bool = false

  new create(env: Env) =>
    _env = env
    // Start with exit code 1 so the run fails on early quiescence.
    _env.exitcode(1)
    if not _launch() then
      _finished = true
    end

  be done(idx: USize, ok: Bool, detail: String) =>
    if _finished then
      _failed = true
      _log("HARNESS ERROR: unexpected slot " + idx.string() + " after finish")
      _env.exitcode(1)
      return
    elseif idx != _idx then
      _failed = true
      _log(
        "HARNESS ERROR: unexpected slot " + idx.string() +
        " (expected " + _idx.string() + ": " + _current_label + ")")
      _env.exitcode(1)
      return
    end
    if not ok then
      _failed = true
      _log("FAIL " + _current_label + ": " + detail)
    end
    _idx = _idx + 1
    if not _launch() then
      _finished = true
      let expected: USize = 13
      if _idx != expected then
        _failed = true
        _log(
          "HARNESS ERROR: ran " + _idx.string() + " of " + expected.string() +
          " cases")
      end
      if not _failed then
        _env.exitcode(0)
      end
    end

  fun ref _launch(): Bool =>
    match _idx
    | 0 =>
      _start("alias-in-type-argument-keeps-iso-elements-alive")
      GS01Main(this, _idx)
    | 1 =>
      _start("default-argument-local-gc-root")
      GS02Main(this, _idx)
    | 2 =>
      _start("ephemeral-capability-sets")
      GS03Main(this, _idx)
    | 3 =>
      _start("ephemeral-capability-sets-with-both-isos")
      GS04Main(this, _idx)
    | 4 =>
      _start("equivalent-types-keep-fields-alive")
      GS05Main(this, _idx)
    | 5 =>
      _start("match-struct-in-tuple")
      GS06Main(_env, this, _idx)
    | 6 =>
      _start("recursive-alias-viewpoint-in-union-is-traced")
      GS07Main(this, _idx)
    | 7 =>
      _start("recursive-interface-conversion-of-equivalent-types")
      GS08Main(this, _idx)
    | 8 =>
      _start("sub-expression-local-across-gc")
      GS09Main(this, _idx)
    | 9 =>
      _start("typeparam-cap-converted-send")
      GS10Main(this, _idx)
    | 10 =>
      _start("union-of-one-machine-word-in-a-traced-tuple")
      GS11Main(this, _idx)
    | 11 =>
      _start("union-of-tuples-stored-in-place-gc")
      GS12Main(this, _idx)
    | 12 =>
      _start("union-of-tuples-stored-in-place-struct")
      GS13Main(this, _idx)
    else
      return false
    end
    true

  fun ref _start(label: String) =>
    _current_label = label
    _log("running " + _idx.string() + ": " + label)

  // Bypass async _env.err so the case line is flushed before a GC crash.
  fun _log(msg: String) =>
    let err = @pony_os_stderr()
    @pony_os_std_print(err, msg.cpointer(), msg.size())
    @pony_os_std_flush(err)
