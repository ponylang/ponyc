## Fix `Path.rel` hanging on Windows

On Windows, `Path.rel` looped forever when its two arguments became the same path after being made absolute, such as `Path.rel("sub", Path.join(Path.cwd(), "sub"))`. It now returns `"."`.
