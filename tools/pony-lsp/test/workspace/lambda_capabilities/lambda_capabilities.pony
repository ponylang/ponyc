class _LambdaCapabilities
  let field: {()} val = {() => None } val

  fun last(): {()} val =>
    {() => None } val

  fun lines() =>
    let lambda =
      {() =>
        None
      } // a comment
        box
    lambda

  fun from_parameter() =>
    _take({() => None })
    _take({()(a = U8(1)) => a; None } val)

  fun _take(f: {()} val) => None

class _EndsWithLambda
  fun nested(): Any =>
    {() => {() => None } val } val

  fun bare(): @{()} val =>
    @{() => None } val

interface _Named
  fun name(): String => "name"

class _ObjectCapability
  fun apply(): Any =>
    object ref is _Named
      let field: {()} val = {() => None }
    end

class _BareWithoutCapability
  fun apply(): @{()} =>
    @{() =>
      None
    }
