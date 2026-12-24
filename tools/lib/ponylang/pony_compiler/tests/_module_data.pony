use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _ModuleData is UnitTest
  """
  A module has the path, the qualified name, and the ID that the compiler gave
  it. If a module is in a directory of another one, its qualified name starts
  with the name of that one, as in `split_method_group/sized`.
  """
  fun name(): String => "module/data"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "split_method_group")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassScope)
    | let program: Program =>
      let modules = Array[Module] .> concat(program.modules())
      h.assert_eq[USize](3, modules.size())

      let main = modules(0)?
      h.assert_eq[String](dir, main.path)
      h.assert_eq[String]("split_method_group", main.qualified_name)
      h.assert_eq[String]("$1", main.hygienic_id)

      // The compiler loads this one first.
      let builtin = modules(1)?
      h.assert_eq[String]("builtin", Path.base(builtin.path))
      h.assert_eq[String]("builtin", builtin.qualified_name)
      h.assert_eq[String]("$0", builtin.hygienic_id)

      let nested = modules(2)?
      h.assert_eq[String](Path.join(dir, "sized"), nested.path)
      h.assert_eq[String]("split_method_group/sized", nested.qualified_name)
      h.assert_eq[String]("$2", nested.hygienic_id)

      // The data of a file is its source. It isn't NULL, but it's no module.
      let file = (main.file() as SourceFile).ast
      h.assert_error({() ? => Module(program, file)? })
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end
