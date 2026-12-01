use "pony_test"
use mutate = ".."

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // Mutant
    test(_TestMutantLocation)
    test(_TestMutantDescription)
    test(_TestMutantEndColumnDefault)
    test(_TestMutantEndColumnExplicit)

    // MutantOutcome ordering
    test(_TestMutantOutcomeLtByFile)
    test(_TestMutantOutcomeLtByLine)
    test(_TestMutantOutcomeLtByColumn)
    test(_TestMutantOutcomeLtById)
    test(_TestMutantOutcomeEq)
    test(_TestMutantOutcomeNotEq)

    // CoverageFile.read
    test(_TestCoverageFileReadsRegularFile)
    test(_TestCoverageFileRejectsMissingFile)
    test(_TestCoverageFileRejectsSymlink)
    test(_TestCoverageFileRejectsHardLink)
    test(_TestCoverageFileRejectsFifo)
    test(_TestCoverageFileRejectsWritableByOthers)

    // InfoFile.filter
    test(_TestInfoFileFilterNoFilters)
    test(_TestInfoFileFilterByOperator)
    test(_TestInfoFileFilterByMultipleOperators)
    test(_TestInfoFileFilterByOperatorWithSpaces)
    test(_TestInfoFileFilterByScope)
    test(_TestInfoFileFilterByScopePartialPath)
    test(_TestInfoFileFilterByScopeDirectory)
    test(_TestInfoFileFilterCombined)
    test(_TestInfoFileFilterNoMatch)
    test(_TestInfoFileFilterEmptyInput)
    test(_TestInfoFileFilterScopeAtStart)
    test(_TestInfoFileFilterScopeBackslash)
    test(_TestInfoFileFilterScopeEmpty)
    test(_TestInfoFileFilterOperatorEmpty)
    test(_TestInfoFileFilterByAmr)
    test(_TestInfoFileFilterByScopeLine)
    test(_TestInfoFileFilterByScopeLineRange)
    test(_TestInfoFileFilterByScopeLineRangeNoMatch)
    test(_TestInfoFileFilterByScopeLineWithOperator)
    test(_TestInfoFileFilterByMultipleScopes)
    test(_TestInfoFileFilterByMultipleScopesExcludes)
    test(_TestInfoFileFilterByMultipleScopesWithOperator)
    test(_TestInfoFileFilterByMultipleScopesWithLines)
