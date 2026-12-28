use @pony_os_stderr[Pointer[U8]]()
use @pony_os_std_print[None](
  file: Pointer[None] tag, buffer: Pointer[U8] tag, size: USize)
use @pony_os_std_flush[None](file: Pointer[None] tag)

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
      let expected: USize = 10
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
      _start("codegen-trace-gc-class-in-ref-intersection-beside-val-member")
      GI01Main(this, _idx)
    | 1 =>
      _start("codegen-trace-gc-generic-holder-with-ephemeral-in-nested-aliases")
      GI02Main(this, _idx)
    | 2 =>
      _start("codegen-trace-gc-generic-holder-with-one-of-two-ephemerals")
      GI03Main(this, _idx)
    | 3 =>
      _start("codegen-trace-gc-inline-tuple-beside-intersection-in-element")
      GI04Main(this, _idx)
    | 4 =>
      _start("codegen-trace-gc-inline-tuple-in-alias-element")
      GI05Main(this, _idx)
    | 5 =>
      _start("codegen-trace-gc-inline-tuple-in-union-element")
      GI06Main(this, _idx)
    | 6 =>
      _start("codegen-trace-gc-nullable-pointer-in-tuple-in-union")
      GI07Main(this, _idx)
    | 7 =>
      _start("codegen-trace-gc-struct-in-tuple-in-union")
      GI08Main(this, _idx)
    | 8 =>
      _start("codegen-trace-gc-struct-type-arg-member-order-ephemeral")
      GI09Main(this, _idx)
    | 9 =>
      _start("codegen-trace-gc-tagged-machine-word-in-tuple-union-element")
      GI10Main(this, _idx)
    else
      return false
    end
    true

  fun ref _start(label: String) =>
    _current_label = label
    _log("running " + _idx.string() + ": " + label)

  // Write and flush synchronously so stderr shows the case before a GC crash.
  fun _log(msg: String) =>
    let err = @pony_os_stderr()
    @pony_os_std_print(err, msg.cpointer(), msg.size())
    @pony_os_std_flush(err)
