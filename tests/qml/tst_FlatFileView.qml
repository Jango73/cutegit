import QtQuick 2.12
import QtTest 1.2

// Guards the FILES view against mid-list blank bands exactly like the
// reported one (a hole as high as two file rows between BodySurfacePick.ts
// and RenderFrameStore.ts with 15 modified + 5 untracked files).
// The old delegate rule (expanded = fileName !== relativeName) renders a
// repository-root file 1x high while nested files render 2x high. Mixed
// heights force ListView to reposition rows in place on every sort, filter
// and refresh, which opens blank bands mid-list. Every row must keep the
// same height and tile contiguously while scrolled, refreshed and jumped.
TestCase {
    id: testCase
    name: "FlatFileView"
    when: windowShown
    visible: true
    width: 400
    height: 380

    property string flatFileViewUrl: "../../CuteGit/qml/views/FlatFileView.qml"

    ListModel {
        id: fileModel
    }

    // FlatFileView only reads flatFileModelProxy for display. A QML
    // ListModel exposes the same roles, which is enough to drive layout.
    QtObject {
        id: stubRepository
        property var flatFileModelProxy: fileModel
        function toggleStaged() {}
        function openFiles() {}
    }

    Loader {
        id: viewLoader
        source: testCase.flatFileViewUrl
        width: 400
        height: 380
        onLoaded: {
            item.repository = stubRepository
            item.width = 400
            item.height = 380
        }
    }

    function addRow(file, rel, status) {
        fileModel.append({
            "fileName": file,
            "relativeName": rel,
            "fullName": "/repo/" + rel,
            "status": status,
            "staged": "",
            "changing": false
        })
    }

    function fillFixture() {
        fileModel.clear()
        addRow("WorldReadModels.ts", "backend/src/app/WorldReadModels.ts", "M")
        addRow("BodyFrameTransformResolver.ts", "backend/src/runtime/frames/BodyFrameTransformResolver.ts", "?")
        addRow("SmokeFrameProof.mjs", "backend/src/smoke/SmokeFrameProof.mjs", "?")
        addRow("SurfaceOrders.mjs", "backend/src/smoke/SurfaceOrders.mjs", "M")
        addRow("Continuum-GDD.md", "doc/Continuum-GDD.md", "M")
        addRow("Geostationary-Orbit-Plan.md", "doc/Geostationary-Orbit-Plan.md", "M")
        addRow("General.md", "doc/backend-todo/General.md", "M")
        addRow("FrameNotes.md", "doc/frames/FrameNotes.md", "?")
        addRow("General.md", "doc/frontend-todo/General.md", "M")
        addRow("BodySurfacePick.ts", "frontend/src/gui/world/interaction/BodySurfacePick.ts", "M")
        addRow("README.md", "README.md", "M")
        addRow("RenderFrameStore.ts", "frontend/src/gui/world/render/RenderFrameStore.ts", "M")
        addRow("RenderPositionHelpers.ts", "frontend/src/gui/world/render/RenderPositionHelpers.ts", "M")
        addRow("RenderRestingSurfacePosition.ts", "frontend/src/gui/world/render/RenderRestingSurfacePosition.ts", "M")
        addRow("BuildSiteLayer.ts", "frontend/src/gui/world/scene/BuildSiteLayer.ts", "M")
        addRow("StructureLayer.ts", "frontend/src/gui/world/system/StructureLayer.ts", "M")
        addRow("SystemBodyLayer.ts", "frontend/src/gui/world/system/SystemBodyLayer.ts", "M")
        addRow("SystemOrbitPolicy.ts", "frontend/src/gui/world/system/SystemOrbitPolicy.ts", "M")
        addRow("SmokeTestProof.ts", "frontend/src/smoke/gui/SmokeTestProof.ts", "?")
        addRow("FrameTransform.ts", "shared/FrameTransform.ts", "M")
        addRow("geostationary-proof-harness.mjs", "tests/geostationary-proof-harness.mjs", "?")
    }

    function delegatesByFullName(view) {
        var found = {}
        var children = view.contentItem.children
        for (var i = 0; i < children.length; i++) {
            var d = children[i]
            if (d && d.objectName !== undefined
                    && d.objectName.indexOf("FlatFileView.delegate.") === 0
                    && d.fullName !== undefined) {
                found[d.fullName] = d
            }
        }
        return found
    }

    function modelRowByFullName(full) {
        for (var i = 0; i < fileModel.count; i++) {
            if (fileModel.get(i).fullName === full)
                return i
        }
        return -1
    }

    // Full layout check, side-effect free so it can be polled until the
    // view settles. A persistent hole fails even after settling.
    function checkAll(view) {
        var report = ""
        var ok = true
        var byName = delegatesByFullName(view)
        var instantiated = Object.keys(byName).length
        var geo = "height=" + view.height + " contentY=" + view.contentY
            + " contentHeight=" + view.contentHeight + " count=" + view.count
            + " model=" + fileModel.count + " instantiated=" + instantiated
        if (view.count !== fileModel.count)
            return { ok: false, dump: "count " + view.count + " != model " + fileModel.count + " | " + geo }
        if (instantiated === 0)
            return { ok: false, dump: "no delegate instantiated at all | " + geo }
        // Every row keeps the same height, including repository-root files.
        var rowH = -1
        for (var key in byName) {
            if (rowH < 0)
                rowH = byName[key].height
            else if (Math.abs(byName[key].height - rowH) > 1) {
                ok = false
                report += "MIXED HEIGHTS: " + byName[key].primaryText + " is "
                    + byName[key].height + " vs " + rowH + "\n"
            }
        }
        var top = view.contentY
        var bottom = view.contentY + view.height
        // Every viewport-intersecting delegate shows its model row.
        for (var name in byName) {
            var item = byName[name]
            if (item.y < bottom && item.y + item.height > top) {
                var row = modelRowByFullName(name)
                if (row < 0) {
                    ok = false
                    report += "ORPHAN delegate for " + name + "\n"
                } else if (item.primaryText !== fileModel.get(row).fileName) {
                    ok = false
                    report += "MISMATCH at y=" + item.y + ": shows " + item.primaryText + "\n"
                }
            }
        }
        // Viewport-intersecting delegates tile without gaps, and they cover
        // the viewport down to its bottom edge (or to the last row).
        var visible = []
        for (var shown in byName) {
            var candidate = byName[shown]
            if (candidate.y < bottom && candidate.y + candidate.height > top)
                visible.push(candidate)
        }
        visible.sort(function(a, b) { return a.y - b.y })
        if (visible.length === 0) {
            ok = false
            report += "viewport [" + top + ", " + bottom + "] has no delegate\n"
        } else {
            if (visible[0].y > top + 1) {
                ok = false
                report += "TOP GAP: first delegate at y=" + visible[0].y + "\n"
            }
            for (var k = 1; k < visible.length; k++) {
                var gapStart = visible[k - 1].y + visible[k - 1].height
                var gapEnd = visible[k].y
                if (gapEnd - gapStart > 1) {
                    ok = false
                    report += "GAP of ~" + Math.round((gapEnd - gapStart) / visible[k].height)
                        + " row(s) between y=" + visible[k - 1].y + " and y=" + gapEnd + "\n"
                }
            }
            var last = visible[visible.length - 1]
            var lastRow = modelRowByFullName(last.fullName)
            if (last.y + last.height < bottom - 1 && lastRow !== fileModel.count - 1) {
                ok = false
                report += "BOTTOM GAP: last delegate ends at " + (last.y + last.height) + "\n"
            }
        }
        return { ok: ok, dump: (report === "" ? "contiguous" : report) + " | " + geo }
    }

    function pollContiguous(view, phase) {
        var res = { ok: false, dump: "never evaluated" }
        for (var attempt = 0; attempt < 60; attempt++) {
            res = checkAll(view)
            if (res.ok) {
                // Heights settle asynchronously after data arrives: a first
                // pass can catch a stale pre-collapse frame, so confirm.
                wait(200)
                res = checkAll(view)
                if (res.ok)
                    break
            } else {
                wait(50)
            }
        }
        verify(res.ok, phase + ":\n" + res.dump)
    }

    function init() {
        // No clear-and-refill here: a synchronous clear plus bulk refill
        // while scrolled never happens in production (refreshes are
        // incremental) and needlessly exercises the ListView
        // position-restore path. Fill once, reset the scroll otherwise.
        if (fileModel.count === 0)
            fillFixture()
        if (viewLoader.item)
            viewLoader.item.contentY = 0
    }

    // Sorted height signature of the instantiated delegates: "n=<count>"
    // plus contentY, content height and count, plus the sorted heights, or
    // a marker when the repository-root row has no delegate yet.
    function heightsSignature(view) {
        var byName = delegatesByFullName(view)
        var count = Object.keys(byName).length
        var head = "n=" + count + "@y=" + Math.round(view.contentY)
            + "@h=" + Math.round(view.contentHeight) + "@c=" + view.count
        if (byName["/repo/README.md"] === undefined)
            return head + ":<no-root>"
        var heights = []
        for (var key in byName)
            heights.push(byName[key].height)
        if (heights.length < 2)
            return head + ":<single>"
        heights.sort(function(a, b) { return a - b })
        return head + ":" + heights.join("|")
    }

    function test_rows_haveUniformHeight() {
        var view = viewLoader.item
        verify(view !== null, "FlatFileView loads")
        tryVerify(function() { return view.count === 21 }, 2000, "model shows 21 rows")
        view.contentY = 250
        // Wait for a stable signature instead of trusting one frame: heights
        // bound to model data settle a few frames after the rows arrive.
        var previous = ""
        var repeat = 0
        var stable = ""
        var history = []
        for (var attempt = 0; attempt < 80; attempt++) {
            var current = heightsSignature(view)
            if (history.length < 12)
                history.push(current)
            if (current !== "" && current === previous) {
                repeat++
                if (repeat >= 4) {
                    stable = current
                    break
                }
            } else {
                repeat = 0
            }
            previous = current
            wait(100)
        }
        verify(stable !== "" && stable.indexOf("<no-root>") === -1 && stable.indexOf("<single>") === -1,
            "row heights settle with the root row present, history:\n" + history.join("\n"))
        var heightsPart = stable.split(":")[1]
        var parts = heightsPart.split("|")
        for (var i = 1; i < parts.length; i++)
            compare(parts[i], parts[0], "uniform row height, got " + heightsPart)
        pollContiguous(view, "rows tile uniformly around the reported hole zone")
    }

    function test_refreshStorm_whileScrolled() {
        var view = viewLoader.item
        view.contentY = 250
        // Live refresh burst while scrolled: removals, insertions, moves.
        fileModel.remove(1, 1)
        addRow("WorldSitesDto.ts", "frontend/src/types/WorldSitesDto.ts", "M")
        fileModel.move(17, 4, 1)
        fileModel.remove(12, 1)
        addRow("LiveBinaryProto.ts", "shared/LiveBinaryProto.ts", "M")
        fileModel.setProperty(6, "status", "M")
        pollContiguous(view, "rows stay contiguous through a refresh storm")
        compare(view.count, fileModel.count, "view follows model count")
    }

    function test_scrollJumps_topBottomMiddle() {
        var view = viewLoader.item
        view.positionViewAtBeginning()
        pollContiguous(view, "top after jump")
        view.positionViewAtEnd()
        pollContiguous(view, "bottom after jump")
        view.positionViewAtIndex(10, ListView.Center)
        pollContiguous(view, "middle after jump")
    }
}
