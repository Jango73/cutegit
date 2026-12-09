# Review — ghost-lane snapshot/notify fix (uncommitted working tree vs 4b9b29d)

Scope: `CuteGit/sources/CGraphModel.h`, `CuteGit/sources/CGraphModel.cpp` (SGraphLaneSnapshot, snapshotLaneData, changedLanePositions, notifyLaneChanges, prepareLines notification, layoutLoadedLines refactor) and `tests/startup/test-startup.cpp` (graphView_resetToMixed_rebuildsGhostLaneStraight plus waitGraphSettled / createLinearFixtureRepository / findGhostDelegate helpers). The fix direction is correct: prepareLines() mutated loaded rows in place without notification, so snapshotting before the in-place relayout and emitting dataChanged afterwards closes the stale-delegate root cause, and the layoutLoadedLines refactor removes the previous inline snapshot/diff duplication. Production binding order is respected in the new test (model bound and window shown before refreshGraph, lines 708-711). No header inclusion cycle is introduced (CGraphLine is only forward-declared for a pointer/reference parameter, no new Q_PROPERTY), no globals and no new third-party dependencies are added, and names follow the existing prefix conventions.

## Critical

No critical issues found.

## Major

- [x] #1 `CuteGit/sources/CGraphModel.cpp:619` — layoutLoadedLines still emits one whole-range dataChanged(0, count-1) while the new notifyLaneChanges() notifies per changed row, so the two in-place-relayout paths have inconsistent notification granularity and the whole-range emission contradicts the no-op-relayout flicker comment above it; reuse notifyLaneChanges(lGraphLines, tSnapshot) in layoutLoadedLines for per-row precision and a single notification helper.
- [x] #2 `tests/startup/test-startup.cpp:716` — the readGitHistory lambda re-implements the git-log parsing already written inline in the scroll test (lines 488-507: split on newline, split tokens, takeFirst commit id, insert parents map), so the same ~25-line oracle parser now exists twice; factor one shared parseGitHistory helper and reuse it in both tests.
- [x] #3 `tests/startup/test-startup.cpp:778` — the verifyStep/pollStep lambdas of the new reset test duplicate the identically shaped verifyStep (line 532) and pollStep (line 584) lambdas of the scroll test (elapsed-timer loop with QTest::qWait(50) retrying verifyLoadedGraphView until empty); promote one shared pollVerify helper instead of copying the polling loop per test.

## Minor

- [x] #4 `CuteGit/sources/CGraphModel.cpp:73` — the `iIndex >= tSnapshot.lLanes.count()` branch of changedLanePositions is dead in both current call sites because the snapshot is always taken from the same list instance just before relayout with equal length; either drop the branch or document which future caller grows the list after snapshotting.
- [x] #5 `CuteGit/sources/CGraphModel.cpp:619` — the `m_lLines.count() > 0` guard is redundant with the early return on empty lGraphLines at line 595 given this model only holds graph lines, so the condition can never be false at that point; simplify to the emptiness of the changed-positions list.
- [x] #6 `tests/startup/test-startup.cpp:851` — the ghost expectation hardcodes the lane signature QString("0|0,1,0|") twice in a row (delegateLaneSignature at line 851 and gutter laneSignature at lines 856-859) instead of deriving it once from the git-oracle model data, so a future lane-encoding change breaks two literals; bind one expected variable from the model/oracle and compare both views against it.
- [x] #7 `tests/startup/test-startup.cpp:833` — the post-reset pRepository->refreshGraph() call is an explicit test reload while production reloads through GraphTab loadData on tab reshow, which is documented in the comment but still a deviation from the production trigger chain; acceptable as is, noted only so a future GraphTab-level test covers the actual trigger.
- [x] #8 `tests/startup/test-startup.cpp:2065` — the test file already exceeds the 1000-line source-file limit (now 2100+ lines) and this change adds ~350 more without splitting by responsibility; consider moving the lane/oracle/fixture helpers into a shared test helper module on the next test refactor.
