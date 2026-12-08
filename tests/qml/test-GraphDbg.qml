import QtQuick 2.12
import QtTest 1.2

TestCase {
    id: testCase
    name: "GraphDbg"
    when: windowShown
    visible: true
    width: 400
    height: 300

    ListModel {
        id: graphModel
    }

    Loader {
        id: viewLoader
        source: "../../CuteGit/qml/views/GraphView.qml"
        width: 400
        height: 300
        onLoaded: {
            item.model = graphModel
        }
    }

    function test_debug() {
        graphModel.append({
            "commitId": "aaa",
            "isWorkingTree": false,
            "author": "probe",
            "date": "yesterday",
            "message": "aaa",
            "fullMessage": "aaa",
            "labels": [],
            "messageIsComplete": true,
            "markedAsDiffFrom": false,
            "markedAsDiffTo": false,
            "graphCommitLane": 0,
            "graphVerticals": [[0, true, false], [1, false, false]],
            "graphConnections": [[0, 1, 1]]
        })
        var view = viewLoader.item
        verify(view !== null, "view loads")
        tryVerify(function() { return view.count === 1 }, 2000, "one row")
        var item = null
        tryVerify(function() {
            item = findChild(view, "root.delegate.0")
            return item !== null
        }, 2000, "delegate exists")
        var stored = graphModel.get(0).graphVerticals
        verify(true, "storedLen=" + stored.length + " stored00=" + stored[0][0]
            + " itemLen=" + item.graphVerticals.length + " item00=" + item.graphVerticals[0][0]
            + " lane=" + item.graphCommitLane + " connLen=" + item.graphConnections.length)
    }
}
