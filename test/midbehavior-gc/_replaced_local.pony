class \nodoc\ _Replacer
  """
  Each method replaces the value of a local that was live during a call, and
  returns the array that the local had. So the collection during that call must
  not free it. In all but `consumed_in_a_branch`, the call is a recursive one,
  and its last level collects.
  """
  let _length: USize
  var _last: Array[U64] = Array[U64]

  new create(length: USize) =>
    _length = length

  fun ref _collect() =>
    @pony_triggergc(@pony_ctx())
    var i: U64 = 0
    while i < 16 do
      _last = Array[U64].init(99, _length)
      i = i + 1
    end

  fun ref result(n: U64): Array[U64] =>
    var local = Array[U64].init(n, _length)
    if n == 0 then
      _collect()
      return local
    end
    local = result(n - 1)

  fun ref assigned(n: U64): Array[U64] =>
    var local = Array[U64].init(n, _length)
    if n == 0 then
      _collect()
      return local
    end
    let old: Array[U64] = local = assigned(n - 1)
    old

  fun ref branch(n: U64): Array[U64] =>
    var local = Array[U64].init(n, _length)
    if n == 0 then
      _collect()
      return local
    end
    local = if _length > 0 then branch(n - 1) else local end

  fun ref after(n: U64): (Array[U64] | None) =>
    var local: (Array[U64] | None) = Array[U64].init(n, _length)
    if n == 0 then
      _collect()
      return local
    end
    after(n - 1)
    local = None

  fun ref through(n: U64): (Array[U64] | None) =>
    var local: (Array[U64] | None) = Array[U64].init(n, _length)
    if n == 0 then
      _collect()
      return local
    end
    let called = through(n - 1)
    local = called

  fun ref after_branch(n: U64): (Array[U64] | None) =>
    var local: (Array[U64] | None) = Array[U64].init(n, _length)
    if n == 0 then
      _collect()
      return local
    end
    if _length > 0 then after_branch(n - 1) else None end
    local = None

  // The `consume` ends the lifetime of the local in one branch only.
  fun ref consumed_in_a_branch(n: U64): Array[U64] iso^ =>
    var local = recover iso Array[U64].init(3, 64) end
    if n == 0 then
      return consume local
    end
    _collect()
    let old = local = recover iso Array[U64] end
    consume old

actor \nodoc\ _ReplacedLocal
  """
  The heap must be swept during each behavior. cmake/RunMidbehaviorGC.cmake has
  their names, in the order in which `create` calls them.
  """
  // The array length is read from a field so that the optimizer can't treat it
  // as a constant or move the arrays to the stack.
  var _length: USize = 64

  new create() =>
    _result()
    _assigned()
    _branch()
    _after()
    _through()
    _after_branch()
    _consumed_in_a_branch()

  be _result() =>
    _check(_Replacer(_length).result(3))

  be _assigned() =>
    _check(_Replacer(_length).assigned(3))

  be _branch() =>
    _check(_Replacer(_length).branch(3))

  be _after() =>
    _check(_Replacer(_length).after(3))

  be _through() =>
    _check(_Replacer(_length).through(3))

  be _after_branch() =>
    _check(_Replacer(_length).after_branch(3))

  be _consumed_in_a_branch() =>
    _check(_Replacer(_length).consumed_in_a_branch(3))

  // A loop here would poll, and could sweep the heap after a call that didn't.
  fun _check(result: (Array[U64] | None)) =>
    match \exhaustive\ result
    | let array: Array[U64] =>
      if array.size() != _length then @pony_exitcode(151) end
      try
        if (array(0)? != 3) or (array(_length - 1)? != 3) then
          @pony_exitcode(150)
        end
      else
        @pony_exitcode(181)
      end
    | None =>
      @pony_exitcode(152)
    end
