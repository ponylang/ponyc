use "pony_test"
use doc = ".."

class \nodoc\ _TestInheritedMethodTypeParamNames is UnitTest
  """
  A generic method inherited from a trait is documented with the type
  parameter names written in the trait.
  """
  fun name(): String => "InheritedMethod/type-param-names"

  fun apply(h: TestHelper) =>
    let source =
      "trait Mapper\n" +
      "  fun map[R: Any val](r: R): R => r\n" +
      "class Holder[R: Any val] is Mapper\n"
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let holder = _FindDocs.entity(docs, "Holder")?
      let map = _FindDocs.function(holder, "map")?
      h.assert_eq[USize](1, map.type_params.size())
      h.assert_eq[String]("R", map.type_params(0)?.name)
      match map.params(0)?.param_type
      | let r: doc.DocTypeParamRef => h.assert_eq[String]("R", r.name)
      else
        h.fail("parameter type is not a type parameter reference")
      end
    else
      h.fail("extraction failed")
    end

class \nodoc\ _TestInheritedMethodNodoc is UnitTest
  """
  A trait's `\nodoc\` method is missing from the trait's documentation, but is
  in the documentation of a type that inherits it.
  """
  fun name(): String => "InheritedMethod/nodoc"

  fun apply(h: TestHelper) =>
    let source =
      "trait Hidden\n" +
      "  fun \\nodoc\\ single(): U8 => 1\n" +
      "  fun \\nodoc\\ grouped[A: Any val](): U8 => 1\n" +
      "  fun \\nodoc\\ grouped[A: Any val](): U8 iftype A <: U8 => 2\n" +
      "  fun shown(): U8 => 1\n" +
      "class Inherits is Hidden\n"
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let hidden = _FindDocs.entity(docs, "Hidden")?
      let inherits = _FindDocs.entity(docs, "Inherits")?
      h.assert_eq[USize](0, _FindDocs.count(hidden, "single"))
      h.assert_eq[USize](0, _FindDocs.count(hidden, "grouped"))
      h.assert_eq[USize](1, _FindDocs.count(hidden, "shown"))
      h.assert_eq[USize](1, _FindDocs.count(inherits, "single"))
      h.assert_eq[USize](2, _FindDocs.count(inherits, "grouped"))
      h.assert_eq[USize](1, _FindDocs.count(inherits, "shown"))
    else
      h.fail("extraction failed")
    end

class \nodoc\ _TestInheritedMethodLeftNestedArrow is UnitTest
  """
  The left side of an inherited viewpoint is parenthesized when it is itself a
  viewpoint. The trait uses `V^` because `V->T` would give `A->(B->C)` here.
  """
  fun name(): String => "InheritedMethod/left-nested-arrow"

  fun apply(h: TestHelper) =>
    let source =
      "trait Viewer[V: Any #any, T: Any #read]\n" +
      "  fun view(x: V^->T) => None\n" +
      "class Holder[A: Any #read, B: Any iso, C: Any #read]\n" +
      "  is Viewer[A->B, C]\n"
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let holder = _FindDocs.entity(docs, "Holder")?
      let view = _FindDocs.function(holder, "view")?
      h.assert_eq[String](
        "(A->B^)->C",
        doc.TypeRenderer.render(
          view.params(0)?.param_type, None, false, false))
    else
      h.fail("extraction failed")
    end

class \nodoc\ _TestInheritedMethodWholeArrowModifiers is UnitTest
  """
  A `^` or `!` on a trait's type parameter applies to the whole viewpoint when
  the type argument is a viewpoint.
  """
  fun name(): String => "InheritedMethod/whole-arrow-modifiers"

  fun apply(h: TestHelper) =>
    let source =
      "trait Viewer[V: Any #any]\n" +
      "  fun plain(x: V) => None\n" +
      "  fun alias(x: V!) => None\n" +
      "  fun ephemeral(): V^ ? => error\n" +
      "  fun view(x: V!->String ref) => None\n" +
      "class Holder[A: Any trn, B: Any #read] is Viewer[A->B]\n"
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let holder = _FindDocs.entity(docs, "Holder")?
      let types =
        [ as (String, (doc.DocType | None)):
          ("A->B", _FindDocs.function(holder, "plain")?.params(0)?.param_type)
          ( "(A->B)!",
            _FindDocs.function(holder, "alias")?.params(0)?.param_type)
          ("(A->B)^", _FindDocs.function(holder, "ephemeral")?.return_type)
          ( "((A->B)!)->String ref",
            _FindDocs.function(holder, "view")?.params(0)?.param_type) ]
      for (expected, found) in types.values() do
        match found
        | let t: doc.DocType =>
          h.assert_eq[String](
            expected, doc.TypeRenderer.render(t, None, false, false))
        else
          h.fail("no type where " + expected + " was expected")
        end
      end
    else
      h.fail("extraction failed")
    end

primitive \nodoc\ _FindDocs
  fun entity(docs: doc.DocProgram, name: String): doc.DocEntity ? =>
    for m in docs.modules.values() do
      for e in m.public_types.values() do
        if e.name == name then return e end
      end
    end
    error

  fun function(entity': doc.DocEntity, name: String): doc.DocMethod ? =>
    for f in entity'.public_functions.values() do
      if f.name == name then return f end
    end
    error

  fun count(entity': doc.DocEntity, name: String): USize =>
    var n: USize = 0
    for f in entity'.public_functions.values() do
      if f.name == name then n = n + 1 end
    end
    n
