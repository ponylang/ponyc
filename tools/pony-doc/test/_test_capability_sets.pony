use "pony_test"
use doc = ".."

class \nodoc\ _TestCapabilitySets is UnitTest
  """
  The capability set of a constraint is in the documentation.
  """
  fun name(): String => "Extractor/capability-sets"

  fun apply(h: TestHelper) =>
    let sets =
      ["#read"; "#send"; "#share"; "#alias"; "#any"; "#send*"; "#any*"]
    let params = Array[String]
    for (i, set) in sets.pairs() do
      params.push("P" + i.string() + ": Any " + set)
      params.push("Q" + i.string() + ": " + set)
      params.push("R" + i.string() + ": (Stringable #any & " + set + ")")
    end
    let source: String = "class Sets[" + ", ".join(params.values()) + "]\n"
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let entity = _FindDocs.entity(docs, "Sets")?
      h.assert_eq[USize](sets.size() * 3, entity.type_params.size())
      for (i, set) in sets.pairs() do
        // `[A: #any]` is `[A]`, whose constraint is the type parameter.
        let alone = if set == "#any" then "Q" + i.string() else set end
        for (offset, expected) in
          ["Any " + set; alone; "(Stringable #any & " + set + ")"].pairs()
        do
          h.assert_eq[String](
            expected,
            doc.TypeRenderer.render(
              entity.type_params((i * 3) + offset)?.constraint as doc.DocType,
              None,
              false,
              false))
        end
      end
    else
      h.fail("extraction failed")
    end

class \nodoc\ _TestEphemeralSetTypeParamRefs is UnitTest
  """
  With `#send*` or `#any*` in the constraint, the `!` and `^` of a type
  parameter are in the documentation, as they are for the other sets.
  """
  fun name(): String => "Extractor/ephemeral-set-type-param-refs"

  fun apply(h: TestHelper) =>
    for set in ["#any"; "#any*"].values() do
      let source: String =
        "class C[A: Any " + set + "]\n" +
        "  fun alias(x: A!) => None\n" +
        "  fun union(x: (A! | None)) => None\n" +
        "  fun argument(x: Array[A!]) => None\n" +
        "  fun ephemeral(x: {(): A^}) => None\n" +
        "  fun direct(): A^ ? => error\n" +
        "class D[A: Any " + set + "] is T[A!]\n" +
        "trait T[V: Any " + set + "]\n" +
        "  fun inherited(): V^ ? => error\n"
      try
        let program = _DefaultValueTestHelper._compile(h, source)?
        let docs = doc.Extractor(program, false)
        let entity = _FindDocs.entity(docs, "C")?
        for (method, expected) in
          [ as (String, String):
            ("alias", "A!")
            ("union", "(A! | None val)")
            ("argument", "Array[A!] ref")
            ("ephemeral", "{(): A^}[A] ref")
          ].values()
        do
          let param = _FindDocs.function(entity, method)?.params(0)?
          h.assert_eq[String](
            expected,
            doc.TypeRenderer.render(
              param.param_type, None, false, false),
            set + " " + method)
        end

        let direct = _FindDocs.function(entity, "direct")?.return_type
        h.assert_eq[String](
          "A^",
          doc.TypeRenderer.render(
            direct as doc.DocType, None, false, false),
          set + " direct")

        // The value that `inherited` returns was an `A!` and is consumed.
        if set == "#any*" then
          let inherited =
            _FindDocs.function(
              _FindDocs.entity(docs, "D")?, "inherited")?.return_type
          h.assert_eq[String](
            "A!^",
            doc.TypeRenderer.render(
              inherited as doc.DocType, None, false, false))
        end
      else
        h.fail("extraction failed for " + set)
      end
    end

