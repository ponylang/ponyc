use "pony_test"
use doc = ".."

class \nodoc\ _TestExternal is UnitTest
  fun name(): String => "Backend/external-modes"

  fun apply(h: TestHelper) =>
    let backends: Array[doc.Backend val] =
      [doc.MkDocsBackend; doc.StarlightBackend; doc.InfoBackend]
    for backend in backends.values() do
      let capabilities = backend.capabilities()
      h.assert_true(capabilities.contains(doc.ExternalInclude))
      h.assert_true(capabilities.contains(doc.ExternalOmit))
      h.assert_eq[Bool](
        backend isnt doc.InfoBackend,
        capabilities.contains(doc.ExternalLink))
    end
