## Fix a default argument overwriting a caller's local of the same name

When a default argument declared a local with the same name as a local in the calling method, the default argument's code wrote to the calling method's local. That local held the wrong value after the call, or the program could crash when the two locals had different types. The default argument's local is now separate from the calling method's local. The same fix covers a `then` clause on a `try` that declared a local with the same name as one in the `try` body or `else` clause, which could crash the program.