class \nodoc\ _TestExplicitCapabilityTypeParamRefs is UnitTest
  """
  A capability on a type parameter is in the documentation, unless the
  constraint of the type parameter already gives it that one.
  """
  fun name(): String => "Extractor/explicit-capability-type-param-refs"

  fun apply(h: TestHelper) =>
    let source =
      """
      class C[A: Any #any, B: Any val]
        fun plain(x: A): B ? => error
        fun written(x: A val): A iso^ ? => error
        fun argument(x: Array[A tag]): (A box | None) ? => error
        fun view(x: this->A ref): B tag ? => error
        fun same(x: B val): A! ? => error
      """
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let entity = _FindDocs.entity(docs, "C")?
      for (method, param, result) in
        [ as (String, String, String):
          ("plain", "A", "B")
          ("written", "A val", "A iso^")
          ("argument", "Array[A tag] ref", "(A box | None val)")
          ("view", "this->A ref", "B tag")
          ("same", "B", "A!")
        ].values()
      do
        let function = _FindDocs.function(entity, method)?
        h.assert_eq[String](
          param,
          doc.TypeRenderer.render(
            function.params(0)?.param_type, None, false, false),
          method)
        h.assert_eq[String](
          result,
          doc.TypeRenderer.render(
            function.return_type as doc.DocType, None, false, false),
          method)
      end
    else
      h.fail("extraction failed")
    end

class \nodoc\ _TestLambdaTypeWithThis is UnitTest
  """
  A lambda type with `this->` is in the documentation as it is in the source,
  without what the compiler adds for the `this`. The type arguments that stay
  are for type parameters in the source.
  """
  fun name(): String => "Extractor/lambda-type-with-this"

  fun apply(h: TestHelper) =>
    let source =
      """
      class C[A]
        fun only(x: {(this->C[A])} val) => None
        fun both(x: {(this->A, A): this->A}) => None
        fun nested(x: {({(this->A)})}) => None
        fun without(x: {(A)}) => None
      """
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let entity = _FindDocs.entity(docs, "C")?
      for (method, expected) in
        [ as (String, String):
          ("only", "{(this->C[A])}[A] val")
          ("both", "{(this->A, A): this->A}[A] ref")
          ("nested", "{({(this->A)})}[A] ref")
          ("without", "{(A)}[A] ref")
        ].values()
      do
        let param = _FindDocs.function(entity, method)?.params(0)?
        h.assert_eq[String](
          expected,
          doc.TypeRenderer.render(param.param_type, None, false, false),
          method)
      end
    else
      h.fail("extraction failed")
    end

class \nodoc\ _TestCapabilitySetInMarkdown is UnitTest
  """
  Two asterisks in one heading don't make the text between them italic.
  """
  fun name(): String => "TypeRenderer/capability-set-in-markdown"

  fun apply(h: TestHelper) =>
    let any =
      doc.DocNominal(
        "Any",
        "builtin-Any",
        recover val Array[doc.DocType] end,
        "#any*",
        None,
        false,
        false)
    for (format, expected) in
      [ as ((doc.LinkFormat val | None), String):
        (doc.MkDocsLinkFormat, "[Any](builtin-Any.md) #any\\*")
        (doc.InfoLinkFormat, "*note Any: builtin-Any. #any*")
        (None, "Any #any*")
      ].values()
    do
      h.assert_eq[String](
        expected, doc.TypeRenderer.render(any, format, false, false))
    end
    let alone = doc.DocCapability("#any*")
    h.assert_eq[String](
      "#any\\*",
      doc.TypeRenderer.render(alone, doc.MkDocsLinkFormat, false, false))
    h.assert_eq[String](
      "#any*", doc.TypeRenderer.render(alone, None, false, false))

class \nodoc\ _TestBareEphemeralViewpointOrigins is UnitTest
  """
  Normalized bare `iso^` and `trn^` viewpoint origins keep their `^` in the
  extracted documentation.
  """
  fun name(): String => "Extractor/bare-ephemeral-viewpoint-origins"

  fun apply(h: TestHelper) =>
    let source =
      """
      class _Origin
      trait _Base[L: _Origin #read, A: Any #any*]
        fun view(x: L^->A) => None
      class C[A: Any #any*] is _Base[_Origin iso, A]
      class D[A: Any #any*] is _Base[_Origin trn, A]
      """
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      for (entity_name, expected) in
        [ as (String, String):
          ("C", "iso^->A")
          ("D", "trn^->A")
        ].values()
      do
        let entity = _FindDocs.entity(docs, entity_name)?
        let param = _FindDocs.function(entity, "view")?.params(0)?
        h.assert_eq[String](
          expected,
          doc.TypeRenderer.render(param.param_type, None, false, false),
          entity_name)
      end
    else
      h.fail("extraction failed")
    end
