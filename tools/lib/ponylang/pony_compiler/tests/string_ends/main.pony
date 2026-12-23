actor Main
  new create(env: Env) =>
    foo("")
    foo("a")
    foo("\"")
    foo("\\")
    foo("""a""")
    foo("""""")
    foo(""""a""""")
    foo("""\""")
    foo("""
      a "b"
    """)
    foo("a
b")
    foo("" + "")

  fun foo(s: String) => None

class Last
  fun apply(): String => """a "b" c"""