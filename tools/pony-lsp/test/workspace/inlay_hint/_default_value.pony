actor _HintCaller
  new create() =>
    let a = _HintDefault.f_default()

  fun f_after() => None

primitive _HintDefault
  fun f_default(
    n: U32 =
      if true then
        let b = U32(1)
        b
      else
        2
      end)
  =>
    None
