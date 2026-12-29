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
      let expected: USize = 36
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
      _start("bare-call-on-intersection-in-match")
      BM01Main(this, _idx)
    | 1 =>
      _start("bare-call-pointer-none-argument")
      BM02Main(this, _idx)
    | 2 =>
      _start("bare-function-and-lambda-handle-error")
      BM03Main(this, _idx)
    | 3 =>
      _start("bare-function-call")
      BM04Main(this, _idx)
    | 4 =>
      _start("bare-function-receiver-side-effect")
      BM05Main(this, _idx)
    | 5 =>
      _start("bare-function-type-parameter-receiver")
      BM06Main(this, _idx)
    | 6 =>
      _start("bare-function-typeref-call-no-constructor-call")
      BM07Main(this, _idx)
    | 7 =>
      _start("bare-function-use-of-void-pointers")
      BM08Main(this, _idx)
    | 8 =>
      _start("bare-lambda-call")
      BM09Main(this, _idx)
    | 9 =>
      _start("bare-lambda-types-with-other-signatures")
      BM10Main(this, _idx)
    | 10 =>
      _start("bare-lambda-use-of-void-pointers")
      BM11Main(this, _idx)
    | 11 =>
      _start("bare-tuple-result-through-trait-of-element-type")
      BM12Main(this, _idx)
    | 12 =>
      _start("call-intersection-bare-and-ordinary-method")
      BM13Main(this, _idx)
    | 13 =>
      _start("call-intersection-bare-generic-ephemeral-receiver")
      BM14Main(this, _idx)
    | 14 =>
      _start("call-intersection-bare-generic-viewpoint-type-argument")
      BM15Main(this, _idx)
    | 15 =>
      _start("call-intersection-bare-method")
      BM16Main(this, _idx)
    | 16 =>
      _start("call-intersection-bare-method-any-member")
      BM17Main(this, _idx)
    | 17 =>
      _start("call-intersection-member-rejects-type-argument")
      BM18Main(this, _idx)
    | 18 =>
      _start("default-argument-of-bare-lambda-type")
      BM19Main(this, _idx)
    | 19 =>
      _start("default-argument-of-receivers-own-bare-method")
      BM20Main(this, _idx)
    | 20 =>
      _start("equivalent-members-in-either-order")
      BM21Main(_env, this, _idx)
    | 21 =>
      _start("explicit-cap-bare-type-call")
      BM22Main(this, _idx)
    | 22 =>
      _start("identity-bare-lambda")
      BM23Main(this, _idx)
    | 23 =>
      _start("identity-bare-lambda-in-boxed-tuple-is-abstract-element")
      BM24Main(this, _idx)
    | 24 =>
      _start("identity-bare-lambda-in-boxed-tuple-is-nested-tuple")
      BM25Main(this, _idx)
    | 25 =>
      _start("iftype-specialization-override-with-literal")
      BM26Main(this, _idx)
    | 26 =>
      _start("literal-enclosing-this")
      BM27Main(this, _idx)
    | 27 =>
      _start("literals-in-an-iftype-branch")
      BM28Main(this, _idx)
    | 28 =>
      _start("match-value-pattern-bare-eq")
      BM29Main(this, _idx)
    | 29 =>
      _start("method-names-bare-and-receiver-capability")
      BM30Main(this, _idx)
    | 30 =>
      _start("partial-application-of-bare-method-with-ephemeral-form")
      BM31Main(this, _idx)
    | 31 =>
      _start("partial-application-omits-argument-shapes")
      BM32Main(this, _idx)
    | 32 =>
      _start("union-of-tuples-stored-in-place-method-signatures")
      BM33Main(this, _idx)
    | 33 =>
      _start("match-tuples-with-bare-lambda")
      BM34Main(this, _idx)
    | 34 =>
      _start("match-takes-object-beside-bare-lambda-after-collection")
      BM35Main(this, _idx)
    | 35 =>
      _start("match-tells-box-from-union-with-val-in-bare-lambda")
      BM36Main(this, _idx)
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
