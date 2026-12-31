class ForAll[T]
  """
  Runs a single-argument property check inline within a `UnitTest`.
  """
  let _gen: Generator[T] val
  let _helper: TestHelper
  let _params: PropertyParams

  new create(
    gen': Generator[T] val,
    h: TestHelper,
    params': PropertyParams = PropertyParams)
  =>
    _gen = gen'
    _helper = h
    _params = params'

  fun ref apply(
    prop: {(T, PropertyHelper) ?} val,
    fixed_inputs: (Array[T] iso | None) = None)
    ?
  =>
    """
    Check `fixed_inputs` in order before generating samples for `prop`.
    Each value supplies the argument for one call.
    See `PonyTest.property` for the order of checks and failure handling.
    """
    _PropertyTest[T](
      object iso is Property[T]
        fun name(): String => ""

        fun params(): PropertyParams => _params

        fun gen(): Generator[T] => _gen

        fun ref property(arg1: T, h: PropertyHelper) ? =>
          prop(consume arg1, h)?
      end
      where fixed_inputs = consume fixed_inputs
    ).apply(_helper)?

class ForAll2[T1, T2]
  """
  Runs a two-argument property check inline within a `UnitTest`.
  """
  let _gen1: Generator[T1] val
  let _gen2: Generator[T2] val
  let _helper: TestHelper
  let _params: PropertyParams

  new create(
    gen1': Generator[T1] val,
    gen2': Generator[T2] val,
    h: TestHelper,
    params': PropertyParams = PropertyParams)
  =>
    _gen1 = gen1'
    _gen2 = gen2'
    _helper = h
    _params = params'

  fun ref apply(
    prop: {(T1, T2, PropertyHelper) ?} val,
    fixed_inputs: (Array[(T1, T2)] iso | None) = None)
    ?
  =>
    """
    Check `fixed_inputs` in order before generating samples for `prop`.
    Each tuple supplies all 2 arguments for one call.
    See `PonyTest.property` for the order of checks and failure handling.
    """
    _PropertyTest[(T1, T2)](
      object iso is Property2[T1, T2]
        fun name(): String => ""
        fun params(): PropertyParams => _params
        fun gen1(): Generator[T1] => _gen1
        fun gen2(): Generator[T2] => _gen2
        fun ref property2(arg1: T1, arg2: T2, h: PropertyHelper) ? =>
          prop(consume arg1, consume arg2, h)?
      end
      where fixed_inputs = consume fixed_inputs
    ).apply(_helper)?

class ForAll3[T1, T2, T3]
  """
  Runs a three-argument property check inline within a `UnitTest`.
  """
  let _gen1: Generator[T1] val
  let _gen2: Generator[T2] val
  let _gen3: Generator[T3] val
  let _helper: TestHelper
  let _params: PropertyParams

  new create(
    gen1': Generator[T1] val,
    gen2': Generator[T2] val,
    gen3': Generator[T3] val,
    h: TestHelper,
    params': PropertyParams = PropertyParams)
  =>
    _gen1 = gen1'
    _gen2 = gen2'
    _gen3 = gen3'
    _helper = h
    _params = params'

  fun ref apply(
    prop: {(T1, T2, T3, PropertyHelper) ?} val,
    fixed_inputs: (Array[(T1, T2, T3)] iso | None) = None)
    ?
  =>
    """
    Check `fixed_inputs` in order before generating samples for `prop`.
    Each tuple supplies all 3 arguments for one call.
    See `PonyTest.property` for the order of checks and failure handling.
    """
    _PropertyTest[(T1, T2, T3)](
      object iso is Property3[T1, T2, T3]
        fun name(): String => ""
        fun params(): PropertyParams => _params
        fun gen1(): Generator[T1] => _gen1
        fun gen2(): Generator[T2] => _gen2
        fun gen3(): Generator[T3] => _gen3
        fun ref property3(arg1: T1, arg2: T2, arg3: T3, h: PropertyHelper) ? =>
          prop(consume arg1, consume arg2, consume arg3, h)?
      end
      where fixed_inputs = consume fixed_inputs
    ).apply(_helper)?

class ForAll4[T1, T2, T3, T4]
  """
  Runs a four-argument property check inline within a `UnitTest`.
  """
  let _gen1: Generator[T1] val
  let _gen2: Generator[T2] val
  let _gen3: Generator[T3] val
  let _gen4: Generator[T4] val
  let _helper: TestHelper
  let _params: PropertyParams

  new create(
    gen1': Generator[T1] val,
    gen2': Generator[T2] val,
    gen3': Generator[T3] val,
    gen4': Generator[T4] val,
    h: TestHelper,
    params': PropertyParams = PropertyParams)
  =>
    _gen1 = gen1'
    _gen2 = gen2'
    _gen3 = gen3'
    _gen4 = gen4'
    _helper = h
    _params = params'

  fun ref apply(
    prop: {(T1, T2, T3, T4, PropertyHelper) ?} val,
    fixed_inputs: (Array[(T1, T2, T3, T4)] iso | None) = None)
    ?
  =>
    """
    Check `fixed_inputs` in order before generating samples for `prop`.
    Each tuple supplies all 4 arguments for one call.
    See `PonyTest.property` for the order of checks and failure handling.
    """
    _PropertyTest[(T1, T2, T3, T4)](
      object iso is Property4[T1, T2, T3, T4]
        fun name(): String => ""
        fun params(): PropertyParams => _params
        fun gen1(): Generator[T1] => _gen1
        fun gen2(): Generator[T2] => _gen2
        fun gen3(): Generator[T3] => _gen3
        fun gen4(): Generator[T4] => _gen4
        fun ref property4(
          arg1: T1,
          arg2: T2,
          arg3: T3,
          arg4: T4,
          h: PropertyHelper)
          ?
        =>
          prop(
            consume arg1,
            consume arg2,
            consume arg3,
            consume arg4,
            h)?
      end
      where fixed_inputs = consume fixed_inputs
    ).apply(_helper)?
