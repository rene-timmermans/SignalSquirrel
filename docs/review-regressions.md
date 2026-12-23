# Review regressions

Every finding of a code review keeps a test that fails when the bug comes back.
The tests listed here are part of `ctest`, the integration tests or the release
gate tests, so they run with every change and before every release.

Rules:

- A fix for a review finding adds or extends a test, and lists it here.
- A test listed here is never removed or skipped; change it only together with
  the behaviour it guards, and update this table.
- A finding without an automatic test stays marked as a gap until it has one.

Reviews: first pass on v0.4.1 (S, B, C), second pass on v0.4.2 (N), third pass on v0.5.0 (R).

| Finding | Subject | Test |
|---|---|---|
| S1 | CSV formula injection via SSID | `ieparsertest::csvFields` |
| S2 | SSIDs sanitised like other network text | `ieparsertest::hiddenAndHostileSsids` |
| S3 | Unbounded floor plan size in a survey | `surveytest::hugeFloorPlanIsRefused` |
| S4 | Point id overflow | `surveytest::extremeIdsAndCentres` |
| B1 | Pending measurement lands in another survey | `guismoketest::measurementDoesNotLandInAnotherSurvey`; scan started before the click: `scannertest`, `ssq-itest::scannerWaitsForScanAlreadyRunning` |
| B2 | Coverage ignores points without the network | `diagnosticstest::coverageCountsPointsWithoutTheNetwork` |
| B3 | Hidden networks treated as one network | `connectionanalysistest::hiddenNetworksAreNotTheSameNetwork` |
| B4 | 320 MHz from the EHT Operation element | `ieparsertest::widthsAndPhy` |
| B5 | False "only 20 MHz" remark | `connectionanalysistest::legacyRatesSayNothingAboutWidth` |
| B6 | Save As overwrites without asking | `surveytest::saveNameGetsItsExtension` |
| B7 | Stale selection after New or Open | `guismoketest::measurementDoesNotLandInAnotherSurvey` |
| B8 | Unsaved changes lost on language restart | `guismoketest::languageRestartKeepsUnsavedWork` (save, cancel) |
| B9 | Combo label broken by `%1` in an SSID | `guismoketest::placeholdersInSsidStayLiteral` |
| B10 | Channel ranking not a strict weak ordering | `channelplantest::rankingIsTransitive` |
| B11 | Channel span without a centre frequency | `channelplantest::spanWithoutChannelNumber`, `surveytest::extremeIdsAndCentres` |
| B12 | Non deterministic diagnostics | `diagnosticstest::ftCheckDoesNotDependOnOrder` |
| B13 | Ping pong roaming false positive | `diagnosticstest::noPingPongWithUnknownAccessPoints` |
| B14 | `std::clamp` with hi < lo in the legend | `heatmaptest::legendNarrowerThanItsLabels` |
| B15 | Security label and score disagree | `ieparsertest::securityLabels` |
| B16 | Polling cost and unbounded event list | `roamingtest::ssidLookupIsRetriedWhileEmpty` (lookups stop once known), `roamingtest::eventListIsBounded` |
| C1 | Concurrency group collision with fork PRs | `test_release.py::test_push_run_on_main_is_never_cancelled_by_a_pull_request` |
| C2 | Actions pinned by mutable tag | `test_release.py::test_every_action_is_pinned_to_a_commit` |
| C3 | `bash -n` only checks the first script | `test_release.py::test_every_shell_script_is_syntax_checked` |
| C4 | Publish gate does not require main | `test_release.py::test_publication_requires_a_tag_on_main`, `test_draft_never_tags_stale_main_build` |
| C5 | Previous installer asset and checksum | `test_release.py::test_previous_installer_must_be_the_configured_asset`, `test_previous_installer_must_match_pinned_checksum` |
| N1 | Network text rendered as rich text | `guismoketest::networkNamesAreNotRenderedAsRichText` |
| N2 | SSID lookup not retried | `roamingtest::ssidLookupIsRetriedWhileEmpty` |
| N3 | First connection logged as a roam | `roamingtest::firstConnectionIsNotARoam` |
| N4 | Plain disconnect becomes a failed roam | `roamingtest::localLeaveWithoutFollowUpIsNoRoam`, `failedReconnectAttemptIsAFailedRoam` |
| N5 | Polling and MLME events count one roam twice | `roamingtest::pollingAndLateEventCountOnce` |
| N6 | Roaming state machine gaps | `roamingtest::lateDeauthFromOldApIsIgnored`, `noStaleFlagsAfterAFailedAttempt`, `reauthenticationToTheSameAp` |
| N7 | WPA1 networks without AKM | `ieparsertest::wpa1VendorElement` |
| N8 | Missing AKM names and RSN default | `ieparsertest::sha384AkmsAndDefault` |
| N9 | 80+80 MHz treated as 160 MHz | `ieparsertest::eightyPlusEightyIsNotContiguous` |
| N10 | Interfaces listed only once | `guismoketest::adapterThatComesAndGoesIsFollowed` |
| N11 | Interface switch during a scan | `guismoketest::interfaceSwitchDropsScanAndMeasurement` |
| N12 | Cached results give an empty point | `surveytest::onlyRecentResultsAreUsable` |
| N13 | Save As without extension for names with a dot | `surveytest::saveNameGetsItsExtension` |
| N14 | Smaller UI items | `guismoketest::networkModelKeepsRowsAcrossRescans` (stable rows), `guismoketest::listsSortByValueAndIgnoreCase` (sorting), `diagnosticstest::coverageTextsUseSingularAndPlural` and the plural check in `scripts/translations.sh --check` (plurals) |
| N15 | BSSIDs counted instead of access points | `diagnosticstest::oneAccessPointIsCountedOnce`, `heatmaptest::dualBandAccessPointIsNotSeveral` |
| N16 | Device discovery edge cases | `devicediscoverytest::mdnsInstanceNames` |
| N17 | Measurement time without offset | `surveytest::timesAreSavedInUtc` |
| N18 | Handbook test touches the user config | `handbooktest` (isolated configuration) |
| N19 | Roaming fuzzer never sets `byAp` | `fuzz_roaming` |
| N20 | Language choice ignored under `LC_ALL=C` | `languagetest::cLocaleDoesNotBlockTheChoice` (`languagetest_nl_C_all`) |
| R1 | Speed test ping and upload answers read without a limit | `speedtesttest::endlessPingBodyFails`, `slowPingHitsTheDeadline`, `endlessUploadAnswerFails` |
| R2 | Time graph slows down with very many access points | `signalhistorytest::seriesAreCapped`, `guismoketest::timeGraphCapsLines` |
| R3 | Compressed download counted as more data | `speedtesttest::compressionIsNotRequested`, `gzipAnswerIsNotInflated` |
| R4 | Failed streams reported as a result | `speedtesttest::serverErrorFails`, `rejectedUploadFails`, `redirectFails` |
| R5 | Scans during a speed test | `guismoketest::noScansDuringSpeedTest` |
| R6 | Signal history on the wall clock | `signalhistorytest::monotonicClockCounts` (history fed from `CLOCK_BOOTTIME`) |
| R7 | Jittered cache entries become extra points | `signalhistorytest::cachedBeaconIsNotRepeated` |
| R8 | Live scan without an adapter or while minimised | `guismoketest::timeGraphWithoutAdapter`, `timeGraphFollowsScans` |
| R9 | Stored speed test history not validated | `guismoketest::hostileSpeedTestHistoryIsValidated` |
| R10 | "Via" shows the default route, not the route to the server | `speedtesttest::routeToLoopbackIsLo`, `guismoketest::speedTestRunsAndIsRemembered` |
| R11 | Empty answers make the transfer loop | `speedtesttest::emptyDownloadsDoNotLoop` |
| R12 | Every `dur=` in Server-Timing summed | `speedtesttest::arithmetic` |
| R minor | Rounding before the unit, cancel and destroy in every phase | `guismoketest::speedTextRoundsBeforeChoosingUnit`, `speedtesttest::cancelInEveryPhase`, `destroyWhileRunning` |

