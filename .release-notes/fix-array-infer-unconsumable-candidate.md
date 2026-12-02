## Fix array literal element type inference with unconsumable candidates

Previously, non-empty array literals failed to compile when inferred from a union containing an array with an unconsumable element type (such as `Array[String iso^]` or `Array[(String iso^ | None)]`). For example, `let a: (Array[(A | B)] | Array[String iso^]) = [A; B]` and `let a: (Array[String iso] | Array[String iso^]) = [recover iso String end]` both failed to compile.

`ponyc` now excludes unconsumable element type candidates when inferring the element type of a non-empty array literal from multiple possible array types.
