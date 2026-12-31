use "pony_test"

actor \nodoc\ Main is TestList
  new create(env: Env) =>
    PonyTest(env, this)

  new make() => None

  fun tag tests(test: PonyTest) =>
    test.property(_ListReverseProperty
      where fixed_inputs = recover iso
        [as Array[USize]: Array[USize]; [as USize: 1]; [as USize: 2; 1; 2]]
      end)
    test.property(_ListReverseOneProperty)
    test(_ListReverseMultipleProperties)
    test.property(_CustomClassFlatMapProperty)
    test.property(_CustomClassMapProperty)
    test.property(_CustomClassCustomGeneratorProperty)
    test.property(_AsyncTCPSenderProperty)
    test.property(_AsyncRoundTrip)
    test.property(_OperationOnCollectionProperty)
    test.property(_HealthCheckProperty)
    test.property(_MultiFailureProperty)
