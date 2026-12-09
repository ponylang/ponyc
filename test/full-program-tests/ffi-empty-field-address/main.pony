// C code passes Pony structs that end in, or contain, a member with no size.
// Pony reads and writes the data at that member through an embedded struct
// with no size, which must have the member's C address. A Reader actor also
// receives the trailing member of a struct that C allocated, and reads the
// data through it.
use @ffi_positions_make[Positions]()
use @ffi_positions_free[None](p: Positions)
use @ffi_command_make[Command]()
use @ffi_command_check[I32](c: Command, bytes: Pointer[U8] tag)
use @ffi_command_free[None](c: Command)
use @ffi_copy_out[None](dst: Pointer[U32] tag, src: PosArray tag, n: USize)
use @ffi_copy_in[None](dst: CmdBytes, src: Pointer[U8] tag, n: USize)

struct PosArray
  new create() => None

// struct positions { uint32_t count; uint32_t pos[]; }
struct Positions
  var count: U32 = 0
  embed pos: PosArray = PosArray

struct CmdBytes
  new create() => None

// struct command { uint32_t opcode; uint32_t fd; uint8_t cmd[0];
//   uint64_t data[2]; }
struct Command
  var opcode: U32 = 0
  var fd: U32 = 0
  embed cmd: CmdBytes = CmdBytes
  var data0: U64 = 0
  var data1: U64 = 0

primitive ReadPositions
  fun apply(pos: PosArray tag, count: USize): Array[U32] =>
    let out = Array[U32].init(0, count)
    @ffi_copy_out(out.cpointer(), pos, count * 4)
    out

  fun expected(out: Array[U32] box): Bool =>
    try
      (out.size() == 3) and (out(0)? == 3) and (out(1)? == 4) and
        (out(2)? == 7)
    else
      false
    end

actor Reader
  let _env: Env
  let _main: Main

  new create(env: Env, main: Main) => (_env, _main) = (env, main)

  be read(pos: PosArray tag, count: USize) =>
    if not ReadPositions.expected(ReadPositions(pos, count)) then
      _env.err.print("another actor read the wrong positions")
      _env.exitcode(1)
    end
    _main.done()

actor Main
  let _env: Env
  let _positions: Positions

  new create(env: Env) =>
    _env = env
    _positions = @ffi_positions_make()
    let count = _positions.count.usize()
    if not ReadPositions.expected(ReadPositions(_positions.pos, count)) then
      env.err.print("read the wrong positions")
      env.exitcode(1)
    end
    Reader(env, this).read(_positions.pos, count)

    let command = @ffi_command_make()
    let bytes: Array[U8] val =
      [1; 2; 3; 4; 5; 6; 7; 8; 9; 10; 11; 12; 13; 14; 15; 16]
    @ffi_copy_in(command.cmd, bytes.cpointer(), bytes.size())
    if @ffi_command_check(command, bytes.cpointer()) != 1 then
      env.err.print("wrote the command bytes to the wrong place")
      env.exitcode(1)
    end
    @ffi_command_free(command)

  be done() =>
    @ffi_positions_free(_positions)
