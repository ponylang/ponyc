use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _ReceiverCap is UnitTest
  """
  The capability of a value when you call a method on it. For a viewpoint, that
  is the one that you get through it, and there is none if the left side can be
  a `tag`. A union, an intersection or a tuple has none.
  """
  fun name(): String => "compile_session/receiver_cap"

  fun apply(h: TestHelper) ? =>
    let no_cap = TokenIds.tk_none()
    let expected =
      [ ("nominal_ref", TokenIds.tk_ref())
        ("nominal_iso", TokenIds.tk_iso())
        ("nominal_trn", TokenIds.tk_trn())
        ("aliased_iso", TokenIds.tk_tag())
        ("aliased_trn", TokenIds.tk_box())
        ("ephemeral_iso", TokenIds.tk_iso())
        ("alias_ref", TokenIds.tk_ref())
        ("parameter_read", TokenIds.tk_cap_read())
        ("parameter_any", TokenIds.tk_cap_any())
        ("parameter_tag", TokenIds.tk_tag())
        ("this_ref", TokenIds.tk_box())
        // The compiler replaces this viewpoint, `read_val` and `box_ref` with
        // a type that has the capability.
        ("this_val", TokenIds.tk_val())
        ("this_iso", TokenIds.tk_tag())
        ("this_alias", TokenIds.tk_box())
        ("view_alias", TokenIds.tk_box())
        ("aliased_view_alias", TokenIds.tk_box())
        ("read_ref", TokenIds.tk_box())
        ("read_val", TokenIds.tk_val())
        ("chained_ref", TokenIds.tk_box())
        ("chained_alias", TokenIds.tk_box())
        ("this_parameter", TokenIds.tk_tag())
        ("box_ref", TokenIds.tk_box())
        // An `iso` for some type arguments of M and a `val` for others. You can
        // call a `box` method on both.
        ("varying", TokenIds.tk_box())
        // The type of a local with that value. An alias of an `iso^` is an
        // `iso`, so a `box` method can be called here too.
        ("aliased_varying", TokenIds.tk_box())
        ("read_iso", TokenIds.tk_tag())
        ("read_send", TokenIds.tk_tag())
        ("either", no_cap)
        ("this_either", no_cap)
        ("union", no_cap)
        ("intersection", no_cap)
        ("tuple", no_cap) ]

    let session =
      CompileSession(
        FilePath(
          FileAuth(h.env.root),
          Path.join(Path.dir(__loc.file()), "receiver_cap")),
        PonyPath(h.env) as String
        where limit = PassExpr)
    let program =
      match \exhaustive\ session.program()
      | let program': Program => program'
      | None =>
        h.fail("The fixture didn't compile: " + session.errors()(0)?.msg)
        return
      end

    let types =
      object ref is ASTVisitor
        let bodies: Array[(String, AST box)] = Array[(String, AST box)]
        let found: Array[(String, AST box)] = Array[(String, AST box)]

        fun ref visit(ast: AST box): VisitResult =>
          if ast.id() == TokenIds.tk_param() then
            try found.push((ast(0)?.token_value() as String, ast(1)?)) end
          elseif ast.id() == TokenIds.tk_type() then
            try
              bodies.push((ast(0)?.token_value() as String, ast(3)?(0)?))
            end
          end
          Continue
      end
    ((program.module() as Module).file() as SourceFile).ast.visit(types)

    for (i, (parameter, cap)) in expected.pairs() do
      (let name', let type_ast) = types.found(i)?
      h.assert_eq[String](parameter, name')
      h.assert_eq[String](
        TokenIds.string(cap),
        TokenIds.string(session.receiver_cap(type_ast)),
        parameter)
    end

    // The compiler doesn't change the body of an alias, so a viewpoint there
    // still has an alias or a whole union on its right side. Only there can the
    // left side be a tag.
    let bodies =
      [ ("View", TokenIds.tk_box())
        ("ViewOfAlias", TokenIds.tk_box())
        ("ViewOfUnion", no_cap)
        ("NestedView", no_cap)
        ("ViewOfAny", no_cap) ]
    for (alias_name, cap) in bodies.values() do
      var checked = false
      for (name', body) in types.bodies.values() do
        if name' == alias_name then
          checked = true
          h.assert_eq[TokenId](TokenIds.tk_arrow(), body.id(), alias_name)
          h.assert_eq[String](
            TokenIds.string(cap),
            TokenIds.string(session.receiver_cap(body)),
            "body of " + alias_name)
        end
      end
      h.assert_true(checked, "no alias " + alias_name)
    end

    // After `dispose()`, the session gives no capability for any type.
    session.dispose()
    (_, let nominal) = types.found(0)?
    h.assert_eq[TokenId](no_cap, session.receiver_cap(nominal))
