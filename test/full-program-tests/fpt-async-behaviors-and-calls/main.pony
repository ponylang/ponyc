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
  embed _labels: Array[String] = _labels.create()

  new create(env: Env) =>
    _env = env
    // Start with exit code 1 so the run fails on early quiescence.
    _env.exitcode(1)
    if not _launch() then
      _finished = true
    end

  be late_error(idx: USize, detail: String) =>
    _failed = true
    _log(
      "HARNESS ERROR: slot " + idx.string() + " (" + _label_of(idx) + "): " +
      detail)
    _env.exitcode(1)

  be done(idx: USize, ok: Bool, detail: String) =>
    let suffix =
      if (not ok) and (detail.size() > 0) then ": " + detail else "" end
    if _finished then
      _failed = true
      _log(
        "HARNESS ERROR: unexpected slot " + idx.string() + " (" +
        _label_of(idx) + ") after finish" + suffix)
      _env.exitcode(1)
      return
    elseif idx != _idx then
      _failed = true
      _log(
        "HARNESS ERROR: unexpected slot " + idx.string() + " (" +
        _label_of(idx) + ", expected " + _idx.string() + ": " +
        _current_label + ")" + suffix)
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
      let expected: USize = 23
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
      _start("behavior-class-parameters-of-two-traits")
      AB01Main(this, _idx)
    | 1 =>
      _start("behavior-implements-fun-and-behavior-of-two-traits")
      AB02Main(this, _idx)
    | 2 =>
      _start("behavior-satisfies-box-interface-method")
      AB03Main(this, _idx)
    | 3 =>
      _start("behavior-satisfies-ref-interface-method")
      AB04Main(this, _idx)
    | 4 =>
      _start("behavior-tuple-union-parameter-through-trait")
      AB05Main(this, _idx)
    | 5 =>
      _start("call-intersection-behavior-and-tag-fun")
      AB06Main(this, _idx)
    | 6 =>
      _start("call-intersection-generic-that-subtype-checks-miss")
      AB07Main(this, _idx)
    | 7 =>
      _start("call-intersection-of-three-behaviors")
      AB08Main(this, _idx)
    | 8 =>
      _start("call-nested-intersection-generic-that-subtype-checks-miss")
      AB09Main(this, _idx)
    | 9 =>
      _start("call-union-this-capability")
      AB10Main(this, _idx)
    | 10 =>
      _start("function-in-place-of-behavior")
      AB11Main(this, _idx)
    | 11 =>
      _start("generic-call-through-supertype-runs-method-of-receiver")
      AB12Main(this, _idx)
    | 12 =>
      _start("intersection-behavior-of-one-member")
      AB13Main(this, _idx)
    | 13 =>
      _start("method-names-behavior-parameters-of-two-traits")
      AB14Main(this, _idx)
    | 14 =>
      _start("send-struct-to-intersection")
      AB15Main(this, _idx)
    | 15 =>
      _start("send-struct-to-intersection-with-val")
      AB16Main(this, _idx)
    | 16 =>
      _start("send-to-intersection-with-tag-fun")
      AB17Main(this, _idx)
    | 17 =>
      _start("send-tuple-holding-union-of-tuples-to-tuple-parameter")
      AB18Main(this, _idx)
    | 18 =>
      _start("send-union-of-tuples-to-tuple-parameter")
      AB19Main(this, _idx)
    | 19 =>
      _start("tuple-behavior-parameter-through-trait")
      AB20Main(this, _idx)
    | 20 =>
      _start("tuple-parameters-of-two-traits")
      AB21Main(this, _idx)
    | 21 =>
      _start("open-dispatched-this-runtime")
      AB22Main(this, _idx)
    | 22 =>
      _start("behavior-converts-parameter-of-each-type")
      AB23Main(this, _idx)
    else
      return false
    end
    true

  fun _label_of(idx: USize): String =>
    try _labels(idx)? else "?" end

  fun ref _start(label: String) =>
    _current_label = label
    _labels.push(label)
    _log("running " + _idx.string() + ": " + label)

  // Bypass async _env.err so the case line is flushed before a crash.
  fun _log(msg: String) =>
    let err = @pony_os_stderr()
    @pony_os_std_print(err, msg.cpointer(), msg.size())
    @pony_os_std_flush(err)
