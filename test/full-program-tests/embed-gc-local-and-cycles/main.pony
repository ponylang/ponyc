use @pony_os_stderr[Pointer[None]]()
use @pony_os_std_print[None](
  file: Pointer[None] tag, buffer: Pointer[U8] tag, size: USize)
use @pony_os_std_flush[None](file: Pointer[None] tag)

actor Main
  new create(env: Env) =>
    _Runner(env)

actor _Runner
  let _env: Env
  var _idx: USize = 0
  var _failed: Bool = false
  var _finished: Bool = false

  new create(env: Env) =>
    _env = env
    // Start with exit code 1 so early quiescence fails the run.
    _env.exitcode(1)
    if not _launch() then
      _finished = true
    end

  be done(idx: USize, ok: Bool, detail: String = "") =>
    let label = _label(idx)
    if _finished or (idx != _idx) then
      _failed = true
      _log(
        "HARNESS ERROR: unexpected slot " + idx.string() +
        " (expected " + _idx.string() + ") for " + label)
      _env.exitcode(1)
      return
    end
    if not ok then
      _failed = true
      _log("FAIL " + label + ": " + detail)
    end
    _idx = _idx + 1
    if not _launch() then
      _finished = true
      if not _failed then
        _env.exitcode(0)
      end
    end

  fun ref _launch(): Bool =>
    let label = _label(_idx)
    match _idx
    | 0 => _log_run(label); EG01Main(this); true
    | 1 => _log_run(label); EG02Main(this); true
    | 2 => _log_run(label); EG03Main(this); true
    | 3 => _log_run(label); EG04Main(this); true
    | 4 => _log_run(label); EG05Main(this); true
    | 5 => _log_run(label); EG06Main(this); true
    | 6 => _log_run(label); EG07Main(this); true
    | 7 => _log_run(label); EG08Main(this); true
    | 8 => _log_run(label); EG09Main(this); true
    | 9 => _log_run(label); EG10Main(this); true
    | 10 => _log_run(label); EG11Main(this); true
    | 11 => _log_run(label); EG12Main(this); true
    | 12 => _log_run(label); EG13Main(this); true
    else
      false
    end

  fun _log_run(label: String) =>
    _log("running " + _idx.string() + ": " + label)

  fun _log(msg: String) =>
    let err = @pony_os_stderr()
    @pony_os_std_print(err, msg.cpointer(), msg.size())
    @pony_os_std_flush(err)

  fun _label(idx: USize): String =>
    match idx
    | 0 => "embed-gc-actor-field-cycle"
    | 1 => "embed-gc-actor-nested-embed-cycle"
    | 2 => "embed-gc-actor-struct-start-own"
    | 3 => "embed-gc-class-field-only"
    | 4 => "embed-gc-embedded-field-cycle"
    | 5 => "embed-gc-large-struct-field-first-mark"
    | 6 => "embed-gc-nested-struct-start-local"
    | 7 => "embed-gc-struct-field-first-mark"
    | 8 => "embed-gc-struct-field-first-through-interface"
    | 9 => "embed-gc-struct-field-first-through-nested-union"
    | 10 => "embed-gc-visit-set-keyed-by-type"
    | 11 => "embed-gc-struct-fields-without-the-struct"
    | 12 => "embed-gc-struct-first-field-only"
    else
      "unknown"
    end
