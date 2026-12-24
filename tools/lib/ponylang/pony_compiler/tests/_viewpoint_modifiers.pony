use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _ViewpointModifiers is UnitTest
  """
  `viewpoint_modifiers` returns the `^` and `!` that apply to a whole viewpoint
  type. It leaves out those of the right side, and returns an empty array for
  a type that isn't a viewpoint.
  """
  fun name(): String => "ast/viewpoint_modifiers"

  fun apply(h: TestHelper) ? =>
    let expected =
      [ as (String, Array[String] val):
        ("plain", [])
        ("alias", ["!"])
        ("ephemeral", ["^"])
        ("right", [])
        ("not_viewpoint", [])
      ]
    let dir = Path.join(Path.dir(__loc.file()), "viewpoint_modifiers")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassFinaliser)
    | let program: Program =>
      let package = (program.module() as Module).ast
      let holder = package.find_in_scope("Holder") as AST
      for (method, modifiers) in expected.values() do
        let return_type = (holder.find_in_scope(method) as AST)(4)?
        h.assert_array_eq[String](
          modifiers, return_type.viewpoint_modifiers(), method)
      end

      // Added to the text of the viewpoint, the modifiers give the text that
      // the compiler prints for the whole type.
      let plain = (holder.find_in_scope("plain") as AST)(4)?
      for method in ["alias"; "ephemeral"].values() do
        let return_type = (holder.find_in_scope(method) as AST)(4)?
        var text = plain.type_string() as String
        for modifier in return_type.viewpoint_modifiers().values() do
          text = "(" + text + ")" + modifier
        end
        h.assert_eq[String](return_type.type_string() as String, text)
      end

      let locals = package.find_in_scope("Locals") as AST
      for (name', modifiers) in
        [ as (String, Array[String] val): ("once", ["!"]); ("twice", ["!"; "!"])
        ].values()
      do
        let local =
          locals.find_node({(ast) =>
            (ast.id() == TokenIds.tk_let()) and
              (try (ast(0)?.token_value() as String) == name' else false end)
          }) as AST box
        h.assert_array_eq[String](
          modifiers, (local.ast_type() as AST).viewpoint_modifiers(), name')
      end
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end
