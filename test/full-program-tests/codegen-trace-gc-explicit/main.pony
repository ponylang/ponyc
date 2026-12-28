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
      let expected: USize = 15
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
      _start("codegen-trace-gc-intersection-arm-needs-every-part")
      GE01Main(this, _idx)
    | 1 =>
      _start("codegen-trace-gc-ref-tuple-element-told-apart-by-sibling")
      GE02Main(this, _idx)
    | 2 =>
      _start("codegen-trace-gc-send-abstract-iso-to-abstract-union-param")
      GE03Main(this, _idx)
    | 3 =>
      _start("codegen-trace-gc-send-abstract-to-abstract-union-param")
      GE04Main(this, _idx)
    | 4 =>
      _start(
        "codegen-trace-gc-send-class-to-abstract-union-matched-after-consume")
      GE05Main(this, _idx)
    | 5 =>
      _start("codegen-trace-gc-send-static-to-dynamic-param")
      GE06Main(this, _idx)
    | 6 =>
      _start("codegen-trace-gc-send-union-to-abstract-union-param")
      GE07Main(this, _idx)
    | 7 =>
      _start("codegen-trace-gc-tagged-word-in-dynamic-holder")
      GE08Main(this, _idx)
    | 8 =>
      _start("codegen-trace-gc-tuple-element-read-past-tag-of-provided-trait")
      GE09Main(this, _idx)
    | 9 =>
      _start(
        "codegen-trace-gc-types-differing-in-ephemerality-in-a-generic-type")
      GE10Main(this, _idx)
    | 10 =>
      _start("codegen-trace-gc-types-differing-in-ephemerality-in-a-trait")
      GE11Main(this, _idx)
    | 11 =>
      _start("codegen-trace-send-iso-alias-then-iso")
      GE12Main(this, _idx)
    | 12 =>
      _start("codegen-trace-send-iso-alias-then-iso-val-member-first")
      GE13Main(this, _idx)
    | 13 =>
      _start("codegen-trace-struct-with-aliased-trn-type-argument")
      GE14Main(this, _idx)
    | 14 =>
      _start("codegen-trace-struct-with-aliased-type-argument")
      GE15Main(this, _idx)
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
