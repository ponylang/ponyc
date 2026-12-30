// use "debug"
use "collections"

use @ast_blank[Pointer[_AST] val](id: TokenId)

use @ast_checkflag[I32](ast: Pointer[None] tag, flag: U32)
use @ast_id[TokenId](ast: Pointer[_AST] box)
use @ast_source[NullablePointer[_Source]](ast: Pointer[_AST] box)
use @ast_line[USize](ast: Pointer[_AST] box)
use @ast_pos[USize](ast: Pointer[_AST] box)
use @ast_len[USize](ast: Pointer[_AST] box)
use @ast_has_scope[Bool](ast: Pointer[_AST] box)
use @ast_get_symtab[Pointer[_Symtab]](ast: Pointer[_AST] box)

use @ast_free[None](ast: Pointer[_AST] tag)
// only free the AST if it has no parent
use @ast_free_unattached[None](ast: Pointer[_AST])
// only for string or id
use @ast_name[Pointer[U8] val](ast: Pointer[_AST] box)
use @ast_name_len[USize](ast: Pointer[_AST] box)
use @ast_nice_name[Pointer[U8] val](ast: Pointer[_AST] box)
use @ast_type[Pointer[_AST] val](ast: Pointer[_AST] box)
use @ast_print_type_to[None](buffer: _PrintBuf, type': Pointer[_AST] box)
use @printbuf_new[_PrintBuf]()
use @printbuf_free[None](buffer: _PrintBuf)
use @ast_print[None](ast: Pointer[_AST] box, width: USize)
// mark the given AST as having its own scope
// use @ast_scope[None](ast: _AST ref)
use @ast_get[Pointer[_AST] val](
  ast: Pointer[_AST] box,
  name: Pointer[U8] tag)

use @ast_parent[Pointer[_AST] val](ast: Pointer[_AST] box)
use @ast_child[Pointer[_AST] val](ast: Pointer[_AST] box)
use @ast_childlast[Pointer[_AST] val](ast: Pointer[_AST] box)
use @ast_sibling[Pointer[_AST] val](ast: Pointer[_AST] box)
use @ast_previous[Pointer[_AST] val](ast: Pointer[_AST] box)
use @ast_childidx[Pointer[_AST] val](ast: Pointer[_AST] box, idx: USize)
use @ast_childcount[USize](ast: Pointer[_AST] box)
use @ast_data[Pointer[None]](ast: Pointer[_AST] box)
use @ast_index[USize](ast: Pointer[_AST] box)
use @ast_has_annotation[Bool](
  ast: Pointer[_AST] box,
  name: Pointer[U8] tag,
  strtab: Pointer[_StrTable] tag)
use @ast_get_print_to[Pointer[U8] val](
  ast: Pointer[_AST] box,
  buffer: Pointer[U8] tag)
use @ast_is_type_field_init[Bool](ast: Pointer[_AST] box)
use @type_modifier_text[Pointer[U8] val](type': Pointer[_AST] box, index: USize)
use @typeparam_explicit_cap[TokenId](typeparamref: Pointer[_AST] box)
use @lexer_print[Pointer[U8] val](id: TokenId)


primitive _AST

struct _PrintBuf
  """
  printbuf_t in libponyc: `offset` characters at `m`.
  """
  var m: Pointer[U8] val = recover val Pointer[U8] end
  var size: USize = 0
  var offset: USize = 0

class val AST is (Stringable & Hashable & Equatable[AST box])
  """
  Generic AST node for ponyc programs.

  Wraps the C-type `*ast_t`.
  """
  let raw: Pointer[_AST] val
  // Interned-string table of the compilation this node belongs to. Needed to
  // intern query names (for ast_get / has_annotation) into the same table the
  // AST was built with, so pointer-identity lookups match. Travels with the
  // node through navigation. Must stay valid as long as this AST is used. The
  // owning Program frees the table in its _final.
  let strtab: Pointer[_StrTable] tag

  new val create(ast': Pointer[_AST] val, strtab': Pointer[_StrTable] tag) =>
    raw = ast'
    strtab = strtab'

  fun box id(): TokenId =>
    @ast_id(raw)

  fun sibling_idx(): USize =>
    """
    number of previous siblings.
    """
    @ast_index(raw)

  fun box line(): USize =>
    @ast_line(raw)

  fun box pos(): USize =>
    @ast_pos(raw)

  fun box token_len(): USize =>
    """
    Source-text byte length of this node's token, as recorded by the
    lexer. Zero for parser-created nodes that have no source text. For a string
    that the compiler joined from several with a `+`, this is the length from
    its position to the end of the last one. It can leave out the first one. See
    `end_pos`.
    """
    @ast_len(raw)

  fun box position(): Position =>
    Position(line(), pos())

  fun box data[T](): Pointer[T] =>
    """
    Access the data pointer, which can be anything and isn't typed
    in any way in the `ast_t` struct, #yolo!

    ### DANGER

    Take great care to only load stuff with this method when you know
    that the current node actually contains a `T`.
    """
    @ast_data[Pointer[T]](raw)

  fun box sibling(): (AST | None) =>
    let sibl = @ast_sibling(raw)
    if sibl.is_null() then
      None
    else
      AST(sibl, strtab)
    end

  fun box prev(): (AST | None) =>
    let p = @ast_previous(raw)
    if p.is_null() then
      None
    else
      AST(p, strtab)
    end

  fun box first_sibling(): (AST | None) =>
    """
    Could return this node
    """
    try
      (parent() as AST).child()
    end

  fun box child(): ( AST | None ) =>
    let c = @ast_child(raw)
    if c.is_null() then
      None
    else
      AST(c, strtab)
    end

  fun box last_child(): (AST | None ) =>
    let lc = @ast_childlast(raw)
    if lc.is_null() then
      None
    else
      AST(lc, strtab)
    end

  fun box apply(child_idx: USize): AST ? =>
    """
    Get the child with `child_idx`, starting from 0.
    """
    let ci = @ast_childidx(raw, child_idx)
    if ci.is_null() then
      error
    else
      AST(ci, strtab)
    end

  fun box parent(): (AST | None) =>
    let p = @ast_parent(raw)
    if p.is_null() then
      None
    else
      AST(p, strtab)
    end

  fun box num_parents(): USize =>
    """
    Count the number of ancestors above this node.
    """
    var parents = USize(0)
    var p: (AST | None) = parent()
    while p isnt None do
      parents = parents + 1
      try
        p = (p as AST).parent()
      else
        break
      end
    end
    parents

  fun box token_value(): (String | None) =>
    """
    only works for TK_ID and TK_STRING
    uses @ast_name internally
    """
    if (id() == TokenIds.tk_id()) or (id() == TokenIds.tk_string()) then
      let ptr = @ast_name(raw)
      let len = @ast_name_len(raw)
      recover val String.copy_cpointer(ptr, len) end
    end

  fun box has_annotation(name: String): Bool =>
    """
    Returns true if this AST node has the given annotation.
    Used for checking `\nodoc\` and similar annotations.
    """
    @ast_has_annotation(raw, name.cstring(), strtab)

  fun box _method_written_in_trait(): Bool =>
    """
    Whether this node is a method a type inherited from a trait or interface,
    written there and not in the type that holds it: its body, or, if it has no
    body or an ambiguous one, its signature.
    """
    match id()
    | TokenIds.tk_fun() | TokenIds.tk_be() | TokenIds.tk_new() =>
      let donor = @ast_data[Pointer[_AST] val](raw)
      if donor.is_null() then return false end

      try
        // A method in a group of guarded specializations is one level deeper.
        var members = parent() as AST
        if members.id() == TokenIds.tk_methodgroup() then
          members = members.parent() as AST
        end
        let entity = members.parent() as AST
        if donor.usize() == entity.raw.usize() then return false end

        let donor_id = AST(donor, strtab).id()
        (donor_id == TokenIds.tk_trait()) or
          (donor_id == TokenIds.tk_interface())
      else
        false
      end
    else
      false
    end

  fun box is_inherited_code(): Bool =>
    """
    Returns true if this node is a method a type gets from a trait or interface
    it provides, and that is written there: its body, or, if it has no body or
    an ambiguous one, its signature. It is checked in the trait or interface
    where it is written. The method gets the checked body or signature only when
    compiling goes past the expr pass, to `PassFlow` or later, and the passes
    before it reported no errors.
    With a limit of `PassExpr`, the method has no body in a class, actor,
    primitive or struct, and an unchecked copy of its signature and any body
    in a trait or interface; with an earlier limit, it may have no body or an
    unchecked one.
    The nodes below it return false. `AST.visit` and `PositionIndex` skip such a
    node and everything below it; its text is visited in the trait or interface
    where it is written.
    """
    has_annotation("ponyint_provided") or _method_written_in_trait()

  fun box get_print(): String val =>
    """
    Returns the "print" representation of this AST node's token.
    For keywords, returns the keyword string (e.g., "class", "iso").
    For literals, returns the literal value.
    For ephemeral/aliased tokens, returns "^" or "!".
    """
    // TOKEN_PRINT_SIZE
    let buffer = Array[U8] .> undefined(64)
    let text = @ast_get_print_to(raw, buffer.cpointer())
    recover val String.copy_cstring(text) end

  fun box nice_name(): String val =>
    """
    Returns a human-readable name for a TK_ID node. Use this rather than
    `token_value()` to show a name to a user: the compiler gives some IDs
    generated names, such as the names of the types it makes for object
    literals and lambdas, some of those types' type parameters, the
    parameters of methods it adds, such as a primitive's `eq`, the fields
    that hold the bound arguments of a partial application, its parameters
    that the receiver's methods name differently, and some fields and
    parameters that an actor object literal makes for the variables, or
    fields of them, that its field initialisers use.
    """
    recover val String.copy_cstring(@ast_nice_name(raw)) end

  fun box children(): Iterator[AST] =>
    // see ponyc/src/libponyc/ast/parser.c for the REORDER instructions
    match id()
    | TokenIds.tk_actor() | TokenIds.tk_class()
    | TokenIds.tk_struct() | TokenIds.tk_primitive()
    | TokenIds.tk_interface() | TokenIds.tk_trait()
    | TokenIds.tk_type() =>
      _ASTReorderedChildIter(this, [5; 2; 0; 1; 3; 6; 4])
    | TokenIds.tk_fun() | TokenIds.tk_new() | TokenIds.tk_be() =>
      _ASTReorderedChildIter(this, [0; 1; 2; 3; 4; 5; 6; 8; 7])
    | TokenIds.tk_ifdef() =>
      _ASTReorderedChildIter(this, [0; 3; 1; 2])
    else
      _ASTChildIter(this)
    end

  fun box num_children(): USize =>
    @ast_childcount(raw)

  fun box is_leaf(): Bool =>
    """
    Returns `true` for AST nodes that don't have children.
    """
    @ast_child(raw).is_null()

  fun box has_scope(): Bool =>
    @ast_has_scope(raw)

  fun box _source(): NullablePointer[_Source] =>
    @ast_source(raw)

  fun box source_file(): (String val | None) =>
    """
    Returns the absolute path of the AST node as string
    or None if the AST has no source_file attached.
    """
    let source' = _source()
    if not source'.is_none() then
      let ptr = @source_file(source')
      if not ptr.is_null() then
        recover val String.copy_cstring(ptr) end
      end
    end

  fun box source_contents(): (String box | None) =>
    """
    Returns the text of the source that this node came from, or `None` if it has
    none. The text is in the compiler's memory. It's only valid while the
    `Program` that owns the node is, so clone it to keep it longer.
    """
    let source' = _source()
    if not source'.is_none() then
      String.from_cpointer(@source_text(source'), @source_text_len(source'))
    end

  fun ast_type(): (AST | None) =>
    """
    Get the type of the current AST.
    Returns `None` if the node has no type.
    """
    let t = @ast_type(raw)
    if t.is_null() then
      None
    else
      AST(t, strtab)
    end

  fun ast_type_string(): (String | None) =>
    """
    Get the type from this AST node and convert it to a String.
    Return `None` if the node has no type.
    """
    try
      (ast_type() as AST)._print_type()
    end

  fun box type_string(): (String | None) =>
    """
    Prints this AST node representing a type. e.g. obtained with `ast_type()`
    """
    _print_type()

  fun box _print_type(): String =>
    let buffer = @printbuf_new()
    @ast_print_type_to(buffer, raw)
    let text = buffer.m
    let size = buffer.offset
    let result = recover val String.copy_cpointer(text, size) end
    @printbuf_free(buffer)
    result

  fun box explicit_capability(): (String | None) =>
    """
    Returns the capability of a reference to a type parameter
    (`TK_TYPEPARAMREF`) if the type parameter's constraint doesn't already give
    it that one. With `[T: Any #any]`, it returns `"val"` for `T val` and `None`
    for `T`. With `[T: Any val]`, it returns `None` for both, because they're
    the same type.

    A `^` or `!` isn't included. Outside of the body of a type alias, the
    compiler has already applied a `!` after a capability, so `T iso!` is a
    `T tag` and gives `"tag"`. With `[T: Any iso]`, a `T tag` is the same type
    as `T!`, so it gives `None`.

    The program must be compiled to at least `PassTraits`.

    Returns `None` for any other node.
    """
    if id() != TokenIds.tk_typeparamref() then return None end
    let cap = @typeparam_explicit_cap(raw)
    if cap == TokenIds.tk_none() then return None end
    recover val String.copy_cstring(@lexer_print(cap)) end

  fun box viewpoint_modifiers(): Array[String] val =>
    """
    Returns the modifiers that apply to a viewpoint type (`TK_ARROW`) as a
    whole, in the order they apply. For the type that the compiler prints as
    `((A->B)!)^`, it returns `["!"; "^"]`. The compiler prints each modifier
    after its own pair of parentheses. You can't write such a type in Pony
    source.

    A modifier is `^`, `!`, or the word `unaliased`, which has no symbol. It
    does the opposite of `!`: it makes an `iso!` an `iso`, and an `iso` an
    `iso^`. The compiler prints a space in front of it, as in
    `(A->B) unaliased`.

    Returns an empty array for any other node. The `^` in `A->B^` belongs to
    `B`, so it isn't included.
    """
    if id() != TokenIds.tk_arrow() then return [] end
    let arrow = raw
    recover val
      let modifiers = Array[String]
      while true do
        let text = @type_modifier_text(arrow, modifiers.size())
        if text.is_null() then break end
        modifiers.push(recover val String.copy_cstring(text) end)
      end
      modifiers
    end

  fun box infix_node(): Bool =>
    """
    at infix nodes children can actually come before the actual AST node
    in the source
    """
    match id()
    | TokenIds.tk_uniontype()
    | TokenIds.tk_isecttype()
    | TokenIds.tk_tupletype()
    | TokenIds.tk_arrow()
    | TokenIds.tk_tuple()
    | TokenIds.tk_dot()
    | TokenIds.tk_funref()  // function call
    | TokenIds.tk_beref()  // behavior call
    | TokenIds.tk_newref() // constructor call
    | TokenIds.tk_fletref() // field access `a.b`
    | TokenIds.tk_tilde()
    | TokenIds.tk_chain()
    | TokenIds.tk_qualify()
    | TokenIds.tk_call()
    | TokenIds.tk_as()
    | TokenIds.tk_is()
    | TokenIds.tk_isnt()
    | TokenIds.tk_assign()
    => true
    else
      false
    end

  fun get(name: String box): (AST | None) =>
    """
    Returns the nearest definition that the compiler finds for `name` from this
    node, or `None`. It looks in the scope of this node and in those around it.

    In a field initialiser that the compiler copied into a constructor, it
    doesn't find the names that the constructor declares. See
    `is_type_field_init`. The scope of the program has the paths of packages,
    and it's searched only if this node is the program.

    To search only the scope of this node, use `find_in_scope`.
    """
    match StringTab._find(strtab, name)
    | let interned_name: String =>
      let ptr = @ast_get(raw, interned_name.cpointer())
      if not ptr.is_null() then AST(ptr, strtab) end
    end

  // TODO: reason about the proper return type cap
  fun box symbol_table(): (SymbolTable | None) =>
    """
    Get the symbol table representing this nodes lexical scope.
    """
    let ptr = @ast_get_symtab(raw)
    if ptr.is_null() then
      None
    else
      SymbolTable.from_pointer(ptr, strtab)
    end

  fun box find_in_scope(name: String box): (AST | None) =>
    """
    Search the scope of this node for an element with `name`.
    """
    try
      let scope = this.symbol_table() as SymbolTable
      let interned_name = StringTab._find(strtab, name) as String
      scope(interned_name)
    end

  fun find_node(
    predicate: {(AST box): Bool},
    stop_if: {(AST box): Bool} = {(ast: AST box): Bool => false })
    : (AST box | None)
  =>
    """
    Find the first node in this AST that satisfies the given `predicate`.
    Stop searching further, once the `stop_if` predicate returns true.
    """
    let visitor = _ASTFindNodeVisitor(predicate, stop_if)
    visit(visitor)
    visitor.node()

  fun debug(with_source_file: Bool = false): String val =>
    """
    Create a printable debug representation of the current node.
    """
    let value =
      match \exhaustive\ token_value()
      | let s: String val =>
        " " + match id()
              | TokenIds.tk_string() => "\"" + s + "\""
              else
                s
              end
      | None => ""
      end
    let source_file' =
      if with_source_file then
        match source_file()
        | let sf: String val => " " + sf
        else
          ""
        end
      else
        ""
      end
    TokenIds.string(id()) + value +
      " @ " + line().string() +
      ":" + pos().string() + source_file'

  fun string(): String =>
    """
    Just a quick string method, actually using [debug](#debug), to make AST
    Stringable.
    """
    debug()

  fun visit(visitor: ASTVisitor ref): VisitResult =>
    """
    Visit all child nodes of this node, not this node itself. Skips nodes for
    which `is_inherited_code()` is true (their text is visited in the trait or
    interface where it is written), the arguments that a call omits, except for
    `= __loc` (the text of the default argument is visited in the parameter),
    and the default values that the compiler gives the parameters of a partial
    application's lambda for such arguments. Also skips the synthetic bindings
    and wrapper assignments generated when lowering object literal fields and
    lambda captures (the anonymous type holds the declared
    `TK_FLET`/`TK_FVAR`/`TK_EMBED` nodes, and user-authored initialiser
    expressions are still visited), the subject and the right side that the
    compiler makes for an `iftype` when it expands a type alias in it, but not
    the written ones, the name of the `eq` that a `match` calls on a value in a
    pattern, a viewpoint's context, which holds copies of types written
    elsewhere, and `TokenIds.tk_dispatchthis()` and
    `TokenIds.tk_dispatchthis_kept()` nodes, which hold receiver types that the
    compiler computes.

    Skips a node that is from another file than its parent, with everything
    below it. The exception is a `TK_METHODGROUP`: it can have the position of a
    method in another file and hold versions of the method that are written in
    the file of its parent. The visitor gets those versions, but not the group.
    To find every group of a type, look at the members of the type.
    """
    _visit_children(visitor, source_file())

  fun _visit_children(
    visitor: ASTVisitor ref,
    source': (String val | None))
    : VisitResult
  =>
    """
    Visit the child nodes like `visit`, but compare their file with `source'`.
    For a `TK_METHODGROUP` from another file, that isn't the file of the group.
    """
    // skip nodes not being set i.e. TK_NONE
    let filter_none: Bool =
      match id()
      // these nodes have some optional ast fields that just confuse the hell
      // out of us
      | TokenIds.tk_call() | TokenIds.tk_typeref()
      | TokenIds.tk_use()
      | TokenIds.tk_actor() | TokenIds.tk_class()
      | TokenIds.tk_struct() // entities
      | TokenIds.tk_trait() | TokenIds.tk_interface()
      | TokenIds.tk_type() // entities
      | TokenIds.tk_new() | TokenIds.tk_fun()
      | TokenIds.tk_be() // method constructs
      | TokenIds.tk_fvar() | TokenIds.tk_flet() | TokenIds.tk_embed() // fields
      | TokenIds.tk_nominal() | TokenIds.tk_typealiasref() // types
      | TokenIds.tk_param()
      => true
      else
        false
      end
    for child' in children() do
      if child'._from_same_source(source') and
        not child'.is_inherited_code() and
        not child'._is_omitted_argument() and
        not child'._is_synthetic_literal_field_node() and
        not child'._is_expanded_iftype_side() and
        not child'._is_pattern_eq()
      then
        if filter_none and (child'.id() == TokenIds.tk_none()) then
          // filtered out
          None
        elseif (child'.id() == TokenIds.tk_viewctx()) or
          (child'.id() == TokenIds.tk_dispatchthis()) or
          (child'.id() == TokenIds.tk_dispatchthis_kept())
        then
          // copies of types that are visited where they are written
          None
        elseif _is_literal_field_wrapper_assign(child') then
          if child'.visit(visitor) is Stop then
            return Stop
          end
        else
          // Debug("Visiting: " + child'.debug(true))
          if visitor.visit(child') is Stop then
            return Stop
          end

          if child'.visit(visitor) is Stop then
            return Stop
          end

          if visitor.leave(child') is Stop then
            return Stop
          end
        end
      elseif child'.id() == TokenIds.tk_methodgroup() then
        if child'._visit_children(visitor, source') is Stop then
          return Stop
        end
      end
    end
    Continue

  fun box is_type_field_init(): Bool =>
    """
    Whether this node is the `TK_SEQ` that the compiler puts around a copy of a
    field's initialiser in a constructor. Every constructor of the type has a
    copy. The parents of this node are nodes of the constructor, but the
    initialiser isn't written there and can't use the constructor's parameters
    or type parameters.

    Returns `false` for the nodes of the initialiser, which are inside the
    `TK_SEQ`. To find out if a node is in a copy, go up through its parents.
    Also returns `false` for the fields of an object literal that isn't an
    actor, because their initialisers run where the literal is written.

    The parent of the `TK_SEQ` is an assignment to the field. This is `false`
    for the assignment and for the field on its left side.
    """
    @ast_is_type_field_init(raw)

  fun literal_field_def(): (AST | None) =>
    """
    For a synthetic local binding created when lowering an object literal field
    or lambda capture, returns the backing field declaration (`TK_FLET`,
    `TK_FVAR`, or `TK_EMBED`) on the anonymous type. Returns `None` for other
    nodes.
    """
    match id()
    | TokenIds.tk_let() | TokenIds.tk_var() =>
      // Matches `LITERAL_FIELD_BINDING_ANNOTATION` in
      // `src/libponyc/expr/lambda.h` and `ast_data(local_decl)` in
      // `lower_literal_fields` (`src/libponyc/expr/lambda.c`); if either
      // drifts, this method always returns `None`.
      if has_annotation("ponyint_literal_field_binding") then
        let ptr = @ast_data[Pointer[_AST] val](raw)
        if not ptr.is_null() then
          return AST(ptr, strtab)
        end
      end
    end
    None

  fun _is_literal_fields_seq(): Bool =>
    // Matches `LITERAL_FIELDS_ANNOTATION` in `src/libponyc/expr/lambda.h`;
    // if this string drifts, this method always returns false.
    has_annotation("ponyint_literal_fields")

  fun _is_literal_field_wrapper_assign(child': AST box): Bool =>
    (child'.id() == TokenIds.tk_assign()) and _is_literal_fields_seq()

  fun _is_omitted_argument(): Bool =>
    """
    Whether this node stands for an argument that a call omits: a copy of the
    default argument, or a `TK_OMITTEDARG` if the method that runs evaluates its
    own. Also returns `true` for a `TK_SEQ` with a `TK_OMITTEDARG` in it, the
    default value of a parameter of a partial application's lambda. Returns
    `false` for `= __loc`.
    """
    (id() == TokenIds.tk_omittedarg()) or
      // Matches `is_passed_on_default` in `src/libponyc/expr/call.c`.
      ((id() == TokenIds.tk_seq()) and
        try this(0)?.id() == TokenIds.tk_omittedarg() else false end) or
      // Matches `COPIED_DEFAULT_ANNOTATION` in `src/libponyc/pass/traits.h`.
      has_annotation("ponyint_copied_default")

  fun _is_inferred_local_type(): Bool =>
    """
    Whether this node is the type of a local variable that has no type in the
    source.
    """
    match parent()
    | let local: AST if
      (local.id() == TokenIds.tk_let()) or (local.id() == TokenIds.tk_var())
    =>
      // Matches `AST_FLAG_INFERRED_TYPE` in `src/libponyc/ast/ast.h`. If the
      // value differs, `PositionIndex` finds such a type and not the code at
      // its position.
      (sibling_idx() == 1) and (@ast_checkflag(local.raw, 0x400000) != 0)
    else
      false
    end

  fun _is_added_assign(): Bool =>
    """
    Whether the compiler made this assignment. It has the position of its left
    side then. One in the source is at its `=`.
    """
    try
      (id() == TokenIds.tk_assign()) and (position() == this(0)?.position())
    else
      false
    end

  fun _is_added_dispose(): Bool =>
    """
    Whether this is the call of `dispose` that the compiler adds for a variable
    of a `with`. All of it has the position of the variable. A call in the
    source is at its `(`, and the one for `x~dispose()` has a receiver that the
    compiler made.
    """
    try
      let method = this(0)?
      let receiver = method(0)?
      (id() == TokenIds.tk_call()) and
        (position() == receiver.position()) and
        ((method(1)?.token_value() as String) == "dispose") and
        (receiver.id() == TokenIds.tk_letref()) and
        (not receiver(0)?._is_added_name())
    else
      false
    end

  fun _is_added_name(): Bool =>
    """
    Whether this is the name of a local variable that the compiler made. It has
    a `$`, which a name in the source can't have.

    For `x as T`, the compiler makes a capture and consumes it, all at the
    position of `T`. An array literal has a variable at the `[`.
    """
    try (token_value() as String).at("$") else false end

  fun _is_synthetic_literal_field_node(): Bool =>
    // Matches `LITERAL_FIELD_BINDING_ANNOTATION` in
    // `src/libponyc/expr/lambda.h`; if this string drifts, this method always
    // returns false.
    has_annotation("ponyint_literal_field_binding")

  fun _is_expanded_iftype_side(): Bool =>
    // When the compiler expands a type alias in a condition or a guard, it
    // replaces the subject, or the subject and the right side. The written
    // subject, and then the written right side, are additional children at the
    // end. The narrowed type parameters are the child before those. Their
    // constraints have copies of the right side.
    match parent()
    | let parent': AST =>
      let written: USize =
        match parent'.id()
        | TokenIds.tk_iftype() => 4
        | TokenIds.tk_iftypeguard() => 3
        else
          return false
        end
      let index = sibling_idx()
      let written_side =
        if index < 2 then
          written + index
        elseif index == (written - 1) then
          written + 1
        else
          return false
        end
      try parent'(written_side)?; true else false end
    else
      false
    end

  fun _is_pattern_eq(): Bool =>
    // The compiler adds the name after the pattern, the guard and the body.
    match parent()
    | let parent': AST =>
      (parent'.id() == TokenIds.tk_case()) and (sibling_idx() == 3)
    else
      false
    end

  fun _is_as_match(): Bool =>
    // Matches `SYNTHETIC_AS_MATCH_ANNOTATION` in
    // `src/libponyc/expr/operator.h`.
    has_annotation("ponyint_synthetic_as_match")

  fun _is_as_error(): Bool =>
    // Matches `SYNTHETIC_AS_ERROR_ANNOTATION` in
    // `src/libponyc/expr/operator.h`.
    has_annotation("ponyint_synthetic_as_error")

  fun _from_same_source(source': (String val | None)): Bool =>
    match (source', this.source_file())
    | (let s1: String val, let s2: String val) =>
      s1 == s2
    else
      true
    end

  fun is_abstract(): Bool =>
    """
    Returns true if this `AST` node does not directly correspond to some
    characters in the source code.
    """
    match id()
    | TokenIds.tk_none()
    | TokenIds.tk_program()
    | TokenIds.tk_module()
    | TokenIds.tk_file()
    | TokenIds.tk_members()
    // | TokenIds.tk_fvar() // points to the var keyword
    // | TokenIds.tk_flet() // points to the let keyword
    | TokenIds.tk_dontcare()
    | TokenIds.tk_ffidecl()
    | TokenIds.tk_fficall()
    | TokenIds.tk_provides()
    // the pipe symbol in types
    // | TokenIds.tk_uniontype()
    // the ampersand symbol in types
    // | TokenIds.tk_isecttype()
    // the opening paren
    // | TokenIds.tk_tupletype()
    | TokenIds.tk_nominal()
    | TokenIds.tk_thistype()
    | TokenIds.tk_dispatchthis()
    | TokenIds.tk_dispatchthis_kept()
    | TokenIds.tk_funtype()
    | TokenIds.tk_lambdatype()
    | TokenIds.tk_barelambdatype()
    | TokenIds.tk_dontcaretype()
    | TokenIds.tk_infertype()
    | TokenIds.tk_errortype()
    | TokenIds.tk_literal()
    | TokenIds.tk_literalbranch()
    | TokenIds.tk_operatorliteral()
    | TokenIds.tk_typeparams()
    | TokenIds.tk_typeparam()
    | TokenIds.tk_valueformalparam()
    | TokenIds.tk_params()
    | TokenIds.tk_param()
    | TokenIds.tk_typeargs()
    | TokenIds.tk_valueformalarg()
    | TokenIds.tk_positionalargs()
    | TokenIds.tk_namedargs()
    | TokenIds.tk_namedarg()
    | TokenIds.tk_updatearg()
    | TokenIds.tk_lambdacaptures()
    | TokenIds.tk_lambdacapture()
    | TokenIds.tk_lambda()
    | TokenIds.tk_barelambda()
    | TokenIds.tk_seq()
    | TokenIds.tk_qualify()
    // | TokenIds.tk_call()
    | TokenIds.tk_tuple()
    | TokenIds.tk_array()
    | TokenIds.tk_cases()
    | TokenIds.tk_case()
    | TokenIds.tk_try_no_check()
    | TokenIds.tk_reference()
    | TokenIds.tk_moduleref()
    | TokenIds.tk_typeref()
    | TokenIds.tk_typealiasref()
    | TokenIds.tk_typeparamref()
    // those correspond to the member access dot
    // | TokenIds.tk_newref()
    // | TokenIds.tk_newberef()
    // | TokenIds.tk_beref()
    // | TokenIds.tk_funref()
    // those correspond to the member access dot
    // | TokenIds.tk_fvarref()
    // | TokenIds.tk_fletref()
    // | TokenIds.tk_tupleelemref()
    // | TokenIds.tk_embedref()
    | TokenIds.tk_varref()
    | TokenIds.tk_letref()
    | TokenIds.tk_paramref()
    | TokenIds.tk_dontcareref()
    // those take the place of the symbols
    // | TokenIds.tk_newapp()
    // | TokenIds.tk_beapp()
    // | TokenIds.tk_funapp()
    // | TokenIds.tk_bechain()
    // | TokenIds.tk_funchain()
    | TokenIds.tk_annotation()
    | TokenIds.tk_disposing_block()
    // recorded capability change, an arrow's record of `!`/`^` steps, or call
    // argument order, not source text
    | TokenIds.tk_capentry()
    | TokenIds.tk_viewmods()
    | TokenIds.tk_argorder()
    | TokenIds.tk_argindex()
    | TokenIds.tk_newline() => true
    else
      false
    end

  fun end_pos(): (Position | None) =>
    """
    Return the position of the last character of this node's own token, without
    its children, or None if it isn't known. The compiler makes one string of
    `"a" + "b"`, with the position of the last `+`. If `x` is a `String`, it
    also makes one of the two in `x + "a" + "b"`, with the position of `"a"`. In
    both cases, this is the position of the last quote of `"b"`.

    The variable of a `for` or a `with` is a declaration without a keyword. For
    that, this is the position of the last character of its name.
    """
    match id()
    | TokenIds.tk_let() | TokenIds.tk_var() | TokenIds.tk_fvar() =>
      try
        let name = this(0)?
        if name.position() == position() then return name.end_pos() end
      end
    end

    let l = line()
    let col = pos()
    try
      match id()
      // symbols
      // 3 character symbols
      | TokenIds.tk_ellipsis()
      | TokenIds.tk_lshift_tilde()
      | TokenIds.tk_rshift_tilde()
      | TokenIds.tk_eq_tilde() | TokenIds.tk_ne_tilde()
      | TokenIds.tk_le_tilde() | TokenIds.tk_ge_tilde()
      | TokenIds.tk_lt_tilde() | TokenIds.tk_gt_tilde()
      | TokenIds.tk_mod_tilde()
      => Position(l, col + 2)
      // 2 character symbols
      | TokenIds.tk_arrow() | TokenIds.tk_dblarrow()
      | TokenIds.tk_plus_tilde() | TokenIds.tk_minus_tilde()
      | TokenIds.tk_multiply_tilde() | TokenIds.tk_divide_tilde()
      | TokenIds.tk_rem_tilde() | TokenIds.tk_lshift() | TokenIds.tk_rshift()
      | TokenIds.tk_eq() | TokenIds.tk_ne()
      | TokenIds.tk_le() | TokenIds.tk_ge()
      | TokenIds.tk_chain() | TokenIds.tk_funchain()
      | TokenIds.tk_subtype()
      | TokenIds.tk_at_lbrace() | TokenIds.tk_mod()
      | TokenIds.tk_minus_tilde_new()
      => Position(l, col + 1)
      // 1 character symbols
      | TokenIds.tk_backslash()
      | TokenIds.tk_lbrace() | TokenIds.tk_rbrace()
      | TokenIds.tk_lparen() | TokenIds.tk_rparen()
      | TokenIds.tk_lsquare() | TokenIds.tk_rsquare()
      | TokenIds.tk_comma() | TokenIds.tk_dot() | TokenIds.tk_tilde()
      | TokenIds.tk_colon() | TokenIds.tk_semi() | TokenIds.tk_assign()
      | TokenIds.tk_plus() | TokenIds.tk_minus() | TokenIds.tk_multiply()
      | TokenIds.tk_divide() | TokenIds.tk_rem() | TokenIds.tk_at()
      | TokenIds.tk_lt() | TokenIds.tk_gt()
      | TokenIds.tk_pipe() | TokenIds.tk_isecttype()
      | TokenIds.tk_ephemeral() | TokenIds.tk_aliased()
      | TokenIds.tk_question()
      | TokenIds.tk_unary_minus() | TokenIds.tk_constant()
      | TokenIds.tk_minus_new()
      => Position(l, col)
      // Keywords
      // 2 character keywords
      | TokenIds.tk_as() | TokenIds.tk_is() | TokenIds.tk_be()
      | TokenIds.tk_if() | TokenIds.tk_in() | TokenIds.tk_do()
      | TokenIds.tk_or()
      => Position(l, col + 1)
      // 3 character keywords
      | TokenIds.tk_use() | TokenIds.tk_var()
      | TokenIds.tk_let() | TokenIds.tk_fvar()
      | TokenIds.tk_flet()
      | TokenIds.tk_new() | TokenIds.tk_fun()
      | TokenIds.tk_iso() | TokenIds.tk_trn()
      | TokenIds.tk_ref() | TokenIds.tk_val()
      | TokenIds.tk_box() | TokenIds.tk_tag()
      | TokenIds.tk_end() | TokenIds.tk_for() | TokenIds.tk_try()
      | TokenIds.tk_not() | TokenIds.tk_and() | TokenIds.tk_xor()
      => Position(l, col + 2)
      // 4 character keywords
      | TokenIds.tk_type() | TokenIds.tk_isnt() | TokenIds.tk_this()
      | TokenIds.tk_then() | TokenIds.tk_else() | TokenIds.tk_with()
      | TokenIds.tk_true() | TokenIds.tk_false()
      | TokenIds.tk_cap_any()
      => Position(l, col + 3)
      // 5 character keywords
      | TokenIds.tk_trait() | TokenIds.tk_struct()
      | TokenIds.tk_class() | TokenIds.tk_actor()
      | TokenIds.tk_embed() | TokenIds.tk_break()
      | TokenIds.tk_ifdef() | TokenIds.tk_while()
      | TokenIds.tk_until() | TokenIds.tk_where()
      | TokenIds.tk_location()
      | TokenIds.tk_cap_read() | TokenIds.tk_cap_send()
      | TokenIds.tk_cap_any_star()
      => Position(l, col + 4)
      | TokenIds.tk_match() =>
        if _is_as_match() then
          Position(l, col + 1)
        else
          Position(l, col + 4)
        end
      | TokenIds.tk_error() =>
        if _is_as_error() then
          Position(l, col)
        else
          Position(l, col + 4)
        end
      // 6 character keywords
      | TokenIds.tk_object() | TokenIds.tk_return()
      | TokenIds.tk_iftype() | TokenIds.tk_elseif()
      | TokenIds.tk_repeat()
      | TokenIds.tk_cap_share() | TokenIds.tk_cap_alias()
      | TokenIds.tk_cap_send_star()
      => Position(l, col + 5)
      // 7 character keywords
      | TokenIds.tk_consume() | TokenIds.tk_recover()
      => Position(l, col + 6)
      // 8 character keywords
      | TokenIds.tk_continue() | TokenIds.tk_digestof()
      => Position(l, col + 7)
      // 9 character keywords
      | TokenIds.tk_interface() | TokenIds.tk_primitive()
      | TokenIds.tk_address()
      => Position(l, col + 8)
      // 13 character keywords
      | TokenIds.tk_compile_error()
      => Position(l, col + 12)
      | TokenIds.tk_id() =>
        // A generated name isn't in the source. The nice name is, when the
        // ID replaces an identifier the program wrote.
        let size = nice_name().size()
        return Position(l, col + (if size > 0 then size - 1 else 0 end))
      | TokenIds.tk_string() =>
        _token_end_position(this, token_len())
      | TokenIds.tk_int() =>
        // check the source to get the width of the int
        let src  = source_contents() as String box
        var start_offset: USize =
          if l == 1 then
            col - 1
          else
            let line_idx = src.find("\n" where nth = l - 2)?
            line_idx.usize() + col
          end
        // Debug("INT start offset: " + start_offset.string())
        let end_offset = _Num.int(src, start_offset)
        Position(l, col + (end_offset - start_offset))
      | TokenIds.tk_float() =>
        // float parsing
        let src = source_contents() as String box
        let start_offset: USize =
          if l == 1 then
            col - 1
          else
            let line_idx = src.find("\n" where nth = l - 2)?
            line_idx.usize() + col
          end
        let end_offset = _Num.float(src, start_offset)
        let end_col = col + (end_offset - start_offset)
        // Debug("[FLOAT] " + end_col.string())
        Position(l, end_col)
      end
    end

  fun span(): (Position, Position) =>
    """
    Return the start and end position of this AST node.
    """
    // try to handle some quick special cases of AST nodes we know the width of
    match end_pos()
    | let end_position: Position =>
      return (position(), end_position)
    end

    // for the generic cases use our good ole visitor
    let visitor =
      object is ASTVisitor
        var max_pos: Position = Position.min()
        var min_pos: Position = Position.max()

        fun ref visit(ast: AST box): VisitResult =>
          // Skip metadata nodes: a recorded capability change carries the
          // position of the expression that made it (which can lie outside its
          // enclosing type), and an arrow's record of `!`/`^` steps and
          // argument-order nodes are not source tokens.
          if (ast.id() == TokenIds.tk_capentry()) or
            (ast.id() == TokenIds.tk_viewmods()) or
            (ast.id() == TokenIds.tk_argorder()) or
            (ast.id() == TokenIds.tk_argindex())
          then
            return Continue
          end
          let cur_min = ast.position()
          let cur_max =
            match \exhaustive\ ast.end_pos()
            | let pos: Position => pos
            | None => cur_min
            end
          if cur_max > max_pos then
            max_pos = cur_max
          end
          if cur_min < min_pos then
            min_pos = cur_min
          end
          Continue

        fun ref leave(ast: AST box): VisitResult =>
          Continue

        fun max(): Position => max_pos
        fun min(): Position => min_pos
      end
    visit(visitor)
    (visitor.min(), visitor.max())

  fun box source_span(): (Position, Position) =>
    """
    Like `span()` but walks all children including TK_NONE, so closing
    delimiters whose positions are carried by placeholder children are
    included. Uses token length for accurate end positions.

    Uses a stack-based walk instead of the visitor pattern to avoid
    the TK_NONE filtering in `visit()`.
    """
    var min_pos = Position.max()
    var max_pos = Position.min()
    let stack = Array[AST box]
    stack.push(this)
    while stack.size() > 0 do
      try
        let node = stack.pop()?
        let cur_pos = node.position()
        let tlen = node.token_len()
        let cur_end =
          if tlen > 0 then
            _token_end_position(node, tlen)
          else
            cur_pos
          end
        if cur_end > max_pos then
          max_pos = cur_end
        end
        if cur_pos < min_pos then
          min_pos = cur_pos
        end
        for child' in node.children() do
          stack.push(child')
        end
      end
    end
    (min_pos, max_pos)

  fun box _token_end_position(node: AST box, tlen: USize): Position =>
    """
    Compute the end position of a token that spans `tlen` bytes.
    Scans the source text to handle multi-line tokens correctly.
    Falls back to single-line arithmetic when source is unavailable.
    A token that the compiler made has no text. It ends where it starts.
    """
    if tlen == 0 then return node.position() end
    try
      let src = (node.source_contents() as String box)
      let start_line = node.line()
      let start_col = node.pos()

      // Find byte offset of token start
      var offset: USize = 0
      if start_line > 1 then
        var lines_left = start_line - 1
        while (offset < src.size()) and (lines_left > 0) do
          if src(offset)? == '\n' then
            lines_left = lines_left - 1
          end
          offset = offset + 1
        end
      end
      offset = offset + (start_col - 1)

      // Scan tlen bytes to find end line/col
      let end_byte = (offset + tlen) - 1
      var cur_line = start_line
      var line_start = offset - (start_col - 1)
      var i = offset
      while i <= end_byte do
        if (i < src.size()) and (src(i)? == '\n') then
          cur_line = cur_line + 1
          line_start = i + 1
        end
        i = i + 1
      end
      Position(cur_line, (end_byte - line_start) + 1)
    else
      Position(node.line(), (node.pos() + tlen) - 1)
    end

  fun box definitions(): Array[AST] =>
    """
    Return the definitions of the current node,
    if applicable. Usually there is only one,
    but it is possible to have multiple in some cases.
    """
    DefinitionResolver.resolve(this)

  fun box hash(): USize =>
    """
    We use the actual pointer address for hashing
    """
    raw.usize()

  fun box eq(other: box->AST box): Bool =>
    """
    Equality uses pointer equality of the underlying AST pointer.
    """
    this.raw == other.raw

class _ASTFindNodeVisitor
  let _predicate: {(AST box): Bool}
  let _stop_if: {(AST box): Bool}
  var _node: (AST box | None) = None

  new create(
    predicate': {(AST box): Bool},
    stop_if': {(AST box): Bool}
  ) =>
    _predicate = predicate'
    _stop_if = stop_if'

  fun ref visit(ast: AST box): VisitResult =>
    if _predicate(ast) then
      // Debug("found node " + ast.debug())
      _node = ast
      Stop
    else
      if _stop_if(ast) then
        Stop
      else
        Continue
      end
    end

  fun ref leave(ast: AST box): VisitResult => Continue

  fun box node(): (AST box | None) => _node

class _ASTReorderedChildIter is Iterator[AST]
  """
  Iterator through the direct children of a parent AST,
  that has been reordered by the parser.
  We want to visit it in the order it appeared in the source,
  so we need to re-reorder it.
  """
  let _parent: AST box
  let _indices: Array[USize] box
  var _current: USize

  new ref create(ast: AST box, indices: Array[USize] box) =>
    _parent = ast
    _indices = indices
    _current = 0

  fun ref has_next(): Bool =>
    _current < _indices.size()

  fun ref next(): AST ? =>
    let idx = _indices(_current = _current + 1)?
    _parent(idx)?

class _ASTChildIter is Iterator[AST]
  """
  Iterator through the direct children of a parent AST.
  """
  var _child: (AST | None)

  new ref create(ast: AST box) =>
    _child = ast.child()

  fun ref has_next(): Bool =>
    _child isnt None

  fun ref next(): AST ? =>
    let child = _child as AST
    _child = child.sibling()
    child
