use "pony_test"

actor \nodoc\ Main is TestList
  new create(env: Env) =>
    PonyTest(env, this)

  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    // Method tests
    test.property(_PropertyValidMethodParsesCorrectly)
    test.property(_PropertyInvalidMethodReturnsNone)
    test.property(_PropertyMethodParseBoundary)

    // Headers tests
    test.property(_PropertyHeadersCaseInsensitive)
    test.property(_PropertyHeadersSetReplaces)
    test.property(_PropertyHeadersAddPreserves)

    // Parser property-based tests
    test.property(_PropertyValidStatusLineParsesCorrectly)
    test.property(_PropertyInvalidStatusLineRejected)
    test.property(_PropertyHeadersRoundtrip)
    test.property(_PropertyFixedBodyDelivered)
    test.property(_PropertyChunkedBodyDelivered)
    test.property(_PropertyStatusLineBoundary)

    // Parser example-based tests
    test(_TestParserKnownGoodResponses)
    test(_TestIncrementalByteByByte)
    test(_TestSizeLimitStatusLine)
    test(_TestSizeLimitHeaders)
    test(_TestSizeLimitBody)
    test(_TestSizeLimitCloseDelimitedBody)
    test(_TestSizeLimitStatusLineAtLimit)
    test(_TestSizeLimitChunkHeaderAtLimit)
    test(_TestSizeLimitHugeChunk)
    test(_TestSizeLimitHeadersAtLimit)
    test(_TestSizeLimitTrailersAtLimit)
    test(_TestSizeLimitsNone)
    test(_TestSizeLimitEndlessLine)
    test(_TestInvalidContentLength)
    test(_TestInvalidChunkSize)
    test(_TestChunkSizeNonHexRejected)
    test(_TestChunkSizeEmptyBeforeExtRejected)
    test(_TestChunkSizeBWSBeforeSemicolon)
    test(_TestChunkSizeUppercaseHex)
    test(_TestChunkSizeTrailingSpaceRejected)
    test(_TestChunkedWithTrailers)
    test(_TestHTTP10Version)
    test(_TestInvalidVersion)
    test(_TestNoBodyHead)
    test(_TestNoBody204)
    test(_TestNoBody304)
    test(_TestCloseDelimitedBody)
    test(_TestContentLengthZero)
    test(_TestContentLengthAndChunked)
    test(_TestDuplicateContentLength)
    test(_TestDataAfterError)
    test(_Test1xxSkipped)
    test(_TestMultiple1xx)
    test(_TestTransferEncodingParsing)
    test(_TestHeaderValueBareLFSanitized)
    test(_TestHeaderValueBareCRSanitized)
    test(_TestHeaderValueNulSanitized)
    test(_TestHeaderValueMultipleControlCharsSanitized)
    test(_TestHeaderValueLocationLFSanitized)
    test(_TestHeaderNameBareLFSanitized)
    test(_TestReasonPhraseBareLFSanitized)
    test(_TestInvalidStatusLineExtraDigits)
    test.property(_PropertyExtraDigitsAfterStatusRejected)

    // Serializer property-based tests
    test.property(_PropertySerializerContainsMethod)
    test.property(_PropertySerializerContainsPath)
    test.property(_PropertySerializerAutoHost)
    test.property(_PropertySerializerAutoContentLength)

    // Serializer example-based tests
    test(_TestSerializerKnownGood)
    test(_TestSerializerHostWithPort)
    test(_TestSerializerHostDefaultPort)
    test(_TestSerializerUserHostTakesPrecedence)
    test(_TestSerializerUserContentLengthTakesPrecedence)
    test(_TestSerializerTransferEncodingSuppressesContentLength)
    test(_TestSerializerTransferEncodingNoBodyNoContentLength)
    test(_TestSerializerNoBody)
    test(_TestSerializerIPv6Host)

    // Response collector property-based tests
    test.property(_PropertyCollectorChunkAccumulation)
    test.property(_PropertyCollectorPreservesResponseMetadata)

    // Response collector example-based tests
    test(_TestCollectorBuildCorrectness)
    test(_TestCollectorEmptyBody)
    test(_TestCollectorSingleChunk)
    test(_TestCollectorBuildWithoutResponse)

    // Percent encoder property-based tests
    test.property(_PropertyQueryUnreservedPassthrough)
    test.property(_PropertyQueryReservedEncoded)
    test.property(_PropertyFormSpacesToPlus)
    test.property(_PropertyQueryParamsRoundtrip)

    // Percent encoder / query params example-based tests
    test(_TestQueryParamsKnownGood)
    test(_TestQueryParamsEmpty)
    test(_TestQueryParamsSpecialChars)
    test(_TestFormEncoderKnownGood)
    test(_TestFormEncoderEmpty)
    test(_TestFormEncoderSpecialChars)

    // Auth property-based tests
    test.property(_PropertyBasicAuthFormat)
    test.property(_PropertyBearerAuthFormat)

    // Auth example-based tests
    test(_TestBasicAuthKnownGood)
    test(_TestBearerAuthKnownGood)

    // Request builder property-based tests
    test.property(_PropertyBuilderMethodCorrect)

    // Request builder example-based tests
    test(_TestBuilderGetBasic)
    test(_TestBuilderPostWithJSONBody)
    test(_TestBuilderPostWithFormBody)
    test(_TestBuilderQueryParams)
    test(_TestBuilderHeaders)
    test(_TestBuilderBasicAuth)
    test(_TestBuilderBearerAuth)
    test(_TestBuilderBodyNarrows)
    test(_TestBuilderDeleteWithBody)
    test(_TestBuilderNoQueryParams)
    test(_TestBuilderQueryParamsWithExistingQuery)
    test(_TestBuilderQueryParamsWithTrailingQuestion)
    test(_TestBuilderQueryParamsWithTrailingAmpersand)
    test(_TestBuilderMultipleQueryParamsWithExistingQuery)
    test(_TestBuilderExistingQueryNoBuilderParams)

    // Response JSON example-based tests
    test(_TestResponseJSONValidObject)
    test(_TestResponseJSONValidArray)
    test(_TestResponseJSONInvalid)
    test(_TestResponseJSONEmptyBody)

    // JSON decoder property-based tests
    test.property(_PropertyDecodeJSONParseErrorPropagation)
    test.property(_PropertyDecodeJSONDecodeErrorPropagation)
    test.property(_PropertyDecodeJSONIdentityDecoder)

    // JSON decoder example-based tests
    test(_TestJSONDecoderSuccessfulDecode)
    test(_TestJSONDecoderMissingField)
    test(_TestJSONDecoderWrongType)
    test(_TestDecodeJSONValidJSON)
    test(_TestDecodeJSONInvalidJSON)
    test(_TestDecodeJSONWrongStructure)
    test(_TestJSONDecodeErrorString)

    // Multipart property-based tests
    test.property(_PropertyMultipartBodyStructure)

    // Multipart example-based tests
    test(_TestMultipartBoundaryFormat)
    test(_TestMultipartContentTypeBoundaryConsistency)
    test(_TestMultipartTextField)
    test(_TestMultipartFilePart)
    test(_TestMultipartMixed)
    test(_TestMultipartEmpty)
    test(_TestMultipartBuilderIntegration)
    test(_TestMultipartNonAsciiFilename)

    // Multipart name-encoding property-based tests
    test.property(_PropertyMultipartEncodedNamesWellFormed)

    // Multipart name-encoding example-based tests
    test(_TestMultipartFieldNameWithQuote)
    test(_TestMultipartFilenameWithQuote)
    test(_TestMultipartFieldNameWithBackslash)
    test(_TestMultipartFilenameWithBothSpecials)
    test(_TestMultipartFieldNameWithCRLF)
    test(_TestMultipartFieldNameWithBareLF)
    test(_TestMultipartFilenameWithCR)
    test(_TestMultipartFileContentTypeRejectsCR)
    test(_TestMultipartFileContentTypeRejectsLF)

    // Redirect tests
    test(_TestRedirectCrossOriginStripsCredentials)
    test(_TestRedirectSameOriginKeepsCredentials)
    test(_TestRedirectRefusesDowngrade)
    test(_TestRedirectMissingLocation)
    test(_TestRedirectLimitExhausted)
    test(_TestRedirectRemainingDecrements)
    test(_TestRedirect303PostBecomesGet)
    test(_TestRedirect307PreservesMethodAndBody)
    test(_TestRedirect301PostBecomesGet)
    test(_TestRedirect302PostBecomesGet)
    test(_TestRedirect308PreservesMethodAndBody)
    test(_TestRedirectNonRedirectStatus)
    test(_TestRedirectRelativeLocation)
    test(_TestRedirectUnsupportedSchemeLocation)
    test(_TestRedirectUserinfoRejected)
    test(_TestRedirectIPv6Origin)
    test(_TestRedirectFromIPv6OriginRelative)
    test(_TestRedirectFromIPv6OriginAbsolute)
    test(_TestRedirectFromIPv6OriginSameOrigin)
    test(_TestOriginBracketNormalization)
    test(_TestRedirectEmptyPathDefaultsToSlash)
    test(_TestRedirectEmptyPathWithQuery)
    test(_TestRedirectEmptyHostRejected)
    test(_TestRedirectMixedCaseScheme)
    test.property(_PropertyRedirectStripsCredentials)

    // Redirect follower tests
    test(_TestFollowerForwardsNonRedirect)
    test(_TestFollowerForwardsNonRedirectWithLastRequest)
    test(_TestFollowerInterceptsRedirect)
    test(_TestFollowerRedirectErrorForwards)
    test(_TestFollowerSuppressesBodyDuringRedirect)
    test(_TestFollowerForwardsBodyWithoutRedirect)
    test(_TestFollowerSuppressesClosedDuringRedirect)
    test(_TestFollowerForwardsClosedWithoutRedirect)
    test(_TestFollowerForwardsPassthroughCallbacks)
    test(_TestFollowerConnectedForwardsWithoutPending)
    test(_TestFollowerPendingRedirectSuppressesConnectedForward)
    test(_TestFollowerSameOriginRedirectDoesNotUseFactory)
    test(_TestFollowerCrossOriginRedirectSetsUpFactory)
    test(_TestFollowerCompleteForwardsWithoutRedirect)
    test(_TestFollowerErrorSuppressesBodyAndComplete)

    // Cross-origin redirect integration tests
    test(_TestCrossOriginRedirectHTTP)
    test(_TestRedirectKeepsTimer("fires"))
    test(_TestRedirectKeepsTimer("cancel"))
    test(_TestRedirectKeepsTimer("cancel_in_factory"))
    test(_TestTimerOfTCPConnection)
    test(_TestRedirectFactoryClosesAndGivesUp)

    // Last response and unrequested data tests
    test(_TestUnrequestedWithResponse)
    test(_TestUnrequestedWhileIdle)
    test(_TestUnrequestedEmptyLines)
    test(_TestPersistence)
    test(_TestLastResponse("HTTP/1.1 200 OK\r\nConnection: close\r\n"))
    test(_TestLastResponse("HTTP/1.0 200 OK\r\n"))
    test(_TestKeepAliveOfHTTP10)
    test(_TestCloseInRequest)
    test(_TestReconnectAfterLastResponse)
    ifdef posix then test(_TestEarlyLastResponse) end
    test(
      _TestLastResponseIsRedirect(
        "with_length",
        "HTTP/1.1 302 Found\r\nLocation: /target\r\nConnection: close\r\n" +
          "Content-Length: 5\r\n\r\nmoved"))
    test(
      _TestLastResponseIsRedirect(
        "until_close",
        "HTTP/1.1 302 Found\r\nLocation: /target\r\n\r\nmoved"))

    // Early response tests
    test(_TestRequestAfterRemoteClose)
    test(_TestCloseInCallbacks)
    test(_TestFollowerRefusedRequest)
    test(_TestFollowerStillThrottled)
    ifdef posix then test(_TestEarlyResponseWhileServerStalls) end
    ifdef posix then test(_TestCloseWhileThrottled) end
    ifdef posix then test(_TestCloseInOnUnthrottled) end
    ifdef posix then test(_TestNextRequestWaitsForUpload) end
    ifdef posix then test(_TestWaitingUploadThrottlesAgain) end
    ifdef posix then test(_TestResponseWhileRequestWaits("late")) end
    ifdef posix then test(_TestResponseWhileRequestWaits("")) end
    ifdef posix then test(_TestResponseBeforeUploadIsSent) end
    ifdef posix then test(_TestRemoteCloseWhileRequestWaits) end
    ifdef posix then test(_TestEarlyRedirect(true)) end
    ifdef posix then test(_TestEarlyRedirect(false)) end
    ifdef posix then test(_TestEarlyRedirectToPlaceholder) end
