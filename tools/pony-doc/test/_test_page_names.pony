use "files"
use "pony_test"
use doc = ".."

class \nodoc\ _TestPageNamesUnique is UnitTest
  """
  A name only gets a number if an earlier package would get the same files. The
  numbered name isn't one that another package has, also not a later one.
  """
  fun name(): String => "PageNames/unique"

  fun apply(h: TestHelper) =>
    h.assert_array_eq[String](
      ["main"; "a-b"; "a-b-2"; "a/b-3"; "c.d"; "c_d-2"; "e/f"],
      doc.PageNames(["main"; "a-b"; "a-b-2"; "a/b"; "c.d"; "c_d"; "e/f"]))
    h.assert_array_eq[String](
      ["a-b"; "a/b-3"; "a/b-2"],
      doc.PageNames(["a-b"; "a/b"; "a/b-2"]))

class \nodoc\ _TestPagesOfSimilarPackages is UnitTest
  """
  Two packages whose names differ only in a `/` and a `-` have pages of their
  own, with their own source, and links lead to the right ones.
  """
  fun name(): String => "PageNames/similar-packages"

  fun apply(h: TestHelper) ? =>
    let program =
      _DefaultValueTestHelper._compile(
        h,
        "use slash = \"a/b\"\n" +
        "use dash = \"a-b\"\n" +
        "primitive Uses\n" +
        "  fun of_slash(): slash.Same => slash.Same\n" +
        "  fun of_dash(): dash.Same => dash.Same\n",
        [ ("a/b", "primitive Same\n  \"\"\"\n  With a slash.\n  \"\"\"\n")
          ("a-b", "primitive Same\n  \"\"\"\n  With a dash.\n  \"\"\"\n") ])?
    let docs = doc.Extractor(program, false)
    let output = FilePath.mkdtemp(FileAuth(h.env.root), "pony-doc-pages")?
    try
      doc.MkDocsBackend.generate(docs, output, false)?
      let pages = output.join(docs.name + "-docs")?.join("docs")?
      let uses = _FindDocs.entity(docs, "Uses")?
      _check_page(h, pages, uses, "of_slash", "With a slash.")?
      _check_page(h, pages, uses, "of_dash", "With a dash.")?

      doc.StarlightBackend.generate(docs, output, false)?
      let root = output.join(docs.name + "-starlight")?
      let content = root.join("src")?.join("content")?.join("docs")?
      _check_page(h, content, uses, "of_slash", "With a slash.")?
      _check_page(h, content, uses, "of_dash", "With a dash.")?

      doc.InfoBackend.generate(docs, output, false)?
      let info = _InfoTestHelper.read_file(output, docs.name + ".info")?
      for mod in docs.modules.values() do
        let node: String = "Node: " + doc.TQFN(mod.page_name, "-index") + ","
        h.assert_eq[USize](1, info.count(node), node)
      end
    then
      h.assert_true(output.remove())
    end

  fun _check_page(
    h: TestHelper,
    pages: FilePath,
    uses: doc.DocEntity,
    method: String,
    text: String) ?
  =>
    let page =
      match _FindDocs.function(uses, method)?.return_type
      | let result: doc.DocNominal => result.tqfn
      else
        error
      end
    let content = _InfoTestHelper.read_file(pages, page + ".md")?
    h.assert_true(content.contains(text), page + ": " + text)

    let start = "[[Source]]("
    let from = content.find(start)? + start.size().isize()
    let source = content.substring(from, content.find("#", from)?)
    let source_content = _InfoTestHelper.read_file(pages, consume source)?
    h.assert_true(source_content.contains(text), "source of " + page)
