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
      let expected: USize = 31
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
      _start("capture-field-set-in-exhaustive-match")
      AA01Main(this, _idx)
    | 1 =>
      _start("codegen-call-through-generic-code-with-recursive-alias")
      AA02Main(this, _idx)
    | 2 =>
      _start("constructor-every-path-returns")
      AA03Main(this, _idx)
    | 3 =>
      _start("constructor-receiver-side-effects")
      AA04Main(this, _idx)
    | 4 =>
      _start("consume-tuple-as-interface")
      AA05Main(_env, this, _idx)
    | 5 =>
      _start("default-argument-of-receivers-own-behavior")
      AA06Main(this, _idx)
    | 6 =>
      _start("equivalent-types-agree-on-how-to-trace-a-message")
      AA07Main(this, _idx)
    | 7 =>
      _start("equivalent-types-beside-an-ephemeral-one-handle-messages")
      AA08Main(this, _idx)
    | 8 =>
      _start("equivalent-types-of-actor-handle-generic-messages")
      AA09Main(this, _idx)
    | 9 =>
      _start("equivalent-types-of-actor-handle-messages")
      AA10Main(this, _idx)
    | 10 =>
      _start("equivalent-types-of-actor-handle-tuple-messages")
      AA11Main(this, _idx)
    | 11 =>
      _start("equivalent-types-of-actor-leave-out-a-generic-message")
      AA12Main(this, _idx)
    | 12 =>
      _start("equivalent-types-with-union-of-tuples")
      AA13Main(this, _idx)
    | 13 =>
      _start("explicit-cap-typeparam-actor-state")
      AA14Main(this, _idx)
    | 14 =>
      _start("extra-default-argument-in-checks-of-type")
      AA15Main(this, _idx)
    | 15 =>
      _start("extra-default-argument-of-behaviour")
      AA16Main(this, _idx)
    | 16 =>
      _start("field-tuple-as-interface")
      AA17Main(this, _idx)
    | 17 =>
      _start("object-literal-actor-constructor")
      AA18Main(this, _idx)
    | 18 =>
      _start("object-literal-actor-consuming-capture")
      AA19Main(this, _idx)
    | 19 =>
      _start("object-literal-actor-field-init")
      AA20Main(this, _idx)
    | 20 =>
      _start("regression-2741")
      AA21Main(this, _idx)
    | 21 =>
      _start("regression-3840")
      AA22Main(this, _idx)
    | 22 =>
      _start("repeated-aliases-in-every-kind-of-use")
      AA23Main(this, _idx)
    | 23 =>
      _start("tagged-ptr-actor-send")
      AA24Main(this, _idx)
    | 24 =>
      _start("trait-default-body-local-named-like-provider-method")
      AA25Main(this, _idx)
    | 25 =>
      _start("type-alias-chained-actor-message")
      AA26Main(this, _idx)
    | 26 =>
      _start("type-alias-tuple-gentrace-needed")
      AA27Main(this, _idx)
    | 27 =>
      _start("types-differing-in-ephemerality-in-a-message")
      AA28Main(this, _idx)
    | 28 =>
      _start("types-differing-in-ephemerality-match-supertypes")
      AA29Main(this, _idx)
    | 29 =>
      _start("union-of-one-machine-word-in-a-combined-method")
      AA30Main(this, _idx)
    | 30 =>
      _start("union-of-tuples-stored-in-place-edge-cases")
      AA31Main(this, _idx)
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
