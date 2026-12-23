trait _DsMethodEnds
  be no_parameters()
  be type_parameters[A: Any val]() // a comment
  fun in_brackets(a: (U8 | U16)): (U8 | None) =>
    (match a
    | let b: (U8 | U16) if true => U8(1)
    else None
    end)
  fun one_line(a: Array[U8]): USize => if true then a.size() else 0 end
  fun last_line() =>
    if true then
      None
    end // end

primitive _DsIntrinsic
  fun intrinsic(): Bool => compile_intrinsic
