use @pony_exitcode[None](code: I32)

primitive Low
primitive High

class FieldReaders
  let _value: I32
  let sum: I32

  new create(level: (Low | High)) =>
    match level
    | Low => _value = 1
    | High => _value = 5
    end

    let implicit = {(): I32 => _value}
    let listed = {()(_value): I32 => _value}
    let from_object = object fun apply(): I32 => _value end
    sum = implicit() + listed() + from_object()

  new from_actor(level: (Low | High), checker: Checker) =>
    match level
    | Low => _value = 1
    | High => _value = 5
    end

    sum = 0
    object tag
      be apply() => checker(_value)
    end.apply()

  new from_repeat() =>
    // The body leaves the loop, so nothing runs the condition.
    repeat
      break
    until {(): Bool => _value == 1}() end

    _value = 2
    sum = _value

actor Checker
  be apply(value: I32) =>
    if value == 5 then @pony_exitcode(21) end

actor Main
  new create(env: Env) =>
    if (FieldReaders(Low).sum == 3) and (FieldReaders(High).sum == 15) and
      (FieldReaders.from_repeat().sum == 2)
    then
      FieldReaders.from_actor(High, Checker)
    end
