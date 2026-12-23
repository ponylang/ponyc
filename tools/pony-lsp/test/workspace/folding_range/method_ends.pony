interface MethodEnds
  fun docstring_only()
    """
    This docstring is the end of the method.
    """

  fun empty_string(): String =>
    let x: String =
      ""
    x

  fun after() =>
    """
    The quotes above aren't the end of the empty string.
    """
    None

class LastMethod
  fun with_lambda(): U32 =>
    let f = {(): U32 => 1}
    f()

  fun with_capture(): U32 =>
    let x = later()
    let f = {(): U32 => x}
    f()

  fun with_object(): U32 =>
    let o =
      object
        fun apply(): U32 =>
          let y: U32 = 1
          y
      end
    o()

  fun with_block(b: Bool) =>
    if b then
      let a = [later()]
      a.size()
    end
    None

  fun one_line() => None
  fun later(): U32 => 1

  fun with_partial_application(): U32 =>
    let f = this~add(1)
    f(2)

  fun add(a: U32, b: U32): U32 =>
    a + b

  fun with_location(): String =>
    let l = __loc
    l.file()
