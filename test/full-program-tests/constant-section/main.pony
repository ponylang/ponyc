// Descriptors are in the descriptor section and the other objects the compiler
// emits as constants in the constant section, whose bounds the runtime reads;
// objects made at run time are in neither. The program also checks that both
// sections are read-only once the program is loaded.
// The program exits 1 only if every check holds, and otherwise 10 plus the
// number of the first check that fails.
use @shim_constant[I32](p: Any tag)
use @shim_descriptor[I32](p: Any tag)
use @shim_outside_descriptors[I32](p: Any tag)
use @shim_section_read_only[I32]()

primitive P

actor Main
  new create(env: Env) =>
    let literal = "literal"
    let heap = String .> append("x")
    let bytes: Array[U8] val = recover val [as U8: 1; 2; 3] end
    let checks: Array[Bool] = [
      @shim_constant(literal) == 1
      @shim_constant(P) == 1
      @shim_constant(bytes) == 1
      @shim_constant(heap) == 0
      @shim_constant(this) == 0
      @shim_descriptor(literal) == 1
      @shim_descriptor(heap) == 1
      @shim_descriptor(this) == 1
      @shim_outside_descriptors(literal) == 1
      @shim_outside_descriptors(P) == 1
      @shim_section_read_only() == 1
    ]
    var code: I32 = 1
    var n: I32 = 0
    for ok in checks.values() do
      n = n + 1
      if not ok then
        code = 10 + n
        break
      end
    end
    env.exitcode(code)
