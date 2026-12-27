use "files"
use "pony_test"
use doc = ".."

class \nodoc\ _TestSourceLinks is UnitTest
  """
  Every source link in the documentation is to a page that exists. Apple gets
  `ne` from Equatable, which is in the builtin package.
  """
  fun name(): String => "SourceLinks/pages-exist"

  fun apply(h: TestHelper) ? =>
    let program =
      _DefaultValueTestHelper._compile(
        h,
        "class Apple is Equatable[Apple]\n" +
        "  let weight: U8 = 1\n" +
        "  fun eq(that: Apple box): Bool => this is that\n")?
    let docs = doc.Extractor(program, false)
    let output = FilePath.mkdtemp(FileAuth(h.env.root), "pony-doc-links")?
    try
      doc.MkDocsBackend.generate(docs, output, false)?
      let pages = output.join(docs.name + "-docs")?.join("docs")?
      var links: USize = 0
      for file in (Directory(pages)?.entries()?).values() do
        if Path.ext(file) != "md" then continue end
        for link in _links(_InfoTestHelper.read_file(pages, file)?).values() do
          links = links + 1
          h.assert_true(pages.join(link)?.exists(), file + ": " + link)
        end
      end
      // The builtin package alone has far more.
      h.assert_true(links > 100, "only " + links.string() + " links")

      let apple: String = _FindDocs.entity(docs, "Apple")?.tqfn + ".md"
      var builtin: USize = 0
      var own: USize = 0
      for link in _links(_InfoTestHelper.read_file(pages, apple)?).values() do
        if link == "src/builtin/compare.md" then builtin = builtin + 1 end
        if link.contains("/test.md") then own = own + 1 end
      end
      h.assert_eq[USize](1, builtin)
      // Apple, create, weight, and eq.
      h.assert_eq[USize](4, own)
    then
      output.remove()
    end

  fun _links(content: String): Array[String] =>
    """
    The path in each source link, without the line.
    """
    let start = "[[Source]]("
    let links = Array[String]
    var i: ISize = 0
    try
      while true do
        let from = content.find(start, i)? + start.size().isize()
        i = content.find("#", from)?
        links.push(content.substring(from, i))
      end
    end
    links

class \nodoc\ _TestSourceLinkWithoutPage is UnitTest
  """
  A file has no page if none of its types is documented. A method that a type
  inherits from there has no source link.
  """
  fun name(): String => "SourceLinks/no-page"

  fun apply(h: TestHelper) ? =>
    let own = _method("own", "/fruit/apple.pony", 7)
    let inherited = _method("inherited", "/fruit/_hidden.pony", 9)
    let entity =
      _InfoTestHelper.entity(
        "Apple", "fruit-Apple", doc.EntityClass
        where methods = recover val [own; inherited] end)
    let source =
      doc.DocSourceFile("fruit", "/fruit/apple.pony", "apple.pony", "")
    let fruit =
      doc.DocModule(
        "fruit",
        "fruit",
        None,
        recover val [entity] end,
        recover val Array[doc.DocEntity] end,
        recover val [source] end)
    let program = doc.DocProgram("fruit", recover val [fruit] end)

    let output = FilePath.mkdtemp(FileAuth(h.env.root), "pony-doc-no-page")?
    try
      doc.MkDocsBackend.generate(program, output, false)?
      let pages = output.join("fruit-docs")?.join("docs")?
      let apple = _InfoTestHelper.read_file(pages, "fruit-Apple.md")?
      h.assert_true(
        apple.contains(
          "### own\n<span class=\"source-link\">" +
          "[[Source]](src/fruit/apple.md#L-0-7)</span>"),
        apple)
      h.assert_true(apple.contains("### inherited\n\n"), apple)
      h.assert_false(apple.contains("_hidden"), apple)
    then
      output.remove()
    end

  fun _method(name': String, file: String, line: USize): doc.DocMethod =>
    let none =
      doc.DocNominal(
        "None",
        "builtin-None",
        recover val Array[doc.DocType] end,
        None,
        None,
        false,
        false)
    doc.DocMethod(
      doc.MethodFunction,
      name',
      "box",
      recover val Array[doc.DocTypeParam] end,
      recover val Array[doc.DocParam] end,
      none,
      false,
      None,
      doc.DocSourceLocation(file, line))
