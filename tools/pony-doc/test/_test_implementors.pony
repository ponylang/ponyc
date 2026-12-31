use "files"
use "pony_test"
use doc = ".."
use ast = "pony_compiler"

class \nodoc\ _TestImplementors is UnitTest
  fun name(): String => "Extractor/known-implementors"

  fun apply(h: TestHelper) ? =>
    let source =
      "trait Fruit\nprimitive _Apple is Fruit\n" +
      "interface Get[A]\n  fun pick(): A\n" +
      "interface Ripe\n  fun pick(): U32\n  fun ripe(): Bool\n" +
      "class Pear\n  fun pick(): U32 => 1\n"
    let shared = _DefaultValueTestHelper._compile(h, source)?
    let old = doc.Extractor(shared, true)
    let fruit = _FindDocs.entity(old, "Fruit")?
    h.assert_eq[USize](0, old.implementors(fruit.tqfn).size())

    let dir = FilePath.mkdtemp(FileAuth(h.env.root), "fruit")?
    try
      let path = dir.join("fruit.pony")?
      with file = File(path) do h.assert_true(file.write(source)) end
      let paths = [_DefaultValueTestHelper._get_ponypath(h.env.vars)]
      let docs = doc.Extractor.compile(dir, true, paths) as doc.DocProgram
      let key = _FindDocs.entity(docs, "Fruit")?.tqfn
      h.assert_eq[USize](0, docs.implementors("missing").size())
      h.assert_eq[USize](1, docs.implementors(key).size())
      h.assert_eq[String]("_Apple", docs.implementors(key)(0)?.name)

      let get = _FindDocs.entity(docs, "Get")?
      let matches = docs.implementors(get.tqfn)
      h.assert_eq[USize](2, matches.size())
      h.assert_eq[String]("Pear", matches(0)?.name)
      h.assert_eq[String]("Ripe", matches(1)?.name)

      let site = dir.join(docs.name + "-starlight")?
      let pages = site.join("src")?.join("content")?.join("docs")?
      for private' in [true; false].values() do
        doc.StarlightBackend.generate(docs, dir, private')?
        doc.MkDocsBackend.generate(docs, dir, private')?
        let mkdocs = dir.join(docs.name + "-docs")?.join("docs")?
        for backend in [pages; mkdocs].values() do
          let page = _InfoTestHelper.read_file(backend, key + ".md")?
          h.assert_eq[Bool](private', page.contains("Known implementors"))
          h.assert_eq[Bool](private', page.contains("_Apple"))
        end

        doc.InfoBackend.generate(docs, dir, private')?
        let info = _InfoTestHelper.read_file(dir, docs.name + ".info")?
        let start = info.find("Node: " + key + ",")?
        let node = info.substring(start, info.find("\x1F", start)?)
        h.assert_eq[Bool](private', node.contains("Known implementors"))
        h.assert_eq[Bool](private', node.contains("_Apple"))
      end

      let public_docs =
        doc.Extractor.compile(dir, false, paths) as doc.DocProgram
      h.assert_eq[USize](0, public_docs.implementors(key).size())
      h.assert_eq[USize](2, public_docs.implementors(get.tqfn).size())

      with file = File(path) do
        h.assert_true(file.set_length(0))
        h.assert_true(file.write("invalid source"))
      end
      let errors =
        doc.Extractor.compile(dir, false, paths) as Array[ast.Error] val
      h.assert_true(errors.size() > 0)
    then
      h.assert_true(dir.remove())
    end
