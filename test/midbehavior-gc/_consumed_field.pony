class \nodoc\ _Payload
  var array: Array[U64] = Array[U64].init(7, 64)

actor \nodoc\ _PayloadOwner
  be take(payload: _Payload iso) =>
    let mine: _Payload ref = consume payload
    mine.array = Array[U64].init(8, 64)

class \nodoc\ _TakesPayload
  """
  Something to use in a `for` loop, a `with` block or an object literal.
  """
  fun has_next(): Bool => false
  fun ref next(): U64 ? => error
  fun dispose() => None

actor \nodoc\ _ConsumedField
  // The array length is read from a field so that the optimizer can't treat it
  // as a constant or move the arrays to the stack.
  var _length: USize = 64
  var _payload: _Payload iso = recover _Payload end
  var _last: Array[U64] = Array[U64]
  let _owner: _PayloadOwner = _PayloadOwner

  new create() =>
    _field()
    _with()
    _with_loop()
    _for()
    _destructuring_for()
    _object_literal()
    _assigned_again()
    _sent_from_a_tuple(recover _Payload end)
    _parameter(recover _Payload end)

  // During the call, `_payload` still holds the object that the call sends, and
  // a collection would trace that object while its new owner changes it. So the
  // actor must not collect until the assignment stores the new object.
  // cmake/RunMidbehaviorGC.cmake looks up the names of the behaviors in the
  // trace.
  be _field() =>
    _payload = _send(consume _payload)

  // The compiler makes an assignment of its own for what a `with` block, a
  // `for` loop or an object literal starts with. The field stays consumed after
  // that assignment.
  be _with() =>
    _payload =
      (
        with d = _give(consume _payload) do _churn() end
        recover _Payload end
      )

  be _with_loop() =>
    _payload =
      (
        with d = _give(consume _payload) do
          @pony_triggergc(@pony_ctx())
          var i: U64 = 0
          while i < 16 do
            _last = Array[U64].init(99, _length)
            i = i + 1
          end
        end
        recover _Payload end
      )

  be _for() =>
    _payload =
      (
        for i in _give(consume _payload) do None end
        _churn()
        recover _Payload end
      )

  be _destructuring_for() =>
    _payload =
      (
        for (i, j) in (_give(consume _payload), _TakesPayload) do
          None
        end
        _churn()
        recover _Payload end
      )

  be _object_literal() =>
    _payload =
      _replace(
        object
          let first: _TakesPayload = _give(consume _payload)
          let second: U64 = _churn()
        end)

  // The field has an object again during the second call, so that one collects.
  be _assigned_again() =>
    _payload = _give_and_replace(consume _payload)
    _churn()

  // The new owner has the object during `_churn`. The tuple on the right side
  // still refers to it and is still in use, so the actor must not collect.
  be _sent_from_a_tuple(payload: _Payload iso) =>
    (_, (let sent: _Payload iso, _send_for_holder(consume sent).array)) =
      (_length, (consume payload, Array[U64]))

  // A parameter that is consumed isn't live, so this one collects.
  be _parameter(payload: _Payload iso) =>
    let next: _Payload ref = _send(consume payload)
    try
      if next.array(63)? != 7 then @pony_exitcode(160) end
    else
      @pony_exitcode(161)
    end

  fun ref _send(payload: _Payload iso): _Payload iso^ =>
    _owner.take(consume payload)
    _churn()
    recover _Payload end

  fun ref _give_and_replace(payload: _Payload iso): _Payload iso^ =>
    _owner.take(consume payload)
    recover _Payload end

  fun ref _send_for_holder(payload: _Payload iso): _Payload =>
    _owner.take(consume payload)
    _churn()
    _Payload

  fun ref _give(payload: _Payload iso): _TakesPayload =>
    _owner.take(consume payload)
    _TakesPayload

  fun ref _replace(o: Any ref): _Payload iso^ =>
    _churn()
    recover _Payload end

  fun ref _churn(): U64 =>
    @pony_triggergc(@pony_ctx())
    var i: U64 = 0
    while i < 16 do
      _last = Array[U64].init(99, _length)
      i = i + 1
    end
    i
