// Each method reads a value through a class type, which gives it a type such
// as `ReadSeq[T] box->T`. A lambda, an object literal or a partial application
// captures the value, or a partial application returns one.

interface Named
  fun name(): String

class N is Named
  let _n: String
  new val create(n: String) => _n = n
  fun name(): String => _n

class Holder[A]
  let item: A
  new create(a: A) => item = consume a
  fun get(): this->A => item

interface NameFn
  fun apply(): String

interface Getter[T]
  fun apply(): box->T

primitive Captures
  fun by_object[T: Named #read](xs: ReadSeq[T]): Getter[T] ? =>
    let x = xs(0)?
    object
      fun apply(): box->T => x
    end

  fun by_lambda[T: Named #read](xs: ReadSeq[T]): NameFn ? =>
    let x = xs(1)?
    {()(x): String => x.name()}

  fun by_value_capture[T: Named #read](xs: ReadSeq[T]): NameFn ? =>
    let x = xs(2)?
    {()(y = x): String => y.name()}

  fun by_partial_application[T: Named #read](xs: ReadSeq[T]): NameFn ? =>
    let x = xs(3)?
    x~name()

  fun by_method_result[T: Named #read](h: Holder[T] box): String =>
    let get = h~get()
    get().name()

actor Main
  new create(env: Env) =>
    let xs: Array[N val] val =
      [N("object"); N("lambda"); N("value capture"); N("partial application")]

    try
      env.out.print(Captures.by_object[N val](xs)?().name())
      env.out.print(Captures.by_lambda[N val](xs)?())
      env.out.print(Captures.by_value_capture[N val](xs)?())
      env.out.print(Captures.by_partial_application[N val](xs)?())
    end

    let h = Holder[N val](N("method result"))
    env.out.print(Captures.by_method_result[N val](h))
