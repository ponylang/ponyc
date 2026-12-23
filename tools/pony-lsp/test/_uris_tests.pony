use "pony_test"
use ".."

primitive \nodoc\ _URITests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_URIToPathTest)
    test(_URIToPathNoSchemeTest)
    test(_URIToPathDecodeTest)
    test(_URIFilePathTest)
    test(_URIPonyFileTest)
    test(_URIFromPathTest)
    test(_URIFromPathEncodeTest)
    test(_URIFromPathAlreadyURITest)
    test(_URIRoundTripTest)
    test(_URIRoundTripPropertyTest)

class \nodoc\ iso _URIToPathTest is UnitTest
  fun name(): String => "uris/to_path"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](
        "D:/foo/bar.pony",
        Uris.to_path("file:///D:/foo/bar.pony"))
      h.assert_eq[String](
        "/foo/bar.pony",
        Uris.to_path("file:///foo/bar.pony"))
      h.assert_eq[String](
        "/",
        Uris.to_path("file:///"))
    else
      h.assert_eq[String]("/foo/bar.pony", Uris.to_path("file:///foo/bar.pony"))
    end

class \nodoc\ iso _URIToPathNoSchemeTest is UnitTest
  """
  A string without a scheme is returned without decoding: a path is bytes, so a
  '%' in one is part of a filename. On Windows, backslashes are normalized
  to `/`.
  """
  fun name(): String => "uris/to_path/no_scheme"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](
        "C:/foo/bar.pony",
        Uris.to_path("C:\\foo\\bar.pony"))
      h.assert_eq[String](
        "C:/foo/bar.pony",
        Uris.to_path("C:/foo/bar.pony"))
      h.assert_eq[String](
        "C:/foo/50%20off.pony",
        Uris.to_path("C:\\foo\\50%20off.pony"))
    else
      h.assert_eq[String](
        "/foo/bar.pony",
        Uris.to_path("/foo/bar.pony"))
      h.assert_eq[String](
        "/foo/50%20off.pony",
        Uris.to_path("/foo/50%20off.pony"))
    end

class \nodoc\ iso _URIToPathDecodeTest is UnitTest
  """
  Clients percent-encode the URIs they send. VS Code and emacs lsp-mode also
  encode the drive colon, so decoding has to run before the drive-letter check.
  """
  fun name(): String => "uris/to_path/decode"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](
        "c:/Users/sean/x.pony",
        Uris.to_path("file:///c%3A/Users/sean/x.pony"))
      h.assert_eq[String](
        "C:/project/readme.md",
        Uris.to_path("file:///C%3A/project/readme.md"))
      // Neovim emits lowercase hex.
      h.assert_eq[String](
        "c:/Users/sean/x.pony",
        Uris.to_path("file:///c%3a/Users/sean/x.pony"))
      h.assert_eq[String](
        "C:/my project/x.pony",
        Uris.to_path("file:///C:/my%20project/x.pony"))
    else
      h.assert_eq[String](
        "/home/sean/my project/x.pony",
        Uris.to_path("file:///home/sean/my%20project/x.pony"))
      h.assert_eq[String](
        "/home/sean/café/x.pony",
        Uris.to_path("file:///home/sean/caf%C3%A9/x.pony"))
      // Neovim emits lowercase hex.
      h.assert_eq[String](
        "/home/sean/café/x.pony",
        Uris.to_path("file:///home/sean/caf%c3%a9/x.pony"))
      h.assert_eq[String](
        "/a/100%.pony",
        Uris.to_path("file:///a/100%25.pony"))
      h.assert_eq[String](
        "/a/c#1.pony",
        Uris.to_path("file:///a/c%231.pony"))
      h.assert_eq[String](
        "/a/%ZZ.pony",
        Uris.to_path("file:///a/%ZZ.pony"))
    end

class \nodoc\ iso _URIFilePathTest is UnitTest
  """
  Only a URI or path of a local file has a file path. `to_path` returns any
  other URI unchanged, so that no file is found for it.
  """
  fun name(): String => "uris/file_path"

  fun apply(h: TestHelper) =>
    let local =
      ifdef windows then
        [ as (String, String):
          ("file:///C:/a b", "C:/a b")
          ("file:///C:/a%20b", "C:/a b")
          ("file:///c%3A/a", "c:/a")
          ("file:/C:/a%20b", "C:/a b")
          ("file://localhost/C:/a%20b", "C:/a b")
          ("file://localhost/c%3A/a", "c:/a")
          ("FILE:///C:/a", "C:/a")
          ("file://C:/a%20b", "C:/a b")
          ("file://c%3A/a", "c:/a")
          ("file://C:\\a\\b.pony", "C:\\a\\b.pony")
          ("file://C:\\a/b.pony", "C:\\a/b.pony")
          ("file://C%3A%5Ca%5Cb.pony", "C:\\a\\b.pony")
          ("file://\\\\pc\\share\\b.pony", "\\\\pc\\share\\b.pony")
          ("C:\\a\\50%20off", "C:/a/50%20off")
          ("C:/a", "C:/a") ]
      else
        [ as (String, String):
          ("file:///a b", "/a b")
          ("file:///a%20b", "/a b")
          ("file:/a%20b", "/a b")
          ("file://localhost/a%20b", "/a b")
          ("file://LocalHost/a", "/a")
          ("FILE:///a", "/a")
          ("file:///", "/")
          ("/a/50%20off", "/a/50%20off")
          ("/a/b:c", "/a/b:c") ]
      end
    for (uri, path) in local.values() do
      match \exhaustive\ Uris.file_path(uri)
      | let found: String => h.assert_eq[String](path, found, uri)
      | None => h.fail("no path for " + uri)
      end
      h.assert_eq[String](path, Uris.to_path(uri), uri)
    end

    for uri in
      [ "untitled:Untitled-1"
        "git:/a/b.pony?%7B%22ref%22%3A%22~%22%7D"
        "diff:///a/b.pony"
        "vscode-vfs://github/a/b"
        "file://server/share/b.pony"
        "file://pc/share/b.pony"
        "file://a:80/b.pony"
        "file://localhost"
        "file:b.pony"
        "file:"
        "a/b.pony"
        "" ].values()
    do
      h.assert_true(Uris.file_path(uri) is None, uri)
      h.assert_eq[String](uri, Uris.to_path(uri))
    end
    ifdef not windows then
      h.assert_true(Uris.file_path("file://C:/a") is None)
    end

