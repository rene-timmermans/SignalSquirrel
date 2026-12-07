# Review regressions

Every finding of a code review keeps a test that fails when the bug comes back.
The tests listed here are part of `ctest`, the integration tests or the release
gate tests, so they run with every change and before every release.

Rules:

- A fix for a review finding adds or extends a test, and lists it here.
- A test listed here is never removed or skipped; change it only together with
  the behaviour it guards, and update this table.
- A finding without an automatic test stays marked as a gap until it has one.

Reviews: first pass on v0.4.1 (S, B, C), second pass on v0.4.2 (N).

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
| B8 | Unsaved changes lost on language restart | **gap**: dialog flow, manual check only |
| B9 | Combo label broken by `%1` in an SSID | **gap** |
| B10 | Channel ranking not a strict weak ordering | `channelplantest::rankingIsTransitive` |
| B11 | Channel span without a centre frequency | `channelplantest::spanWithoutChannelNumber`, `surveytest::extremeIdsAndCentres` |
| B12 | Non deterministic diagnostics | `diagnosticstest::ftCheckDoesNotDependOnOrder` |
| B13 | Ping pong roaming false positive | `diagnosticstest::noPingPongWithUnknownAccessPoints` |
| B14 | `std::clamp` with hi < lo in the legend | `heatmaptest::legendNarrowerThanItsLabels` |
| B15 | Security label and score disagree | `ieparsertest::securityLabels` |
| B16 | Polling cost and unbounded event list | **gap** |
| C1 | Concurrency group collision with fork PRs | **gap**: workflow configuration |
| C2 | Actions pinned by mutable tag | **gap**: workflow configuration |
| C3 | `bash -n` only checks the first script | **gap**: workflow configuration |
| C4 | Publish gate does not require main | **gap**: workflow configuration (the draft side: `test_release.py::test_draft_never_tags_stale_main_build`) |
| C5 | Previous installer asset and checksum | `test_release.py::test_previous_installer_must_be_the_configured_asset`, `test_previous_installer_must_match_pinned_checksum` |
| N1 | Network text rendered as rich text | `guismoketest::networkNamesAreNotRenderedAsRichText` |
| N2 | SSID lookup not retried | **gap** |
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
| N14 | Smaller UI items | `guismoketest::networkModelKeepsRowsAcrossRescans` (stable rows); plurals and sorting: **gap** |
| N15 | BSSIDs counted instead of access points | `diagnosticstest::oneAccessPointIsCountedOnce`, `heatmaptest::dualBandAccessPointIsNotSeveral` |
| N16 | Device discovery edge cases | `devicediscoverytest::mdnsInstanceNames` |
| N17 | Measurement time without offset | `surveytest::timesAreSavedInUtc` |
| N18 | Handbook test touches the user config | `handbooktest` (isolated configuration) |
| N19 | Roaming fuzzer never sets `byAp` | `fuzz_roaming` |
| N20 | Language choice ignored under `LC_ALL=C` | `languagetest::cLocaleDoesNotBlockTheChoice` (`languagetest_nl_C_all`) |

Later fixes that guard the same areas:

| Subject | Test |
|---|---|
| Scan start notification from the kernel | `nl80211parsetest::scanNotifications`, `ssq-itest::scanStartIsNotified` |
| Direct scan refused with EBUSY while another scan runs | `scannertest::busyInterfaceWaitsForItsOwnScan`, `ssq-itest::scannerWaitsForScanAlreadyRunning` |
