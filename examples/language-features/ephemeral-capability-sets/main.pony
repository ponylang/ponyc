class Page
  """
  Lines of text.
  """
  let _lines: Array[String] = Array[String]

  new iso create(title: String) => _lines.push(title)

  fun ref write(line: String) => _lines.push(line)

  fun text(): String => "\n".join(_lines.values())

class NewPages is Source[Page iso^]
  """
  Returns new pages, which nothing else refers to.
  """
  var _left: U32

  new create(count: U32) => _left = count

  fun has_next(): Bool => _left > 0

  fun ref next(): Page iso^ =>
    let number = _left = _left - 1
    Page("Page " + number.string())

class SamePage is Source[Page val]
  """
  Returns the same page each time.
  """
  let _page: Page val = Page("A shared page")
  var _left: U32

  new create(count: U32) => _left = count

  fun has_next(): Bool => _left > 0

  fun ref next(): Page val =>
    _left = _left - 1
    _page

actor Printer
  """
  Prints the pages that it gets.
  """
  let _out: OutStream

  new create(out: OutStream) => _out = out

  be print(page: Page val) => _out.print(page.text())

actor Main
  new create(env: Env) =>
    let printer = Printer(env.out)

    // Each page is a `Page iso`, so we can change it and then send it.
    let own = Collect[Page iso^](NewPages(2))
    try
      while own.size() > 0 do
        let page: Page iso = own.pop()?
        page.write("  Written after the page left the stack.")
        printer.print(consume page)
      end
    end

    // The same code works for a page that others can read too.
    let shared = Collect[Page val](SamePage(2))
    try printer.print(shared.pop()?) end
