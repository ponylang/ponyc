use "files"
use json = "json"
use "pony_test"
use doc = ".."

class \nodoc\ _TestStarlight is UnitTest
  fun name(): String => "Starlight/project"

  fun apply(h: TestHelper) ? =>
    let apple = _InfoTestHelper.entity("Apple", "fruit-Apple", doc.EntityClass)
    let hidden = _InfoTestHelper.entity("_Pear", "fruit-_Pear", doc.EntityClass)
    let content =
      "\nclass Apple\n  \"\"\"\n  ```pony\n  Apple\n  ```\n  \"\"\"\n"
    let source = doc.DocSourceFile("fruit", "a", "_apple.pony", content)
    let fruit =
      doc.DocModule(
        "a: \"fruit\"",
        "fruit",
        "See [Apple](fruit-Apple.md).",
        recover val [apple] end,
        recover val [hidden] end,
        recover val [source] end)
    let program = doc.DocProgram("fruit", recover val [fruit] end)
    let output = FilePath.mkdtemp(FileAuth(h.env.root), "starlight")?
    try
      doc.StarlightBackend.generate(program, output, true)?
      let root = output.join(program.name + "-starlight")?
      let pages = root.join("src")?.join("content")?.join("docs")?
      let site = _InfoTestHelper.read_file(root, "site.json")?
      let config = json.JSONParser.parse(site) as json.JSONObject
      h.assert_eq[String](program.name, config("title")? as String)
      h.assert_true(site.contains("fruit-_Pear"))
      h.assert_true(site.contains("fruit-Apple"))
      h.assert_true(site.contains("fruit--index"))
      h.assert_true(site.contains("src/fruit/_apple"))
      let page = _InfoTestHelper.read_file(pages, "fruit--index.md")?
      h.assert_true(page.contains("See [Apple](fruit-Apple.md)."))
      h.assert_true(page.contains("[class _Pear](fruit-_Pear.md)"))
      let file = _InfoTestHelper.read_file(pages, "src/fruit/_apple.md")?
      h.assert_true(file.contains("pagefind: false"))
      h.assert_true(file.contains("````pony source\n" + content + "\n````"))
      doc.StarlightBackend.generate(program, output, false)?
      let public_site = _InfoTestHelper.read_file(root, "site.json")?
      h.assert_false(public_site.contains("fruit-_Pear"))
      let index = _InfoTestHelper.read_file(pages, "fruit--index.md")?
      h.assert_false(index.contains("_Pear"))
    then
      h.assert_true(output.remove())
    end

class \nodoc\ _TestStarlightPrivateMembers is UnitTest
  fun name(): String => "Starlight/private-members"

  fun apply(h: TestHelper) ? =>
    let program =
      _DefaultValueTestHelper._compile(
        h,
        "actor Apple\n" +
        "  new _make() => None\n" +
        "  be _grow() => None\n" +
        "  fun _weight(): U8 => 1\n")?
    let docs = doc.Extractor(program, true)
    let output = FilePath.mkdtemp(FileAuth(h.env.root), "starlight")?
    try
      let root = output.join(docs.name + "-starlight")?
      let pages = root.join("src")?.join("content")?.join("docs")?
      let filename: String = _FindDocs.entity(docs, "Apple")?.tqfn + ".md"
      for private' in [true; false].values() do
        doc.StarlightBackend.generate(docs, output, private')?
        let page = _InfoTestHelper.read_file(pages, filename)?
        for member in ["_make"; "_grow"; "_weight"].values() do
          h.assert_eq[Bool](private', page.contains(member), member)
        end
      end
    then
      h.assert_true(output.remove())
    end

class \nodoc\ _TestStarlightWriteFailure is UnitTest
  fun name(): String => "Starlight/write-failure"

  fun apply(h: TestHelper) ? =>
    let program = doc.DocProgram("fruit", recover val Array[doc.DocModule] end)
    let output = FilePath.mkdtemp(FileAuth(h.env.root), "starlight")?
    try
      let root = output.join("fruit-starlight")?
      h.assert_true(root.join("site.json")?.mkdir())
      h.assert_error(
        {()? => doc.StarlightBackend.generate(program, output, false)? })
    then
      h.assert_true(output.remove())
    end
