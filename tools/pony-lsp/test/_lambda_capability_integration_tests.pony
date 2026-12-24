use ".."
use "pony_test"
use "files"

primitive \nodoc\ _LambdaCapabilityIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_LambdaCapabilityRangesTest.create(server))

class \nodoc\ iso _LambdaCapabilityRangesTest is UnitTest
  """
  The capability after the `}` of a lambda is a part of the lambda and of
  everything that ends with it.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "lambda_capability/integration/ranges"

  fun apply(h: TestHelper) =>
    let file: _SrRange = (0, 0, 40, 5)
    let first_class: _SrRange = (0, 0, 18, 32)
    let last: _SrRange = (3, 2, 4, 21)
    let lines: _SrRange = (6, 2, 12, 10)
    let lines_body: _SrRange = (7, 4, 12, 10)
    let from_parameter: _SrRange = (14, 2, 16, 42)
    let from_parameter_body: _SrRange = (15, 4, 16, 42)
    _RunLspChecks(
      h,
      _server,
      "lambda_capabilities/lambda_capabilities.pony",
      [ // `None` in `last`
        _SelectionRangeChainChecker(
          (4, 11),
          [ (4, 11, 4, 15)
            (4, 4, 4, 17)
            (4, 4, 4, 21)
            last
            first_class
            file ]
          where exactly = true)
        // `val` in `last`
        _SelectionRangeChainChecker(
          (4, 18),
          [(4, 4, 4, 21); last; first_class; file]
          where exactly = true)
        // `None` in `lines`, with a comment and a new line before `box`
        _SelectionRangeChainChecker(
          (9, 8),
          [ (9, 8, 9, 12)
            (8, 6, 10, 7)
            (8, 6, 11, 11)
            (7, 4, 11, 11)
            lines_body
            lines
            first_class
            file ]
          where exactly = true)
        // `None` in a lambda that takes its capability from the type of the
        // parameter `f`. That type is written after the lambda, and isn't a
        // part of it.
        _SelectionRangeChainChecker(
          (15, 17),
          [ (15, 17, 15, 21)
            (15, 10, 15, 23)
            (15, 4, 15, 24)
            from_parameter_body
            from_parameter
            first_class
            file ]
          where exactly = true)
        // `val` of a lambda with a capture
        _SelectionRangeChainChecker(
          (16, 38),
          [ (16, 10, 16, 41)
            (16, 4, 16, 42)
            from_parameter_body
            from_parameter
            first_class
            file ]
          where exactly = true)
        // `None` in a lambda in a lambda, both with a capability
        _SelectionRangeChainChecker(
          (22, 18),
          [ (22, 18, 22, 22)
            (22, 11, 22, 24)
            (22, 11, 22, 28)
            (22, 4, 22, 30)
            (22, 4, 22, 34)
            (21, 2, 22, 34)
            (20, 0, 25, 22)
            file ]
          where exactly = true)
        // `ref` of an object literal, which has no node there
        _SelectionRangeChainChecker(
          (32, 11),
          [ (32, 4, 34, 7)
            (31, 2, 34, 7)
            (30, 0, 34, 7)
            file ]
          where exactly = true)
        // after `ref`
        _SelectionRangeChainChecker(
          (32, 14),
          [ (32, 4, 34, 7)
            (31, 2, 34, 7)
            (30, 0, 34, 7)
            file ]
          where exactly = true)
        // `is`
        _SelectionRangeChainChecker(
          (32, 15),
          [ (32, 4, 34, 7)
            (31, 2, 34, 7)
            (30, 0, 34, 7)
            file ]
          where exactly = true)
        _DocSymRangeChecker(
          "field", "_LambdaCapabilities", (1, 2, 1, 41), (1, 6, 1, 11))
        _DocSymRangeChecker("last", "_LambdaCapabilities", last, (3, 6, 3, 10))
        _DocSymRangeChecker(
          "bare", "_EndsWithLambda", (24, 2, 25, 22), (24, 6, 24, 10))
        _DocSymRangeChecker(
          "_EndsWithLambda", None, (20, 0, 25, 22), (20, 6, 20, 21))
        _FoldingRangeChecker(
          [ (0, 18)
            (3, 4)
            (6, 12)
            (8, 11) // the lambda in `lines`
            (14, 16)
            (20, 25)
            (21, 22)
            (24, 25)
            (27, 28)
            (30, 33)
            (31, 33)
            (32, 33)
            (36, 39)
            (37, 39)
            (38, 39) ]) // a bare lambda without a capability, without its `}`
      ])
