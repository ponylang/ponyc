use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _StringEnds is UnitTest
  """
  A string literal ends at its last quote. The fixture has empty strings,
  escapes, triple quotes, and one at the end of the file. The compiler makes one
  string of several with a `+`. It ends where the last one does.
  """
  fun name(): String => "ast/string_ends"

  fun apply(h: TestHelper) ? =>
    let expected =
      [ as ((USize, USize), (USize, USize)):
        ((3, 9), (3, 10))
        ((4, 9), (4, 11))
        ((5, 9), (5, 12))
        ((6, 9), (6, 12))
        ((7, 9), (7, 15))
        ((8, 9), (8, 14))
        ((9, 9), (9, 18))
        ((10, 9), (10, 15))
        ((11, 9), (13, 7))
        ((14, 9), (15, 2))
        ((16, 12), (16, 15))
        ((22, 9), (23, 9))
        ((25, 9), (26, 16))
        ((27, 37), (29, 7))
        ((30, 32), (30, 34))
        ((30, 43), (30, 47))
        ((33, 26), (33, 38))
      ]
    let dir = Path.join(Path.dir(__loc.file()), "string_ends")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassFinaliser)
    | let program: Program =>
      let strings: _StringSpans ref = _StringSpans
      (program.module() as Module).files().next()?.ast.visit(strings)
      h.assert_eq[USize](expected.size(), strings.spans.size())
      for (i, ((line, col), (last_line, last_col))) in expected.pairs() do
        (let first, let last) = strings.spans(i)?
        h.assert_eq[Position](Position(line, col), first)
        h.assert_eq[Position](Position(last_line, last_col), last)
      end
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

class \nodoc\ ref _StringSpans is ASTVisitor
  """
  Collects the first and the last position of each string literal.
  """
  let spans: Array[(Position, Position)] = Array[(Position, Position)]

  fun ref visit(ast: AST box): VisitResult =>
    // The compiler adds the use of builtin in the first line.
    if (ast.id() == TokenIds.tk_string()) and (ast.line() > 1) then
      spans.push(ast.span())
    end
    Continue
