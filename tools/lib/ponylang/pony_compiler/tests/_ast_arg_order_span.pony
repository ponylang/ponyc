use "files"
use "pony_test"

use "../pony_compiler"

class \nodoc\ iso _ASTArgOrderSpan is UnitTest
  """
  A call with reordered `where` arguments has a synthetic `TK_ARGORDER` child
  with `TK_ARGINDEX` leaves. Those metadata nodes are abstract, and `AST.span()`
  skips them.
  """
  fun name(): String => "ast/argorder-span"

  fun apply(h: TestHelper) ? =>
    let source_dir =
      Path.join(Path.dir(__loc.file()), "argorder_span")
    let pony_path = PonyPath(h.env) as String
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), source_dir),
      [pony_path] where limit = PassExpr)
    | let p: Program =>
      let file = ((p.module() as Module).file() as SourceFile)
      let call = _find_argorder_call(file.ast)?
      let order = call(2)?
      h.assert_eq[TokenId](TokenIds.tk_argorder(), order.id())
      h.assert_true(order.is_abstract())
      (let order_start, let order_end) = order.span()
      h.assert_true(order_start == Position.max())
      h.assert_true(order_end == Position.min())
      let idx = order.child() as AST box
      h.assert_eq[TokenId](TokenIds.tk_argindex(), idx.id())
      h.assert_true(idx.is_abstract())
      (let idx_start, let idx_end) = idx.span()
      h.assert_true(idx_start == Position.max())
      h.assert_true(idx_end == Position.min())
      (let start, let finish) = call.span()
      h.assert_eq[USize](7, start.line())
      h.assert_eq[USize](7, finish.line())
    | let e: Array[Error] val =>
      h.fail("compilation failed")
    end

  fun _find_argorder_call(node: AST box): AST box ? =>
    if (node.id() == TokenIds.tk_call()) then
      try
        if node(2)?.id() == TokenIds.tk_argorder() then
          return node
        end
      end
    end
    for child in node.children() do
      try
        return _find_argorder_call(child)?
      end
    end
    error
