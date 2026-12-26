// Inside a recover expression, code can use the fields and methods of an object
// that was made there, also through a tuple element, a field, or a chain.

class Cell
  var n: I32 = 0
  var other: (Cell | None) = None
  let list: Array[Cell] = Array[Cell]

  new ref create(n': I32) => n = n'

  fun ref link(cell: Cell) => other = cell

  fun total(): I32 =>
    var sum = n
    match other
    | let cell: this->Cell => sum = sum + cell.n
    end
    for cell in list.values() do sum = sum + cell.n end
    sum

primitive Make
  fun element(): Cell iso^ =>
    recover iso
      let pair = (Cell(0), U8(1))
      pair._1.n = 1
      pair._1.link(Cell(2))
      pair._1
    end

  fun field(): Cell iso^ =>
    recover iso
      let cell = Cell(4)
      cell.list.push(Cell(8))
      cell
    end

  fun chain(): Cell iso^ =>
    recover iso
      let cell = Cell(0)
      cell.>link(Cell(16)).n = 32
      cell
    end

actor Main
  new create(env: Env) =>
    env.exitcode(
      Make.element().total() + Make.field().total() + Make.chain().total())