Fourth pass, on 1.1.0:

| Finding | Subject | Test |
|---|---|---|
| SEC-1, SEC-2 | Tags in a BSSID or SSID rendered in tooltips | `guismoketest::tagsInAnSsidAreShownInTooltips`, `surveytest::textWhereABssidBelongsIsRefused` |
| SEC-3 | Unasked NetBIOS and mDNS answers accepted | `devicediscoverytest::onlyAnswersToOurQuestionsCount`, `namesFromDnsAreCleaned` |
| SEC-4 | Survey file without limits | `surveytest::surveyThatIsTooLargeIsRefused`, `textWhereABssidBelongsIsRefused`, `diagnosticstest::manyNetworksAndPointsStayFast` |
| SEC-5 | Password in the speed test address | `guismoketest::rateLimitCountsDownOnStart` |
| SEC-6 | Installation check touches settings it did not make | the smoke phase of `container-package.sh` (the user's settings stay untouched) |
| SEC-7 | Device scan starts without a choice | `guismoketest::deviceScanOnOpeningCanBeSwitchedOff` |
| SEC-8 | nl80211 messages and lost events | `nl80211parsetest::messageThatIsTooShortHasNoAttributes`, `guismoketest::lostEventsAreReported` |
| COR-1, COR-2 | Time Graph of one place saved in the survey of another | `guismoketest::timeGraphStaysWithItsSurvey`, `timeGraphComesBackWithTheSurvey` |
| COR-3 | Floor plan that can be saved but not opened | `surveytest::largeFloorPlanIsScaledDown` |
| COR-4 | Network list after a duplicate BSSID | `guismoketest::networkModelSurvivesDuplicates` |
| COR-5 | Del removes a point on another page | `guismoketest::deleteOnlyWorksOnTheSurveyPage` |
| COR-6 | Event list grows without a limit | `guismoketest::eventListIsBounded` |
| COR-7 | Notifications handled inside libnl | `nl80211parsetest::notificationsStayInOrder` |
| COR-8 | Smaller items | `guismoketest::heatmapExportReplacesTheFileAsAWhole`, `damagedFloorPlanKeepsTheOriginalFile`, `unpluggedAdapterDropsTheMeasurement`, `cancelledOpenDoesNotAskAboutChanges`, `ieparsertest::csvFields` |
| REL-1 | Windows installer empties the chosen folder | `test_release.py::test_installer_leaves_other_files_alone`, installer checks in `windows-package.sh` |
| REL-2 | No proof of origin for a download | `test_release.py::test_candidates_of_main_are_attested`, `test_attested_files_are_the_release_files` |
| REL-3 | Windows files bypass the release gate | `test_release.py::test_windows_goes_through_the_release_gate`, `test_windows_build_is_part_of_the_gate`, `test_windows_report_binds_the_files` |
| REL-4 | Unpinned downloads in the build | `test_release.py::test_everything_a_build_downloads_is_pinned` |
| REL-5 | Smaller items in the build scripts | `test_release.py::test_build_helpers_stay_in_their_own_place`, `test_release_bundle_contains_only_verified_candidates` |

Later fixes that guard the same areas:

| Subject | Test |
|---|---|
| Scan start notification from the kernel | `nl80211parsetest::scanNotifications`, `ssq-itest::scanStartIsNotified` |
| Speed test data volume per test | `speedtesttest::dataPerDirectionIsLimited`, `defaultLimitsStayModest`, `limitReachedWithinTheWarmUp`, `arithmetic` (`phaseMbps`) |
| Speed test keeps cookies between tests (429 for the whole session) | `speedtesttest::noCookiesBetweenTests`, `rateLimitIsExplained` |
| Direct scan refused with EBUSY while another scan runs | `scannertest::busyInterfaceWaitsForItsOwnScan`, `ssq-itest::scannerWaitsForScanAlreadyRunning` |
