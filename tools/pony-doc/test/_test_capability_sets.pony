use "pony_test"
use doc = ".."

class \nodoc\ _TestCapabilitySets is UnitTest
  """
  The capability set of a constraint is in the documentation.
  """
  fun name(): String => "Extractor/capability-sets"

  fun apply(h: TestHelper) =>
    let sets = ["#read"; "#send"; "#share"; "#alias"; "#any"]
    let params = Array[String]
    for (i, set) in sets.pairs() do
      params.push("P" + i.string() + ": Any " + set)
    end
    let source: String = "class Sets[" + ", ".join(params.values()) + "]\n"
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let entity = _FindDocs.entity(docs, "Sets")?
      h.assert_eq[USize](sets.size(), entity.type_params.size())
      for (i, set) in sets.pairs() do
        h.assert_eq[String](
          "Any " + set,
          doc.TypeRenderer.render(
            entity.type_params(i)?.constraint as doc.DocType,
            None,
            false,
            false))
      end
    else
      h.fail("extraction failed")
    end
