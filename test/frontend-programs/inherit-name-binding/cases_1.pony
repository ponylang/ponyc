trait B07Foo[In: Any val]
  fun describe(x: In): String =>
    let f = {(y: In): String => iftype In <: String then "In=String" else "In=other" end}
    f(x)

class B07Bar[In: U8] is B07Foo[String]
  new create() => None

primitive B07Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-lambda-in-default-uses-trait-parameter-not-class-one",
      B07Bar[U8].describe("s"))

primitive B22Run
  fun apply(env: Env) =>
    _P(env,
      "name-binding-trait-type-parameter-in-lambda-in-inherited-default",
      B22Sizer.describe()("hello"))

trait B22Foo[In: Any val]
  fun apply(x: In): USize

  fun describe(): {(In): String} =>
    let self: B22Foo[In] box = this
    {(x: In)(self): String => "size " + self(x).string()}

class B22Sizer is B22Foo[String]
  fun apply(x: String): USize => x.size()
