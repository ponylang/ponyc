use "pony_test"
use doc = ".."

class \nodoc\ _TestSynthesizedParamName is UnitTest
  """
  A primitive's synthesized `eq` and `ne` are documented with the parameter
  name `that`.
  """
  fun name(): String => "SynthesizedParam/eq-ne-name"

  fun apply(h: TestHelper) =>
    let source = "primitive Red\n"
    try
      let program = _DefaultValueTestHelper._compile(h, source)?
      let docs = doc.Extractor(program, false)
      let red = _find_entity(docs, "Red")?
      for method in ["eq"; "ne"].values() do
        let f = _find_function(red, method)?
        h.assert_eq[USize](1, f.params.size())
        h.assert_eq[String]("that", f.params(0)?.name)
      end
    else
      h.fail("extraction failed")
    end

  fun _find_entity(docs: doc.DocProgram, entity: String): doc.DocEntity ? =>
    for m in docs.modules.values() do
      for e in m.public_types.values() do
        if e.name == entity then return e end
      end
    end
    error

  fun _find_function(entity: doc.DocEntity, method: String): doc.DocMethod ? =>
    for f in entity.public_functions.values() do
      if f.name == method then return f end
    end
    error
