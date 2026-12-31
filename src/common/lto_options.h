#ifndef PONY_COMMON_LTO_OPTIONS_H
#define PONY_COMMON_LTO_OPTIONS_H

// The LLVM option that ponyc gives lld for a release build with full LTO. LLVM
// multiplies the cost of unswitching an outermost loop by the number of
// outermost loops in the function, divided by this divisor. The copies that
// earlier unswitching made count too. With LLVM's own divisor of 2, the
// multiplier rises when the function has 4 outermost loops, so
// UnswitchPolledLoops (src/libponylto/unswitch_polled_loops.cc) can give a copy
// to the first loops of a function and leave the last ones with a heap test in
// each iteration. With a divisor of 8, it rises at 16. The divisor doesn't
// apply to a loop in another loop. The multiplier stops exponential growth, so
// don't turn it off.
//
// In full LTO, only UnswitchPolledLoops unswitches loops. ThinLTO doesn't get
// the option, because LLVM's own unswitching runs there.
#define PONY_LTO_UNSWITCH_OPTION "-unswitch-siblings-toplevel-div=8"

#endif
