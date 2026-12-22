use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _ErrorInfos is UnitTest
  """
  The `infos` of an error are its informational messages in order, and none of
  them has `infos` of its own. If each one also had the messages after it, the
  memory for an error would double with each message.
  """
  fun name(): String => "error/infos"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "error_infos")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassExpr)
    | let _: Program => h.fail("The fixture compiled.")
    | let errors: Array[Error] val =>
      h.assert_eq[USize](1, errors.size())
      let messages = Array[String]
      for info in errors(0)?.infos.values() do
        let file = Path.base(info.file as String)
        let snippet = (info.source_snippet as String).clone() .> strip()
        messages.push(
          file + ":" + info.position.string() + " " + info.msg + " | " +
            consume snippet)
        h.assert_eq[USize](0, info.infos.size(), info.msg)
      end
      h.assert_array_eq[String](
        [ "main.pony:3:9 argument type is String val | Foo(\"bad\")"
          "foo.pony:2:14 parameter type requires U8 val^ | " +
            "new create(number: U8) =>"
          "main.pony:3:9 String val is not a subtype of U8 val^ | Foo(\"bad\")"
        ],
        messages)
    end
