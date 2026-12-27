use l = "lib"

primitive B02Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-inherited-default-alias-not-shadowed-by-class-field",
      B02Bar.make())

class B02Bar is l.B02Foo
  let u: String = "field"
  new create() => None

primitive B04Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-inherited-default-ignores-class-type-parameter",
      B04Bar[B04Wrap].make())

primitive B04Wrap
  fun name(): String => "WRAP (captured!)"

class B04Bar[B04Helper: B04Wrap] is l.B04Foo

primitive B06Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-inherited-default-uses-lib-type-over-main-type",
      B06Bar.make())

primitive B06Helper
  fun name(): String => "main.Helper (wrong)"

class B06Bar is l.B06Foo

primitive B08Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-lambda-in-inherited-default-uses-lib-type",
      B08Bar.make())

primitive B08Helper
  fun name(): String => "main.Helper (wrong)"

class B08Bar is l.B08Foo

primitive B13Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-lambda-matches-trait-package-type-alias",
      B13Bar.make())
    _P(env,
      "name-binding-lambda-matches-trait-package-type-alias",
      l.B13Inside.make())

class B13Bar is l.B13Foo

primitive B14Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-lambda-matches-trait-package-type-alias-same-package",
      l.B14Inside.make())

primitive B15Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-lambda-parameter-type-in-inherited-default",
      B15Bar.make())

class B15Bar is l.B15Foo

primitive B18Q
  fun string(): String iso^ => "B".clone()
class B18C is l.B18T
primitive B18Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-method-type-parameter-in-literal-no-name-clash",
      B18C.m[U8](7).string())

primitive B19B
  fun string(): String iso^ => "B".clone()
class B19C is l.B19T
primitive B19Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-method-type-parameter-not-replaced-by-same-named-type",
      B19C.m[U8](7).string())

primitive B20B
  fun string(): String iso^ => "B".clone()
class B20C is l.B20T
primitive B20Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-method-type-parameter-same-named-type-captured-string",
      B20C.m[U8](7).string())
