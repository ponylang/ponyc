use "files"
use "pony_test"

use "../pony_compiler"

class \nodoc\ iso _ASTEndPosRenamedCapture is UnitTest
  """
  The field an actor object literal uses for a captured variable, when one of
  the literal's own fields has the variable's name, has a generated name. Its
  nice name is the variable's name, and its end position covers that name.
  """
  fun name(): String => "ast/end-pos-renamed-capture"

  fun apply(h: TestHelper) ? =>
    let source_dir =
      Path.join(Path.dir(__loc.file()), "actor_literal_capture")
    let pony_path = PonyPath(h.env) as String
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), source_dir),
      [pony_path] where limit = PassExpr)
    | let p: Program =>
      let file = ((p.module() as Module).file() as SourceFile)
      let id = _renamed_capture(file.ast)?
      h.assert_eq[String]("captured_count", id.nice_name())
      let start = id.position()
      match \exhaustive\ id.end_pos()
      | let e: Position =>
        h.assert_eq[USize](start.line(), e.line())
        // `captured_count` is 14 characters long.
        h.assert_eq[USize](start.column() + 13, e.column())
      | None =>
        h.fail("no end position")
      end
    | let e: Array[Error] val =>
      h.fail("compilation failed")
    end

  fun _renamed_capture(file: AST box): AST box ? =>
    """
    The ID of the field of an actor in `file` whose name isn't its nice name.
    """
    for entity in file.children() do
      if entity.id() != TokenIds.tk_actor() then continue end
      for member in entity(4)?.children() do
        if member.id() != TokenIds.tk_fvar() then continue end
        let id = member(0)?
        if (id.token_value() as String) != id.nice_name() then return id end
      end
    end
    error
