actor \nodoc\ _FunTag
  // Mutable so the optimizer keeps the arrays on the heap. 512 U64 elements
  // (4096 bytes) puts the kept and churn arrays in the same pool size class.
  var _length: USize = 512

  new create() =>
    _ref()
    _val()
    _box()
    _self_ref()
    _primitive_val()
    _interface_ref()
    _rec_ref()

  fun tag _self_churn(n: USize, len: USize): USize =>
    var total: USize = 0
    var i: USize = 0
    while i < n do
      let a = Array[U64].init(0, len)
      total = total + a.size()
      i = i + 1
    end
    if (digestof this) == 0 then total = total + 1 end
    total

  be _ref() =>
    let len = _length
    let kept = Array[U64].init(11, len)
    let c: _FunTagClass ref = _FunTagClass(111, len)
    let total = c.churn(2000, len)
    try
      if (total != (2000 * len)) or (kept(len - 1)? != 11) or
        not c.check(111, len)
      then
        @pony_exitcode(120)
      end
    else
      @pony_exitcode(121)
    end

  be _val() =>
    let len = _length
    let kept = Array[U64].init(22, len)
    let v: _FunTagClass val = recover val _FunTagClass(222, len) end
    let total = v.churn(2000, len)
    try
      if (total != (2000 * len)) or (kept(len - 1)? != 22) or
        not v.check(222, len)
      then
        @pony_exitcode(122)
      end
    else
      @pony_exitcode(123)
    end

  be _box() =>
    let len = _length
    let kept = Array[U64].init(33, len)
    let b: _FunTagClass box = _FunTagClass(333, len)
    let total = b.churn(2000, len)
    try
      if (total != (2000 * len)) or (kept(len - 1)? != 33) or
        not b.check(333, len)
      then
        @pony_exitcode(124)
      end
    else
      @pony_exitcode(125)
    end

  be _self_ref() =>
    let len = _length
    let kept = Array[U64].init(44, len)
    let total = this._self_churn(2000, len)
    try
      if (total != (2000 * len)) or (kept(len - 1)? != 44) then
        @pony_exitcode(126)
      end
    else
      @pony_exitcode(127)
    end

  be _primitive_val() =>
    let len = _length
    let kept = Array[U64].init(55, len)
    let total = _FunTagPrimitive.churn(2000, len)
    try
      if (total != (2000 * len)) or (kept(len - 1)? != 55) then
        @pony_exitcode(128)
      end
    else
      @pony_exitcode(129)
    end

  be _interface_ref() =>
    let len = _length
    let kept = Array[U64].init(66, len)
    let ir: _FunTagChurner ref = _FunTagClass(666, len)
    let total = ir.churn(2000, len)
    try
      if (total != (2000 * len)) or (kept(len - 1)? != 66) or
        not ir.check(666, len)
      then
        @pony_exitcode(130)
      end
    else
      @pony_exitcode(131)
    end

  be _rec_ref() =>
    let len = _length
    let kept = Array[U64].init(77, len)
    let c: _FunTagClass ref = _FunTagClass(777, len)
    let total = c.rec(32, len)
    try
      if (total != (32 * len)) or (kept(len - 1)? != 77) or
        not c.check(777, len)
      then
        @pony_exitcode(132)
      end
    else
      @pony_exitcode(133)
    end