class \nodoc\ iso _URIPonyFileTest is UnitTest
  fun name(): String => "uris/is_pony_file"

  fun apply(h: TestHelper) =>
    let root = ifdef windows then "/C:/p/" else "/p/" end
    for name' in
      ["a.pony"; "a%2Epony"; "a.b.pony"; "new%20file.pony"].values()
    do
      h.assert_true(Uris.is_pony_file("file://" + root + name'), name')
      h.assert_true(Uris.is_pony_file("file:" + root + name'), name')
    end
    for name' in
      [ "corral.json"; "README.md"; "pony"; "a.pony.orig"; "a.PONY"
        ".a.pony"; "a.pony/b"; "a.pony/" ].values()
    do
      h.assert_false(Uris.is_pony_file("file://" + root + name'), name')
    end
    for uri in
      [ "untitled:a.pony"; "git:/p/a.pony"; "diff:///p/a.pony"
        "file://server/p/a.pony"; "a.pony" ].values()
    do
      h.assert_false(Uris.is_pony_file(uri), uri)
    end

class \nodoc\ iso _URIFromPathTest is UnitTest
  fun name(): String => "uris/from_path"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](
        "file:///D:/foo/bar.pony",
        Uris.from_path("D:/foo/bar.pony"))
    else
      h.assert_eq[String](
        "file:///foo/bar.pony",
        Uris.from_path("/foo/bar.pony"))
    end

class \nodoc\ iso _URIFromPathEncodeTest is UnitTest
  """
  A raw space is not a legal URI at all, and a raw '#' would be read back as
  the start of a fragment, naming a different file.
  """
  fun name(): String => "uris/from_path/encode"

  fun apply(h: TestHelper) =>
    ifdef windows then
      h.assert_eq[String](
        "file:///C:/my%20project/x.pony",
        Uris.from_path("C:/my project/x.pony"))
      h.assert_eq[String](
        "file:///C:/a/100%25.pony",
        Uris.from_path("C:/a/100%.pony"))
    else
      h.assert_eq[String](
        "file:///home/sean/my%20project/x.pony",
        Uris.from_path("/home/sean/my project/x.pony"))
      h.assert_eq[String](
        "file:///home/sean/caf%C3%A9/x.pony",
        Uris.from_path("/home/sean/café/x.pony"))
      h.assert_eq[String](
        "file:///a/100%25.pony",
        Uris.from_path("/a/100%.pony"))
      h.assert_eq[String](
        "file:///a/c%231.pony",
        Uris.from_path("/a/c#1.pony"))
      // pchar stays literal, so these keep the spelling clients already send.
      h.assert_eq[String](
        "file:///a/b,c+d.pony",
        Uris.from_path("/a/b,c+d.pony"))
    end

class \nodoc\ iso _URIFromPathAlreadyURITest is UnitTest
  """
  A string that is already a URI passes through, escapes and all, rather than
  having its '%' encoded a second time.
  """
  fun name(): String => "uris/from_path/already_uri"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](
      "file:///foo/bar.pony",
      Uris.from_path("file:///foo/bar.pony"))
    h.assert_eq[String](
      "file:///a%20b.pony",
      Uris.from_path("file:///a%20b.pony"))

class \nodoc\ iso _URIRoundTripTest is UnitTest
  """
  A path that is turned into a URI and back has to be unchanged.
  A file named "50%20off.pony" comes back as "50 off.pony" if the encode side
  does not escape '%'.
  """
  fun name(): String => "uris/round_trip"

  fun apply(h: TestHelper) =>
    let cases =
      ifdef windows then
        [ "C:/a/my project/x.pony"; "C:/a/100%.pony"
          "C:/a/50%20off.pony"; "C:/a/café.pony"; "C:/a/c#1.pony" ]
      else
        [ "/a/my project/x.pony"; "/a/100%.pony"; "/a/50%20off.pony"
          "/a/café.pony"; "/a/c#1.pony"; "/a/b,c+d.pony" ]
      end
    for path in cases.values() do
      h.assert_eq[String](
        path,
        Uris.to_path(Uris.from_path(path)),
        "round trip of " + path)
    end

class \nodoc\ iso _URIRoundTripPropertyTest is UnitTest
  """
  to_path undoes from_path for any single-segment absolute path.

  '/' is removed from the generated segment on both platforms: on either
  platform a segment holding "://" makes from_path treat the path as a URI
  already. Windows needs the drive letter, since from_path only produces a
  round-trippable URI for a drive-letter path.
  """
  fun name(): String => "uris/round_trip/property"

  fun apply(h: TestHelper) ? =>
    h.for_all[String](
      recover val
        Generators.ascii(where from = 0, to = 30, range = ASCIIPrintable)
      end)(
      {(segment: String, ph: PropertyHelper) =>
        let cleaned = segment.clone()
        cleaned.remove("/")
        let safe: String val = consume cleaned
        let path: String val =
          ifdef windows then
            "C:/tmp/" + safe
          else
            "/tmp/" + safe
          end
        ph.assert_eq[String](path, Uris.to_path(Uris.from_path(path)))
      })?
