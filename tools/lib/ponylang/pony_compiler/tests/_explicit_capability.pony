use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _ExplicitCapability is UnitTest
  """
  `explicit_capability` returns the capability of a type parameter reference if
  the constraint doesn't give it, and `None` for any other type.
  """
  fun name(): String => "ast/explicit_capability"

  fun apply(h: TestHelper) ? =>
    let expected =
      [ as (String, (String | None)):
        ("plain", None)
        ("aliased", None)
        ("written", "val")
        ("ephemeral", "iso")
        ("aliased_iso", "tag")
        ("inherited", "val")
        ("from_constraint", None)
        ("same_as_constraint", None)
        ("weaker", "tag")
        ("from_other", None)
        ("same_as_other", None)
        ("nominal", None)
        ("set_star", "val")
        ("set_star_plain", None)
        ("of_iso", None)
        ("of_iso_aliased", None)
        ("of_iso_plain", None)
        ("of_changed", None)
      ]
    let dir = Path.join(Path.dir(__loc.file()), "explicit_capability")

    // The first pass that the method works after.
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassTraits)
    | let program: Program =>
      let package = (program.module() as Module).ast
      _check_methods(h, package.find_in_scope("Holder") as AST, expected)?
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile to PassTraits: " + errors(0)?.msg)
    end

    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassFinaliser)
    | let program: Program =>
      let package = (program.module() as Module).ast
      let entity = package.find_in_scope("Holder") as AST
      _check_methods(h, entity, expected)?

      for (name', capability) in
        [ as (String, (String | None)):
          ("_Written", "val"); ("_WrittenAliased", "iso")
          ("_WrittenEphemeral", "trn")
        ].values()
      do
        let alias = package.find_in_scope(name') as AST
        let reference =
          alias.find_node({(ast) =>
            ast.id() == TokenIds.tk_typeparamref()
          }) as AST box
        h.assert_eq[String](
          capability.string(),
          reference.explicit_capability().string(),
          name' + " " + (reference.type_string() as String))
      end

      for (name', capability) in
        [ as (String, (String | None)): ("same", None); ("changed", "val")
        ].values()
      do
        let local =
          entity.find_node({(ast) =>
            (ast.id() == TokenIds.tk_let()) and
              (try (ast(0)?.token_value() as String) == name' else false end)
          }) as AST box
        h.assert_eq[String](
          capability.string(),
          (local.ast_type() as AST).explicit_capability().string(),
          name')
      end
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

  fun _check_methods(
    h: TestHelper,
    entity: AST,
    expected: Array[(String, (String | None))] box) ?
  =>
    for (method, capability) in expected.values() do
      let return_type = (entity.find_in_scope(method) as AST)(4)?
      h.assert_eq[String](
        capability.string(),
        return_type.explicit_capability().string(),
        method)
    end
