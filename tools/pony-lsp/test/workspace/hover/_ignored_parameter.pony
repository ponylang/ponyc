interface val _IgnoredParameterFn
  fun apply(b: U32, a: U32): U32

primitive _IgnoredParameter
  fun demo(): U32 =>
    let f: _IgnoredParameterFn = {(_, x) => x}
    f(1, 2)
