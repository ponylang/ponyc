use "files"
use "pony_test"

use "../pony_compiler"

primitive \nodoc\ _InheritedKindsFixture
  """
  Compile the inherited_kinds fixture to the expr pass: trait T's method mk
  holds an object literal providing trait W, and class C inherits mk; trait G
  has a guarded method g, which class D inherits; trait A1 takes trait A0's
  abstract method a; trait B2 gets a body for method b from both B0 and B1.
  """
  fun apply(h: TestHelper): (SourceFile | None) =>
    let source_dir = Path.join(Path.dir(__loc.file()), "inherited_kinds")
    let pony_path =
      try
        PonyPath(h.env) as String
      else
        h.fail("PONYPATH not set")
        return None
      end
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), source_dir),
      [pony_path] where limit = PassExpr)
    | let p: Program =>
      try
        return (p.module() as Module).file() as SourceFile
      end
      h.fail("no source file")
    | let e: Array[Error] val =>
      h.fail("compilation failed")
    end
    None

class \nodoc\ _MatchCounter is ASTVisitor
  var count: USize = 0

  fun ref visit(ast: AST box): VisitResult =>
    if ast.id() == TokenIds.tk_match() then
      count = count + 1
    end
    Continue

class \nodoc\ iso _ASTVisitSkipsInheritedCode is UnitTest
  """
  The fixture has two matches: one written in T's literal and one in G's
  guarded g. Visiting the file meets each once: the first in the class made
  from the literal, not again in C's mk; the second in G's own g, not again in
  D's.
  """
  fun name(): String => "ast/visit-skips-inherited-code"

  fun apply(h: TestHelper) =>
    match _InheritedKindsFixture(h)
    | let file: SourceFile =>
      let counter: _MatchCounter ref = _MatchCounter
      file.ast.visit(counter)
      h.assert_eq[USize](2, counter.count)
    end

class \nodoc\ iso _ASTInheritedKinds is UnitTest
  """
  Which nodes are inherited code: the methods each type gets from a trait it
  provides, which are the class made from T's literal's w (from W), C's mk
  (from T), D's two specializations of g (from G), A1's a and B2's b (from A0
  and B0, where their signatures are written). The class made from T's literal,
  and T's, G's, W's, A0's, B0's and B1's own methods, are not.
  """
  fun name(): String => "ast/inherited-kinds"

  fun apply(h: TestHelper) =>
    match _InheritedKindsFixture(h)
    | let file: SourceFile =>
      var trait_classes: USize = 0
      var provided = Array[String]

      for entity in file.ast.children() do
        let trait_class = entity.has_annotation("ponyint_anon_trait")
        let entity_name =
          if trait_class then "literal" else _name(entity, 0) end
        if trait_class then
          trait_classes = trait_classes + 1
          h.assert_false(entity.is_inherited_code())
        end

        try
          for member in entity(4)?.children() do
            let methods =
              if member.id() == TokenIds.tk_methodgroup() then
                member.children()
              else
                [member].values()
              end

            for m in methods do
              if m.is_inherited_code() then
                h.assert_true(m.has_annotation("ponyint_provided"))
                provided.push(entity_name + "." + _name(m, 1))
              end
            end
          end
        end
      end

      h.assert_eq[USize](1, trait_classes)
      h.assert_array_eq_unordered[String](
        ["literal.w"; "C.mk"; "D.g"; "D.g"; "A1.a"; "B2.b"], provided)
    end

  fun _name(node: AST box, index: USize): String =>
    try
      (node(index)?.token_value() as String)
    else
      ""
    end
