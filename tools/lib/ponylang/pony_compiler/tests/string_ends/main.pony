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

class Joined
  fun two(): String =>
    "a" +
      "b"
  fun three(x: String): String =>
    x + "a" +
      "b" + "cd"
  fun triple(): String => "a" + "b" + """
    c
    """
  fun parentheses(): String => "a" + ("b" + "c")

class Last
  fun apply(): String => """a "b" c"""