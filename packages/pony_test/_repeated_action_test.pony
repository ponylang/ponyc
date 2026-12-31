primitive \nodoc\ _RepeatedActionTests is TestList
  fun tag tests(test: PonyTest) =>
    let once: Array[String] val = ["visit"]
    let timeout = "Test timed out without completing"
    test(
      _CheckSampleRun(
        "repeated_one",
        _OnePending,
        once,
        [timeout; "Property action never completed: a\n"]))
    test(
      _CheckSampleRun(
        "repeated_many",
        _ManyPending,
        once,
        [ timeout
          "Property action never completed (2 pending): a\n"
          "Property action never completed: b\n"
          "Property action never completed: a (2 pending)\n"
          "Action 'other' finished unexpectedly. ignoring."]))
    test(_CheckSampleRun("repeated_done", _AllDone, once))
    test(_CheckSampleRun("repeated_waived", _WaiveAll, ["visit"; "visit"]))
    test(
      _CheckSampleRun(
        "repeated_failure",
        _FailSecond,
        once,
        ["Action failed: a"; "Property failed for sample 42"]))

primitive \nodoc\ _OnePending is TestList
  fun tag tests(test: PonyTest) => test.property(_Repeats(_OnePending))

primitive \nodoc\ _ManyPending is TestList
  fun tag tests(test: PonyTest) => test.property(_Repeats(_ManyPending))

primitive \nodoc\ _AllDone is TestList
  fun tag tests(test: PonyTest) => test.property(_Repeats(_AllDone))

primitive \nodoc\ _WaiveAll is TestList
  fun tag tests(test: PonyTest) => test.property(_Repeats(_WaiveAll))

primitive \nodoc\ _FailSecond is TestList
  fun tag tests(test: PonyTest) => test.property(_Repeats(_FailSecond))

type _RepeatCase is
  (_OnePending | _ManyPending | _AllDone | _WaiveAll | _FailSecond)

class \nodoc\ iso _Repeats is Property[U8]
  let _case: _RepeatCase
  var _first: Bool = true

  new iso create(which: _RepeatCase) => _case = which

  fun name(): String => "repeat"
  fun gen(): Generator[U8] => Generators.unit[U8](42)

  fun params(): PropertyParams =>
    let count: USize = if _case is _WaiveAll then 2 else 1 end
    PropertyParams(count, 42, 0 where regression_db' = false)

  fun ref property(x: U8, h: PropertyHelper) =>
    h.log("visit")
    if not _first then return end
    _first = false
    h.long_test(500_000_000)
    h.expect_action("a")
    if (_case is _AllDone) or (_case is _ManyPending) then
      h.expect_action("b")
    end
    h.expect_action("a")
    match \exhaustive\ _case
    | _OnePending => h.complete_action("a")
    | _ManyPending =>
      h.expect_action("a (2 pending)")
      h.expect_action("a")
      h.complete_action("other")
      h.complete_action("a")
    | _AllDone =>
      h.complete_action("a")
      h.complete_action("b")
      h.complete_action("a")
    | _WaiveAll => h.complete(true)
    | _FailSecond =>
      h.complete_action("a")
      h.fail_action("a")
    end
