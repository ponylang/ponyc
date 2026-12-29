use "pony_test"

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // Tests below function across all systems and are listed alphabetically
    test(_TestCustodian)
    test(_TestRegistrar)
    test(_TestRegistrarTuple)

class \nodoc\ iso _TestCustodian is UnitTest
  """
  Dispose of an actor using a Custodian.
  """
  fun name(): String => "bureaucracy/Custodian"

  fun ref apply(h: TestHelper) =>
    h.long_test(2_000_000_000) // 2 second timeout
    let c = Custodian
    c(_TestDisposable(h))
    c.dispose()

class \nodoc\ iso _TestRegistrar is UnitTest
  """
  Register an actor and retrieve it.
  """
  fun name(): String => "bureaucracy/Registrar"

  fun ref apply(h: TestHelper) =>
    h.long_test(2_000_000_000) // 2 second timeout
    let r = Registrar
    r("test") = _TestDisposable(h)

    r[_TestDisposable]("test").next[None]({(value) => value.dispose() })

class \nodoc\ iso _TestRegistrarTuple is UnitTest
  """
  Register a tuple of actors and retrieve it, as a tuple and as a union with a
  tuple. Asking for a tuple with other types rejects the promise.
  """
  fun name(): String => "bureaucracy/RegistrarTuple"

  fun ref apply(h: TestHelper) =>
    h.long_test(2_000_000_000) // 2 second timeout
    h.expect_action("same actors")
    h.expect_action("union")
    h.expect_action("rejected")

    let r = Registrar
    let a = _TestDisposable(h)
    let b = _TestDisposable(h)
    r("pair") = (a, b)

    r[(_TestDisposable, _TestDisposable)]("pair").next[None](
      {(pair) =>
        h.assert_true((pair._1 is a) and (pair._2 is b))
        h.complete_action("same actors")
      },
      {() => h.fail_action("same actors") })

    r[(Registrar | (_TestDisposable, _TestDisposable))]("pair").next[None](
      {(either) =>
        match either
        | (let c: _TestDisposable, let d: _TestDisposable) =>
          h.assert_true((c is a) and (d is b))
          h.complete_action("union")
        else
          h.fail_action("union")
        end
      },
      {() => h.fail_action("union") })

    r[(_TestDisposable, Registrar)]("pair").next[None](
      {(pair) => h.fail_action("rejected") },
      {() => h.complete_action("rejected") })

actor \nodoc\ _TestDisposable
  let _h: TestHelper

  new create(h: TestHelper) =>
    _h = h

  be dispose() =>
    _h.complete(true)
