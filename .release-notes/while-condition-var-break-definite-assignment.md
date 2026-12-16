## Fix definite assignment check for while condition var across break

Previously, the compiler accepted a `while` loop that declared an uninitialized `var` local in its condition when execution exited the loop through a `break` before assigning that `var` local. For example, `while var k: U8; c do break 1 else k = 2; 2 end` compiled without error. The compiler now rejects these loops with `Local variable <name> is not assigned a value in all code paths`.
