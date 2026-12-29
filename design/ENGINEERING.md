# Making engineering decisions in ponyc

## The Pony Philosophy

Pony's “get-stuff-done” approach gives design goals the following order of priority.

1. **Correctness.** Every design must give the correct result.
2. **Performance.** Runtime speed comes next. If a correct design slows a program down, look for another correct design that avoids the cost.
3. **Simplicity.** Favor an interface that programmers can use easily, even when it takes more work to implement in the compiler or runtime. A gain in runtime speed can justify some extra complexity for the programmer.
4. **Consistency.** Depart from an established pattern when doing so makes the design simpler or programs faster.
5. **Completeness.** Cover more cases when the higher priorities permit. Ship a useful, correct subset when covering every case would delay it.

## Guiding Principles

Use these criteria to evaluate proposed language features. When design goals compete, apply the priorities above.

### Reading and writing Pony

- **Simple grammar.** Keep the grammar easy for a person to read and for a tool to parse.
- **Restrictive syntax.** Rule out common programming mistakes through the syntax where possible.
- **One clear spelling.** Give programmers one straightforward way to express an operation.
- **Explicit forms.** When a programmer can omit an argument or let the compiler infer a type, always allow the programmer to write it out in full.
- **No ambiguity.** A programmer should be able to predict how the compiler interprets the code. The compiler should have enough information in the program to determine its meaning.
- **Fully defined semantics.** Specify the behavior of every feature in the standard language documentation. Every implementation must follow that definition.
- **Document required complexity.** A complex feature belongs in the language only when the documentation explains it in full.
- **Minimal impact on other code.** A feature should impose little burden on programmers who do not use it.

### Safety and diagnostics

- **All code known at compile time.** The compiler must have all the Pony code for a program. A feature that loads additional Pony code at runtime would break this rule.
- **Type safety.** A programmer cannot bypass type checking by asserting that a value has a different type.
- **Memory safety.** Pony must prevent invalid memory access. For example, a program cannot treat an arbitrary number as a valid pointer.
- **No crashes.** A program that compiles should run without crashing. It can still hang or produce an unintended result.
- **Safe code without risking compiler safety bugs.** Allow as much safe code as possible and deny unsafe code. Reject a narrow safe edge case when supporting it requires compiler complexity with a risk of safety bugs. In that trade-off, Correctness comes before Simplicity, Consistency, and Completeness.
- **Sensible error messages.** Where possible, explain the specific error in simple terms. Use Pony's vocabulary and avoid jargon from compiler internals or computer science.

### Building, upgrading, and using libraries

- **Integrated build system.** Include everything a programmer needs to configure and build a Pony program in the toolchain.
- **Reasonable build time.** Keep builds fast, subject to correctness and runtime performance.
- **Clean upgrades.** When replacing a broken feature, remove the old form and introduce its replacement in one change. Where possible, provide a tool that rewrites existing source for the new version.
- **Efficient hardware access.** Provide an efficient way to work directly with hardware. Keep hardware-specific details local to the code that needs them.
- **Standard library in Pony.** Use Pony to implement the standard library.
- **Interoperability.** Support calls across language boundaries. Non-primitive types can require a shim.
- **Third-party libraries.** Make libraries easy to write, distribute, and use. A single program should be able to use multiple versions of the same library without surprises.

## Engineering principles

When choosing between implementations, name the principle you used. Explain which difference between the implementations favors your choice under that principle. If the choice depends on performance, measure both implementations on a representative workload. If their performance is similar, prefer the implementation that is easier to maintain.

### Prefer explicit over implicit

Name dependencies, pass them explicitly, and spell out conversions. For example, use a qualified name so the reader can see which module defines it. A few extra characters can save a reader a search for the convention that makes a call work.

### Make illegal states unrepresentable

Validate a value where you construct it. For complex input, give the raw data and the validated value separate types. Return either the validated value or an error. Restrict construction so callers can rely on the type. Where the type system cannot enforce the restriction, use a single construction function and follow that convention throughout the code.

### Treat errors as data

Give each layer a concrete error type with a case for each failure callers need to handle. When an operation fails in a lower layer, wrap its error with the context of the higher-level operation. A caller can then handle each case and trace the failure to its source. Provide a text description for each case. Return the error as a value so the caller can inspect it directly.

### Define separate types for each data boundary

In an application with several data boundaries, give each boundary its own type. For example, raw command-line options can contain conflicting output modes. Resolve the conflict or report an error when converting the raw options to compiler settings. A function that takes compiler settings then receives a single output mode.

### Default to immutability

Use mutation deliberately and locally. When performance requires a mutable value, confine the updates to the smallest scope possible. Keep the interface simple enough that callers can use the result without accounting for those updates.

### Separate domain logic, orchestration, and presentation

In an application with these layers, keep domain rules independent of infrastructure. The orchestration code combines those rules with operations such as reading a file or querying a database. The presentation code adapts the result to a particular interface, such as a CLI. Changing how a command prints an error should require no change to the domain rule that produced it.

### Design for changeability

Keep implementation details local so you can replace a component without changing its callers. Add an abstraction or an extension point when you have a concrete use for it. A prediction about a future change gives you too little information to design the interface that change will need.

### Distinct semantics deserve distinct representations

Give values with different meanings or handling requirements distinct types. If a caller needs to know where a value came from to decide how to handle it, put that distinction in the representation.

### It is easier to give than take away

Start a public API with the operations and parameters its callers need today. Leave out a callback or option until a caller has a use for it. Once callers depend on it, removing it breaks their code.

### Don't patch around architectural problems

Reproduce the symptom and trace it to its cause. Find every place the cause affects. Fix it once in the layer that owns the rule. Explain why the fix belongs there without referring to the bug report. A fix that relies on another layer's internal representation belongs in that layer. If no layer within scope admits a clean fix, describe what needs to change and stop.

### Share code that must change together

Share an implementation when two places enforce the same rule and must change together. Keep separate rules independent even when they produce the same result today.
