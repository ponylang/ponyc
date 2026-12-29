## Add Go to Implementation to pony-lsp

Use Go to Implementation on a trait or interface method name at its declaration or at a call. For example, open `_scorer.pony` in the `noalloc` example and use the command on `score` in `_Scorer`. You can jump to the method in `_SimpleScorer` or `_WeightedScorer`.

The search covers compiled packages in the workspace. It follows explicit `is` clauses, including indirect ones. It shows an inherited method body once, even if several types use it. It skips types that satisfy an interface only by matching its methods.
