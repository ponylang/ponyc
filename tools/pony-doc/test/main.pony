use "pony_test"
use doc = ".."

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // TQFN tests
    test(_TestTQFNSimple)
    test(_TestTQFNPathSeparator)
    test(_TestTQFNIndexOverride)
    test(_TestTQFNEmptyModule)

    // NameSort tests
    test(_TestNameSortBasic)
    test(_TestNameSortUnderscore)
    test(_TestNameSortEqual)

    // Filter tests
    test(_TestFilterTestModule)
    test(_TestFilterPrivate)
    test(_TestFilterInternal)

    // PathSanitize tests
    test(_TestPathSanitizeDot)
    test(_TestPathSanitizeSlash)
    test(_TestPathSanitizeMixed)

    // PageNames tests
    test(_TestPageNamesUnique)
    test(_TestPagesOfSimilarPackages)
    test(_TestExternal)
    test(_TestStarlight)
    test(_TestStarlightPrivateMembers)
    test(_TestImplementors)
    test(_TestStarlightWriteFailure)

    // EntityKind tests
    test(_TestEntityKindStrings)
    test(_TestMethodKindStrings)
    test(_TestFieldKindStrings)

    // DefaultValue tests
    test(_TestDefaultValueCallExpr)
    test(_TestDefaultValueIntLiteral)
    test(_TestDefaultValueStringLiteral)
    test(_TestDefaultValueNegation)
    test(_TestDefaultValueMultipleParams)
    test(_TestDefaultValueBoolLiteral)
    test(_TestDefaultValueFloatLiteral)
    test(_TestDefaultValueNoneValue)
    test(_TestDefaultValueRecoverBlock)
    test(_TestDefaultValueMultiLine)
    test(_TestDefaultValueNone)
    test(_TestDefaultValueConstructorWithTypeArgs)
    test(_TestDefaultValueNestedGenerics)
    test(_TestDefaultValueStringWithDelimiters)

    // Capability set tests
    test(_TestCapabilitySets)
    test(_TestEphemeralSetTypeParamRefs)
    test(_TestExplicitCapabilityTypeParamRefs)
    test(_TestLambdaTypeWithThis)
    test(_TestCapabilitySetInMarkdown)
    test(_TestBareEphemeralViewpointOrigins)

    // Inherited method tests
    test(_TestInheritedMethodTypeParamNames)
    test(_TestInheritedMethodNodoc)
    test(_TestInheritedMethodLeftNestedArrow)
    test(_TestInheritedMethodWholeArrowModifiers)

    // Source link tests
    test(_TestSourceLinks)
    test(_TestSourceLinkWithoutPage)

    // Synthesized parameter tests
    test(_TestSynthesizedParamName)

    // TypeRenderer tests
    test(_TestRenderNominalNoLink)
    test(_TestRenderNominalWithLink)
    test(_TestRenderNominalWithTypeArgs)
    test(_TestRenderNominalWithCap)
    test(_TestRenderNominalPrivateNoInclude)
    test(_TestRenderNominalAnonymous)
    test(_TestRenderNominalPrivateTypeArgs)
    test(_TestRenderUnion)
    test(_TestRenderIntersection)
    test(_TestRenderTuple)
    test(_TestRenderArrow)
    test(_TestRenderArrowWithLink)
    test(_TestRenderArrowLeftNested)
    test(_TestRenderArrowRightNested)
    test(_TestRenderArrowModifiers)
    test(_TestRenderThis)
    test(_TestRenderCapability)
    test(_TestRenderTypeParamRef)
    test(_TestRenderTypeParamRefEphemeral)
    test(_TestRenderTypeParamRefCapability)
    test(_TestRenderTypeParams)
    test(_TestRenderTypeParamsOptional)
    test(_TestRenderTypeParamsNoConstraint)
    test(_TestRenderTypeParamsEmpty)
    test(_TestRenderNominalCapEphemeral)
    test(_TestRenderBreakLines)
    test(_TestRenderProvides)
    test(_TestMkDocsLinkFormatMethods)
    test(_TestRenderCustomLinkFormat)

    // InfoLinkFormat tests
    test(_TestInfoLinkFormatLink)
    test(_TestInfoLinkFormatBrackets)

    // InfoBackend tests
    test(_TestInfoBackendMinimal)
    test(_TestInfoBackendNavigation)
    test(_TestInfoBackendMenuStructure)
    test(_TestInfoBackendCrossReferences)
    test(_TestInfoBackendPrivateExcluded)
    test(_TestInfoBackendPrivateIncluded)
    test(_TestInfoBackendTypeAlias)
    test(_TestInfoBackendEmptyModule)
    test(_TestInfoBackendTypeIndex)
    test(_TestInfoBackendTypeIndexPrivate)
    test(_TestInfoBackendMethodIndex)
    test(_TestInfoBackendTagTableOffsets)
    test(_TestInfoBackendFields)
    test(_TestInfoBackendMultiplePackages)
    test(_TestInfoBackendTagTableAllOffsets)
    test(_TestInfoBackendMethodCategories)
    test(_TestInfoBackendMethodParams)
    test(_TestInfoBackendPartialMethod)
    test(_TestInfoBackendPkgNodeSlash)
    test(_TestInfoBackendEntityDocstring)
    test(_TestInfoBackendPrivateMethodIndex)
    test(_TestInfoBackendPrivateMethodIndexIncluded)
