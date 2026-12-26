## Fix `VariableSize` waiting for more data if its size is too small

With `VariableSize` in `binary_codec`, the size field can say that the body is shorter than what the body codec needs. `decode` returned `InsufficientData` for that, although more data doesn't help. `FrameDecoder` therefore kept all data that it received from then on, and never called your notifier again. Anyone who could send you a frame with a wrong size could cause this.

`decode` now returns `MalformedData`, and `FrameDecoder` reports it with `frame_error`. `Many` also returns `MalformedData` if one of its elements is like this. Before, it returned the elements in front of it and ignored the rest.
