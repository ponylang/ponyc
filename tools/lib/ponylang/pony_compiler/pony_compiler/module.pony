use @ponyint_hash_block[USize](ptr: Pointer[None] tag, size: USize)
use "collections"
// use "debug"

class val SourceFile is (Hashable & Equatable[SourceFile])
  """
  A compiled Pony file, corresponding to one source file within a module.
  """

  let ast: AST val
  let file: String val
    """Absolute path to this file"""
  let len: USize
    """length of the file contents in bytes"""
  let _hash: USize
    """
    A hash of the file contents.
    """
  // kept so the underlying AST is not lost; reaped when Program is GC'd
  let _program: Program box

  new val create(program: Program val, ast': AST) ? =>
    """
    Construct the file by extracting some metadata from the AST
    """
    _program = program
    ast = ast'
    let source = ast._source()
    if source.is_none() then error end
    file = recover val String.copy_cstring(@source_file(source)) end
    len = @source_text_len(source)
    _hash = @ponyint_hash_block(@source_text(source), len)

  fun val create_position_index(): PositionIndex val =>
    PositionIndex.create(this)

  fun box hash(): USize =>
    """
    Return a hash of the file contents.
    """
    _hash

  fun eq(that: box->SourceFile): Bool =>
    """
    Two files are considered equal if they are from the same path
    and the file contents are equal
    """
    let same_file = (this.file == that.file)
    let same_content = this._hash == that._hash
    same_file and same_content

class _SourceFileIter is Iterator[SourceFile val]
  var _file_ast: (AST val | None)
  let _program: Program val

  new ref create(program: Program val, module: Module val) =>
    _program = program
    _file_ast = module.ast.child()

  fun ref has_next(): Bool =>
    _file_ast isnt None

  fun ref next(): SourceFile val ? =>
    let file_ast = _file_ast as AST
    _file_ast = file_ast.sibling()
    SourceFile.create(_program, file_ast)?

class val PositionIndex
  """
  Index for AST nodes sorted by their position in the index.
  """
  // IMPORTANT: keep the reference to the file alive,
  // as long as we keep this class around
  let _file: SourceFile val
  let _index: Array[_Entry] box
    """
    Sorted by position
    """

  new val create(file': SourceFile val) =>
    _file = file'
    let visitor = _PositionIndexBuilder
    _build_index(_file.ast, visitor, _file.file)
    _index = visitor.index()

  fun tag _is_filter_none_parent(ast_id: TokenId): Bool =>
    """
    Should TK_NONE children of this node type be skipped during traversal?
    Matches the filter_none logic in AST.visit().
    """
    match ast_id
    | TokenIds.tk_call() | TokenIds.tk_typeref() | TokenIds.tk_use()
    | TokenIds.tk_actor() | TokenIds.tk_class() | TokenIds.tk_struct()
    | TokenIds.tk_trait() | TokenIds.tk_interface() | TokenIds.tk_type()
    | TokenIds.tk_new() | TokenIds.tk_fun() | TokenIds.tk_be()
    | TokenIds.tk_fvar() | TokenIds.tk_flet() | TokenIds.tk_embed()
    | TokenIds.tk_nominal() | TokenIds.tk_typealiasref() | TokenIds.tk_param()
    => true
    else
      false
    end

  fun tag _build_index(
    ast: AST box,
    visitor: _PositionIndexBuilder ref,
    source_file: String val)
  =>
    """
    Custom traversal for building the position index.

    AST.visit() skips a node from another file with everything below it, unless
    it's a TK_METHODGROUP. This checks each node against the file's source and
    always recurses into children. This is necessary because type alias
    reification grafts definition nodes (TK_TYPEARGS, TK_ID) that retain the
    stdlib source, so user-authored nodes appear as descendants of
    foreign-source parents. AST.visit() skips the foreign parent and never
    reaches the user's nodes underneath.

    Like AST.visit(), it skips code a type holds because it inherited it
    (AST.is_inherited_code()): that text is indexed where it is written, in
    the trait. It also skips the arguments that a call omits, except for
    `= __loc`: the text of the default argument is indexed in the parameter. It
    skips the inferred types of local variables: they'd hide the code at their
    position. It skips the subject and the right side that the compiler makes
    for an `iftype` when it expands a type alias in it. It skips the name of the
    `eq` that a `match` calls on a value in a pattern. It skips a viewpoint's
    context, which holds copies of types written elsewhere. It skips
    `TokenIds.tk_dispatchthis()` and `TokenIds.tk_dispatchthis_kept()` nodes,
    which hold receiver types that the compiler computes. And it skips
    synthetic literal-field lowering nodes and wrapper assignments while still
    indexing the user initialiser expressions underneath.
    """
    let filter_none = _is_filter_none_parent(ast.id())
    for child' in ast.children() do
      if filter_none and (child'.id() == TokenIds.tk_none()) then
        None // skip TK_NONE children of certain parent types
      elseif child'.is_inherited_code() then
        None // indexed where it is written, in the trait
      elseif child'._is_omitted_argument() then
        None // indexed where it is written, in the parameter
      elseif child'._is_inferred_local_type() then
        None // not in the source
      elseif child'._is_added_dispose() then
        None // not in the source
      elseif child'._is_as_error() then
        None // not in the source
      elseif child'._is_synthetic_literal_field_node() then
        None // anonymous type holds the real TK_FLET/TK_FVAR/TK_EMBED
      elseif child'._is_expanded_iftype_side() then
        None // the written one is another child
      elseif child'._is_pattern_eq() then
        None // not in the source
      elseif (child'.id() == TokenIds.tk_viewctx()) or
        (child'.id() == TokenIds.tk_dispatchthis()) or
        (child'.id() == TokenIds.tk_dispatchthis_kept())
      then
        None // copies of types that are indexed where they are written
      elseif (child'.id() == TokenIds.tk_typeargs()) and
        (not child'.data[None]().is_null())
      then
        None // skip inferred type arguments (non-null data on TK_TYPEARGS)
      else
        let is_init_wrapper = ast._is_literal_field_wrapper_assign(child')
        let from_file =
          match child'.source_file()
          | let sf: String val => sf == source_file
          else true
          end
        if from_file and (not is_init_wrapper) then visitor.visit(child') end
        // Always recurse regardless of source, so we reach user nodes
        // inside mixed-source subtrees
        _build_index(child', visitor, source_file)
      end
    end

  fun debug(out: OutStream) =>
    for entry in _index.values() do
      try
        out.print(entry.best()?.debug())
      end
    end

  fun find_node_at(line: USize, pos: USize): (AST box | None) =>
    let needle = _Entry.empty(line, pos)
    match \exhaustive\ _BinarySearch.apply[_Entry](needle, _index)
    | (let found_pos: USize, true) =>
      // exact match, return the first item
      try
        let entry = _index(found_pos)?
        _refine_node(entry.best()?)
      end
    | (let insert_pos: USize, false) =>
      // check the index we shall insert ourselves at
      if (insert_pos > 0) and  (_index.size() > 0) then
        try
          // check the entry before
          let entry_before = _index(insert_pos - 1)?
          for candidate in entry_before.candidates() do
            // take the first entry that contains our position
            (let start_pos, let end_pos) = candidate.span()

            // Debug("candidate: " + candidate.debug()
            // + " end_pos: " + end_pos.string())
            if (start_pos <= needle.start) and (needle.start <= end_pos) then
              // refine to a meaningful node
              return _refine_node(candidate)
            end
          end
        end
      end
    end

  fun _refine_node(node: AST box): AST box =>
    let refined = _refine_to_name(node)
    // At the `[` of an array literal, `refined` can be the `Array.create` that
    // the compiler adds. The literal is the sequence around it.
    try
      let assign = (refined.parent() as AST).parent() as AST
      if
        (refined.id() == TokenIds.tk_newref()) and
        assign._is_added_assign() and
        assign(0)?(0)?._is_added_name()
      then
        return assign.parent() as AST
      end
    end
    refined

  fun _refine_to_name(node: AST box): AST box =>
    match node.id()
    | TokenIds.tk_positionalargs() =>
      // first child is TK_SEQ, first child of which is the first param
      try (node.child() as AST box).child() end // go to first parameter
    | TokenIds.tk_none() =>
      try
        let parent' = node.parent() as AST
        match parent'.id()
        | TokenIds.tk_fun() | TokenIds.tk_be() | TokenIds.tk_new()
        | TokenIds.tk_use()
        | TokenIds.tk_nominal() | TokenIds.tk_typealiasref() =>
          return parent'
        end
      end
    | TokenIds.tk_id() =>
      match node.parent()
      | let parent': AST box =>
        match parent'.id()
        | TokenIds.tk_param()
        | TokenIds.tk_fun()
        | TokenIds.tk_be()
        | TokenIds.tk_new()
        | TokenIds.tk_funref()
        | TokenIds.tk_beref()
        | TokenIds.tk_newref()
        | TokenIds.tk_newberef()
        | TokenIds.tk_funchain()
        | TokenIds.tk_bechain()
        | TokenIds.tk_typeref()
        | TokenIds.tk_typealiasref()
        | TokenIds.tk_typeparamref()
        | TokenIds.tk_nominal()
        | TokenIds.tk_flet()
        | TokenIds.tk_fvar()
        | TokenIds.tk_embed()
        | TokenIds.tk_fletref()
        | TokenIds.tk_fvarref()
        | TokenIds.tk_embedref()
        | TokenIds.tk_varref()
        | TokenIds.tk_letref()
        | TokenIds.tk_paramref()
        | TokenIds.tk_var()
        | TokenIds.tk_let()
        | TokenIds.tk_moduleref()
        => return parent'
        // else
          // Debug("Parent unknown: "
          // + TokenIds.string(parent'.id()))
        end
      end
    | TokenIds.tk_seq() | TokenIds.tk_params() =>
      // assuming when we get a seq (a block of expressions) or params
      // we almost always want the first element
      node.child()
    | TokenIds.tk_tag()
    | TokenIds.tk_iso()
    | TokenIds.tk_trn()
    | TokenIds.tk_val()
    | TokenIds.tk_box()
    | TokenIds.tk_ref() =>
      // capabilities on types go to the type
      // capabilities on definitions go to the definition
      match node.parent()
      | let parent': AST box =>
        match parent'.id()
        | TokenIds.tk_actor() | TokenIds.tk_class() | TokenIds.tk_struct()
        | TokenIds.tk_primitive()
        | TokenIds.tk_trait()
        | TokenIds.tk_interface()
        | TokenIds.tk_nominal() | TokenIds.tk_typealiasref()
        | TokenIds.tk_new() | TokenIds.tk_fun() | TokenIds.tk_be() =>
          return parent'
        end
      end
    | TokenIds.tk_int() =>
      // special case for tuple element references where the RHS is rewritten as
      // TK_INT
      match node.parent()
      | let parent': AST box =>
        match parent'.id()
        | TokenIds.tk_tupleelemref() =>
          return parent'
        end
      end
    | TokenIds.tk_call() =>
      // simple type names are desugared to a call of the form TypeName.create()
      // with all children of the TK_CALL being at the same position
      // if we detect this case, we refine to the constructor
      match node.child()
      | let child': AST box =>
        match child'.id()
        | TokenIds.tk_newref() if node.position() == child'.position() =>
          return child'
        end
      end
    end
    node

class ref _PositionIndexBuilder is ASTVisitor
  let _index: Array[_Entry] ref

  new ref create() =>
    _index = Array[_Entry].create(128)

  fun ref visit(ast: AST box): VisitResult =>
    if not ast.is_abstract() then
      // handle special cases
      try
        match ast.id()
        | TokenIds.tk_this() =>
          // detect synthetically added `this.` prefixed to field references and
          // skip them, as they don't appear in the sources
          let par = ast.parent() as AST box
          match par.id()
          | TokenIds.tk_fvarref()
          | TokenIds.tk_fletref()
          | TokenIds.tk_embedref() =>
            let sibl = ast.sibling() as AST box
            if ast.position() == sibl.position() then
              return Continue
            end
          end
        | TokenIds.tk_assign() =>
          // At the `(` of `with (a, b) = x`, the assignment is all there is.
          if ast._is_added_assign() and (ast(0)?.id() != TokenIds.tk_tuple())
          then
            return Continue
          end
        | TokenIds.tk_iftype() | TokenIds.tk_iftypeguard() =>
          // Without a tuple, the condition of an `iftype` has the position of
          // its type parameter and would hide it.
          if ast.position() == ast(0)?.position() then return Continue end
        | TokenIds.tk_let() | TokenIds.tk_match_capture() | TokenIds.tk_letref()
        =>
          if ast(0)?._is_added_name() then return Continue end
        | TokenIds.tk_consume() =>
          if ast(1)?(0)?._is_added_name() then return Continue end
        | TokenIds.tk_id() =>
          match (ast.parent() as AST box).id()
          | TokenIds.tk_let() | TokenIds.tk_match_capture()
          | TokenIds.tk_letref()
          =>
            if ast._is_added_name() then return Continue end
          end
        | TokenIds.tk_fvarref()
        | TokenIds.tk_fletref()
        | TokenIds.tk_embedref() =>
          // exclude artificially created field access nodes,
          // added when a field is referenced without explicit `this.`
          let pos = ast.position()
          let rhs = (ast.child() as AST box).sibling() as AST box
          if rhs.position() == pos then
            return Continue
          end
        end
      end
      let entry = _Entry(ast)
      match \exhaustive\
        _BinarySearch.apply[_Entry](entry, _index)
      | (let pos: USize, true) =>
        try
          let existing = _index(pos)?
          existing.merge(entry)
        // else
          // Debug("Binarysearch found an invalid
          // existing position")
        end
      | (let pos: USize, false) =>
        try
          _index.insert(pos, entry)?
        // else
          // Debug("Binarysearch found an invalid
          // insert position")
        end
      end
    end
    Continue

  fun index(): this->Array[_Entry] =>
    _index

class ref _Entry is Comparable[_Entry]
  """
  Entry in the PositionIndex, containing possibly multiple AST nodes per
  position.
  """
  let start: Position
  let _candidates: Array[AST box] ref

  new ref create(ast: AST box) =>
    start = ast.position()
    _candidates = Array[AST box].create(1)
    _candidates.push(ast)

  new ref empty(line: USize, pos: USize) =>
    start = Position(line, pos)
    _candidates = Array[AST box].create()

  fun ref merge(other: _Entry) =>
    for oc in other._candidates.values() do
      _candidates.push(oc)
    end

  fun first(): AST box ? =>
    _candidates(0)?

  fun best(): AST box ? =>
    if start == Position(1, 1) then
      // nasty ponyc added a `use "builtin"` at the beginning
      // chose the next node
      _candidates(2)?
    elseif _candidates.size() > 1 then
      ifdef debug then
        var s = String .> append("[")
        for c in _candidates.values() do
          s.append(c.debug())
          s.append(",")
        end
        s.append("]")
        // Debug("CANDIDATES: " + s)
      end
      first()?
    else
      // first is best
      first()?
    end

  fun candidates(): Iterator[AST box] =>
    _candidates.values()

  fun eq(other: box->_Entry): Bool =>
    """
    delegated to Position
    """
    start == other.start

  fun lt(other: box->_Entry): Bool =>
    """
    delegated to Position
    """
    start < other.start
