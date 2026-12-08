import QtQuick 2.12
import QtTest 1.2
import GraphLaneTest 1.0

// Guards the GRAPH view against wrong lanes exactly like the reported bug
// (lanes showing anything on a big repository): every delegate must show
// the lane data of its own model row, from the first row to the last one,
// while scrolling. The fixture below is a compact hand-laid topology with a
// ghost line, a fork, parallel lanes, a merge and a join, following the
// documented lane rules. The view under test is the real GraphView.qml with
// its real LogView delegate and GraphGutter, driven through a C++ model
// exposing the same roles as CGraphModel.
TestCase {
    id: testCase
    name: "GraphLanes"
    when: windowShown
    visible: true
    width: 400
    height: 300

    property string graphViewUrl: "../../CuteGit/qml/views/GraphView.qml"

    // Reference copy of the fixture: the source of truth the UI is checked
    // against, independently of what the model reports back.
    property var expectedRows: []

    GraphLaneTestHelper {
        id: helper
    }

    Loader {
        id: viewLoader
        source: testCase.graphViewUrl
        width: 400
        height: 300
        onLoaded: {
            item.model = helper.graphModel
            item.width = 400
            item.height = 300
        }
    }

    function addRow(commitId, lane, verticals, connections, workingTree) {
        expectedRows.push({
            "commitId": commitId,
            "lane": lane,
            "verticals": verticals,
            "connections": connections
        })
        helper.addRow(commitId, lane, verticals, connections, workingTree === true)
    }

    // Ghost, merge of M3 and F2, fork of F2, parallel lanes, join on M0.
    // Verticals are [lane, topAtDot, bottomAtDot], connections are
    // [fromLane, toLane, colorLane], laid out by hand from the lane rules.
    function fillFixture() {
        expectedRows = []
        helper.reset()
        addRow("WORKING_TREE", 0, [[0, true, false]], [], true)
        addRow("merge-commit", 0, [[1, true, false], [0, false, false]], [[0, 1, 1]], false)
        addRow("main-commit-3", 0, [[0, false, false], [1, false, false]], [], false)
        addRow("main-commit-2", 0, [[0, false, false], [1, false, false]], [], false)
        addRow("feature-commit-2", 1, [[1, false, false], [0, false, false]], [], false)
        addRow("main-commit-1", 0, [[0, false, false], [1, false, false]], [], false)
        addRow("feature-commit-1", 1, [[1, false, false], [0, false, false]], [], false)
        addRow("feature-commit-0", 1, [[1, false, false], [0, false, false]], [], false)
        addRow("main-commit-0", 0, [[1, false, true], [0, false, true]], [[1, 0, 1]], false)
    }

    function expectedRow(commitId) {
        for (var i = 0; i < expectedRows.length; i++) {
            if (expectedRows[i].commitId === commitId)
                return expectedRows[i]
        }
        return null
    }

    // Element-wise comparison of nested lane arrays.
    function laneArraysEqual(first, second) {
        if (first === undefined || second === undefined)
            return first === second
        if (first.length !== second.length)
            return false
        for (var i = 0; i < first.length; i++) {
            var a = first[i]
            var b = second[i]
            if (a === undefined || b === undefined || a.length !== b.length)
                return false
            for (var j = 0; j < a.length; j++) {
                if (a[j] !== b[j])
                    return false
            }
        }
        return true
    }

    function findGutter(item) {
        if (item === null || item === undefined)
            return null
        if (item.commitLane !== undefined && item.laneWidth !== undefined && item.verticals !== undefined)
            return item
        var children = item.children
        if (children === undefined)
            return null
        for (var i = 0; i < children.length; i++) {
            var found = findGutter(children[i])
            if (found !== null)
                return found
        }
        return null
    }

    // Side-effect free so it can be polled until the view settles. Checks
    // every instantiated delegate against its reference row: the UI must
    // show the lane data of its own row, with a drawn gutter.
    function checkVisibleLanes(view) {
        var report = ""
        var ok = true
        var children = view.contentItem.children
        var instantiated = 0
        for (var i = 0; i < children.length; i++) {
            var item = children[i]
            if (item === null || item === undefined || item.commitId === undefined)
                continue
            instantiated++
            var expected = expectedRow(item.commitId)
            if (expected === null) {
                ok = false
                report += "ORPHAN delegate showing " + item.commitId + "\n"
                continue
            }
            if (item.graphCommitLane !== expected.lane) {
                ok = false
                report += "ROW " + expected.commitId + " lane " + item.graphCommitLane + " != expected " + expected.lane + "\n"
            }
            if (item.graphCommitLane < 0) {
                ok = false
                report += "ROW " + expected.commitId + " has no lane\n"
            }
            if (!laneArraysEqual(item.graphVerticals, expected.verticals)) {
                ok = false
                report += "ROW " + expected.commitId + " verticals differ from expected\n"
            }
            if (!laneArraysEqual(item.graphConnections, expected.connections)) {
                ok = false
                report += "ROW " + expected.commitId + " connections differ from expected\n"
            }
            var ownLaneShown = false
            for (var v = 0; v < item.graphVerticals.length; v++) {
                if (item.graphVerticals[v][0] === item.graphCommitLane)
                    ownLaneShown = true
            }
            if (!ownLaneShown) {
                ok = false
                report += "ROW " + expected.commitId + " misses its own lane segment\n"
            }
            var gutter = findGutter(item)
            if (gutter === null) {
                ok = false
                report += "ROW " + expected.commitId + " has no drawn gutter\n"
            } else {
                if (gutter.commitLane !== expected.lane
                        || !laneArraysEqual(gutter.verticals, expected.verticals)
                        || !laneArraysEqual(gutter.connections, expected.connections)) {
                    ok = false
                    report += "ROW " + expected.commitId + " gutter does not match expected\n"
                }
            }
        }
        if (instantiated === 0) {
            ok = false
            report += "no graph delegate instantiated at all\n"
        }
        if (view.count !== expectedRows.length) {
            ok = false
            report += "count " + view.count + " != expected " + expectedRows.length + "\n"
        }
        return { ok: ok, dump: (report === "" ? "lanes match" : report) }
    }

    function pollLanes(view, phase) {
        var res = { ok: false, dump: "never evaluated" }
        for (var attempt = 0; attempt < 60; attempt++) {
            res = checkVisibleLanes(view)
            if (res.ok) {
                wait(200)
                res = checkVisibleLanes(view)
                if (res.ok)
                    break
            } else {
                wait(50)
            }
        }
        verify(res.ok, phase + ":\n" + res.dump)
    }

    function init() {
        if (expectedRows.length === 0)
            fillFixture()
        if (viewLoader.item)
            viewLoader.item.positionViewAtBeginning()
    }

    function test_gutterShowsModelLanes() {
        var view = viewLoader.item
        verify(view !== null, "GraphView loads")
        tryVerify(function() { return view.count === 9 }, 2000, "graph shows 9 rows")
        pollLanes(view, "lanes match at the top")
    }

    function test_scrollShowsLanesEverywhere() {
        var view = viewLoader.item
        for (var row = 0; row < expectedRows.length; row++) {
            view.positionViewAtIndex(row, ListView.Center)
            pollLanes(view, "lanes match around row " + row)
        }
        view.positionViewAtEnd()
        pollLanes(view, "lanes match at the bottom")
        view.positionViewAtBeginning()
        pollLanes(view, "lanes match back at the top")
    }
}
