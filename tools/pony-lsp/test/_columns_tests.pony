use ".."
use "pony_compiler"
use "pony_test"

primitive \nodoc\ _ColumnsTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    test(_ColumnsUnitsTest)
    test(_ColumnsBytesTest)
    test(_ColumnsPositionTest)
    test(_ColumnsInvalidTest)
    test(_ColumnsLinesTest)
    test.property(_ColumnsProperty)

class \nodoc\ iso _ColumnsUnitsTest is UnitTest
  """
  A character with two or three bytes has one code unit, and one with four bytes
  has two. After the end of a line, each column counts as one.
  """
  fun name(): String => "columns/units"

  fun apply(h: TestHelper) =>
    let source = "abc\né☺😀x\n"
    let expected =
      [ as (USize, USize, USize):
        (1, 0, 0)
        (1, 3, 3)
        (1, 6, 6)
        (2, 0, 0)
        (2, 2, 1)
        (2, 5, 2)
        (2, 9, 4)
        (2, 10, 5)
        (2, 12, 7)
        (3, 4, 4)
        (9, 4, 4) ]
    for (line, bytes, units) in expected.values() do
      h.assert_eq[USize](
        units,
        Columns.from_text(source).units(line, bytes),
        line.string() + ":" + bytes.string())
    end

class \nodoc\ iso _ColumnsBytesTest is UnitTest
  """
  A column between the two code units of a character is the start of it.
  """
  fun name(): String => "columns/bytes"

  fun apply(h: TestHelper) =>
    let source = "abc\né☺😀x\n"
    let expected =
      [ as (USize, USize, USize):
        (1, 0, 0)
        (1, 3, 3)
        (1, 6, 6)
        (2, 0, 0)
        (2, 1, 2)
        (2, 2, 5)
        (2, 3, 5)
        (2, 4, 9)
        (2, 5, 10)
        (2, 7, 12)
        (3, 4, 4)
        (9, 4, 4) ]
    for (line, units, bytes) in expected.values() do
      h.assert_eq[USize](
        bytes,
        Columns.from_text(source).bytes(line, units),
        line.string() + ":" + units.string())
    end

class \nodoc\ iso _ColumnsPositionTest is UnitTest
  """
  The compiler counts lines and columns from 1. A negative column isn't a
  character.
  """
  fun name(): String => "columns/ast_position"

  fun apply(h: TestHelper) =>
    let columns = Columns.from_text("a\n☺b")
    h.assert_eq[Position](Position(1, 1), columns.ast_position(0, 0))
    h.assert_eq[Position](Position(2, 1), columns.ast_position(1, 0))
    h.assert_eq[Position](Position(2, 4), columns.ast_position(1, 1))
    h.assert_eq[Position](Position(2, 0), columns.ast_position(1, -1))
    h.assert_eq[Position](
      Position(2, 0), columns.ast_position(1, I64.min_value()))

class \nodoc\ iso _ColumnsInvalidTest is UnitTest
  """
  A file can have another encoding than UTF-8. Then most characters that aren't
  ASCII are a byte that isn't valid, which has one code unit.
  """
  fun name(): String => "columns/invalid_utf8"

  fun apply(h: TestHelper) =>
    // "für 5 °C ñ" in Latin-1, and the first two bytes of "☺"
    let source =
      String.from_array(
        ['f'; 0xFC; 'r'; ' '; '5'; ' '; 0xB0; 'C'; ' '; 0xF1; ' '; 0xE2; 0x98])
    let columns = Columns.from_text(source)
    var i: USize = 0
    while i <= source.size() do
      h.assert_eq[USize](i, columns.units(1, i))
      h.assert_eq[USize](i, columns.bytes(1, i))
      i = i + 1
    end

class \nodoc\ iso _ColumnsLinesTest is UnitTest
  """
  The lines can come in any order.
  """
  fun name(): String => "columns/lines"

  fun apply(h: TestHelper) =>
    // Each character has two bytes.
    let source = "é\néé\néééé\n\nééééé"
    let expected: Array[USize] = [1; 2; 4; 0; 5]
    let columns = Columns.from_text(source)
    for first in expected.keys() do
      for (i, units) in expected.pairs() do
        for line in [first; i].values() do
          let count = try expected(line)? else 0 end
          h.assert_eq[USize](count, columns.units(line + 1, count * 2))
          h.assert_eq[USize](count * 2, columns.bytes(line + 1, count))
        end
        // There is no such line.
        h.assert_eq[USize](3, columns.units(9, 3))
        h.assert_eq[USize](units, columns.units(i + 1, units * 2))
      end
    end

class \nodoc\ iso _ColumnsProperty is Property[String]
  """
  For the start of each character and the end of the line, both conversions
  return the column that the characters before it add up to.
  """
  fun name(): String => "columns/characters"

  fun gen(): Generator[String] =>
    // For each number of bytes in UTF-8, the first and the last character.
    Generators.array_of[String](
      Generators.one_of[String](
        [ "\t"
          "a"
          "\x7F"
          "\u0080"
          "é"
          "\u07FF"
          "\u0800"
          "☺"
          "\uFFFD"
          "\U010000"
          "😀"
          "\U10FFFF" ])
      where from = 0, to = 30)
      .map[String](
        {(chars: Array[String]): String => "".join(chars.values()) })

  fun property(arg1: String, h: PropertyHelper) =>
    let source: String = "é\n" + arg1 + "\né"
    var bytes: USize = 0
    var units: USize = 0
    for char in arg1.runes() do
      _check(source, bytes, units, h)
      bytes = bytes + String.from_utf32(char).size()
      units = units + if char > 0xFFFF then 2 else 1 end
    end
    _check(source, bytes, units, h)

  fun _check(source: String, bytes: USize, units: USize, h: PropertyHelper) =>
    let columns = Columns.from_text(source)
    h.assert_eq[USize](units, columns.units(2, bytes))
    h.assert_eq[USize](bytes, columns.bytes(2, units))
