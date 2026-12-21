import QtQuick
import QtQuick.Layouts
import "i18n.js" as I18n
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasma5support as Plasma5Support
import org.kde.plasma.components as PlasmaComponents
import org.kde.kirigami as Kirigami

PlasmoidItem {
    id: root

    signal sampleUpdated()

    property string server: Plasmoid.configuration.server || "127.0.0.1:2812"
    property int interval: Math.max(5, Number(Plasmoid.configuration.interval || 10))
    property string helper: Plasmoid.configuration.helper || "leto_monitor_query"
    property string queryNonce: "0"
    property string queryCommand: helper + " " + shellQuote(server) + " '' '' " + queryNonce
    property double monitorStartedAt: Date.now()
    property int elapsedSeconds: 0
    property real downloadRate: 0
    property real uploadRate: 0
    property string connectionCount: "--"
    property string cpuLoad: "--"
    property string status: tr("waiting")
    property bool serverOnline: false
    property real previousDownloadBytes: -1
    property real previousUploadBytes: -1
    property double previousSampleTime: 0
    property var downloads: []
    property var uploads: []
    property int sampleCount: 0

    toolTipMainText: serverOnline ? tr("monitor") : tr("offlineTitle")
    toolTipSubText: status + "\n" + tr("started") + " " + startedAtText(true) +
                    " (" + tr("activeFor") + " " + elapsedText() + ")"

    function tr(key) {
        return I18n.tr(key, Qt.locale().name)
    }

    function shellQuote(value) {
        return "'" + String(value).replace(/'/g, "'\\''") + "'"
    }

    function rateText(value) {
        if (value < 1) {
            var bytes = value * 1024
            return (bytes < 10 ? bytes.toFixed(1) : bytes.toFixed(0)) + " B/s"
        }
        if (value < 1024) return value.toFixed(1) + " KiB/s"
        return (value / 1024).toFixed(1) + " MiB/s"
    }

    function axisText(value) {
        if (value < 1) {
            var bytes = value * 1024
            return (bytes < 10 ? bytes.toFixed(1) : bytes.toFixed(0)) + " B/s"
        }
        if (value < 1024) return value.toFixed(1) + " KiB/s"
        return (value / 1024).toFixed(1) + " MiB/s"
    }

    function elapsedText() {
        var days = Math.floor(elapsedSeconds / 86400)
        var hours = Math.floor((elapsedSeconds % 86400) / 3600)
        var minutes = Math.floor((elapsedSeconds % 3600) / 60)
        var seconds = elapsedSeconds % 60
        function twoDigits(value) { return value < 10 ? "0" + value : String(value) }
        return (days > 0 ? days + root.tr("dayShort") + " " : "") + twoDigits(hours) + ":" +
               twoDigits(minutes) + ":" + twoDigits(seconds)
    }

    function startedAtText(withYear) {
        var started = new Date(monitorStartedAt)
        function twoDigits(value) { return value < 10 ? "0" + value : String(value) }
        var date = twoDigits(started.getDate()) + "/" + twoDigits(started.getMonth() + 1)
        if (withYear) date += "/" + started.getFullYear()
        return date + " " + twoDigits(started.getHours()) + ":" + twoDigits(started.getMinutes())
    }

    function markOffline(message) {
        if (serverOnline) {
            downloads = []
            uploads = []
        }
        serverOnline = false
        downloadRate = 0
        uploadRate = 0
        connectionCount = "--"
        cpuLoad = "--"
        previousDownloadBytes = -1
        previousUploadBytes = -1
        previousSampleTime = 0
        status = message
        sampleUpdated()
    }

    function parseSample(line) {
        var fields = line.trim().split("\t")
        if (fields.length < 5 || fields[0] !== "OK") {
            if (fields[0] === "ERROR" && fields[1] === "CONNECT")
                markOffline(tr("connectError"))
            else if (fields[0] === "ERROR" && fields[1] === "STATS")
                markOffline(tr("statsError"))
            else
                markOffline(fields.length > 1 ? fields.slice(1).join(" ") : tr("noResponse"))
            return
        }
        serverOnline = true
        cpuLoad = fields[1]
        connectionCount = fields[2]
        var now = Date.now()
        var downloaded = Number(fields[3])
        var uploaded = Number(fields[4])
        if (previousSampleTime > 0 && now > previousSampleTime &&
                downloaded >= previousDownloadBytes && uploaded >= previousUploadBytes) {
            var seconds = (now - previousSampleTime) / 1000
            downloadRate = (downloaded - previousDownloadBytes) / seconds / 1024
            uploadRate = (uploaded - previousUploadBytes) / seconds / 1024
        } else {
            downloadRate = 0
            uploadRate = 0
        }
        previousDownloadBytes = downloaded
        previousUploadBytes = uploaded
        previousSampleTime = now
        status = tr("connectedTo") + " " + server
        downloads = downloads.concat([downloadRate]).slice(-60)
        uploads = uploads.concat([uploadRate]).slice(-60)
        sampleCount++
        sampleUpdated()
    }

    compactRepresentation: Item {
        id: compactItem
        implicitWidth: 58
        implicitHeight: Kirigami.Units.iconSizes.smallMedium
        Layout.minimumWidth: implicitWidth
        Layout.preferredWidth: implicitWidth
        Layout.minimumHeight: implicitHeight

        Canvas {
            id: miniGraph
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.margins: 2
            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                if (!root.serverOnline) {
                    var cy = height / 2
                    ctx.fillStyle = "#d32f2f"
                    ctx.beginPath(); ctx.arc(8, cy, Math.min(5, cy - 1), 0, Math.PI * 2); ctx.fill()
                    ctx.strokeStyle = "#ffffff"; ctx.lineWidth = 1.4
                    ctx.beginPath(); ctx.moveTo(6, cy - 2); ctx.lineTo(10, cy + 2)
                    ctx.moveTo(10, cy - 2); ctx.lineTo(6, cy + 2); ctx.stroke()
                    ctx.fillStyle = "#ff5252"; ctx.font = "bold 8px sans-serif"
                    ctx.textAlign = "left"; ctx.textBaseline = "middle"
                    ctx.fillText(root.tr("offlineShort"), 17, cy)
                    return
                }
                ctx.strokeStyle = Qt.rgba(0.6, 0.65, 0.68, 0.45)
                ctx.lineWidth = 1
                ctx.beginPath()
                ctx.moveTo(0, height - 1)
                ctx.lineTo(width, height - 1)
                ctx.stroke()
                var maxValue = 0
                for (var i = 0; i < root.downloads.length; i++)
                    maxValue = Math.max(maxValue, root.downloads[i], root.uploads[i])
                maxValue = maxValue > 0 ? maxValue * 1.1 : 1 / 1024
                function draw(values, color) {
                    if (values.length < 2) return
                    ctx.strokeStyle = color
                    ctx.lineWidth = 1.2
                    ctx.beginPath()
                    for (var j = 0; j < values.length; j++) {
                        var x = width * j / (values.length - 1)
                        var y = height - 1 - (height - 2) * values[j] / maxValue
                        if (j === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y)
                    }
                    ctx.stroke()
                }
                draw(root.downloads, "#3daee9")
                draw(root.uploads, "#f47750")
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            onClicked: root.expanded = !root.expanded
        }
        Connections {
            target: root
            function onSampleUpdated() { miniGraph.requestPaint() }
        }
    }

    fullRepresentation: ColumnLayout {
        Layout.preferredWidth: 300
        Layout.preferredHeight: 225
        spacing: 5

        PlasmaComponents.Label {
            text: root.tr("trafficTitle")
            Layout.alignment: Qt.AlignHCenter
            font.pointSize: 12
        }
        PlasmaComponents.Label {
            text: root.tr("started") + " " + root.startedAtText(true) + " • " +
                  root.tr("activeFor") + " " + root.elapsedText()
            Layout.fillWidth: true
            elide: Text.ElideRight
            font.pointSize: 8
            horizontalAlignment: Text.AlignHCenter
        }

        Canvas {
            id: graph
            Layout.fillWidth: true
            Layout.fillHeight: true
            property int padLeft: 48
            property int padRight: 5
            property int padTop: 7
            property int padBottom: 5
            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                var left = padLeft, right = width - padRight
                var top = padTop, bottom = height - padBottom
                var maxValue = 0
                for (var i = 0; i < root.downloads.length; i++)
                    maxValue = Math.max(maxValue, root.downloads[i], root.uploads[i])
                maxValue = maxValue > 0 ? maxValue * 1.12 : 1 / 1024
                ctx.font = "10px sans-serif"
                ctx.textAlign = "right"
                for (var g = 0; g <= 4; g++) {
                    var y = bottom - (bottom - top) * g / 4
                    ctx.strokeStyle = Qt.rgba(0.6, 0.65, 0.68, 0.35)
                    ctx.beginPath(); ctx.moveTo(left, y); ctx.lineTo(right, y); ctx.stroke()
                    var value = maxValue * g / 4
                    ctx.fillStyle = "#d0d7de"
                    ctx.fillText(root.axisText(value), left - 4, y + 3)
                }
                function draw(values, color) {
                    if (values.length < 2) return
                    ctx.strokeStyle = color; ctx.lineWidth = 1.4; ctx.beginPath()
                    for (var j = 0; j < values.length; j++) {
                        var x = left + (right - left) * j / (values.length - 1)
                        var py = bottom - (bottom - top) * values[j] / maxValue
                        if (j === 0) ctx.moveTo(x, py); else ctx.lineTo(x, py)
                    }
                    ctx.stroke()
                }
                draw(root.downloads, "#3daee9")
                draw(root.uploads, "#f47750")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            PlasmaComponents.Label { text: "▌ " + root.tr("downloadRate"); color: "#3daee9"; Layout.fillWidth: true }
            PlasmaComponents.Label { text: root.rateText(root.downloadRate) }
        }
        RowLayout {
            Layout.fillWidth: true
            PlasmaComponents.Label { text: "▌ " + root.tr("uploadRate"); color: "#f47750"; Layout.fillWidth: true }
            PlasmaComponents.Label { text: root.rateText(root.uploadRate) }
        }
        PlasmaComponents.Label {
            text: root.tr("connections") + " " + root.connectionCount + "   CPU: " + root.cpuLoad +
                  "%   " + root.tr("samples") + " " + root.sampleCount
            Layout.alignment: Qt.AlignHCenter
            font.pointSize: 9
        }
        PlasmaComponents.Label {
            text: root.status
            Layout.fillWidth: true
            elide: Text.ElideMiddle
            font.pointSize: 8
            opacity: 0.7
        }
        Connections {
            target: root
            function onSampleUpdated() { graph.requestPaint() }
        }
    }

    Plasma5Support.DataSource {
        id: source
        engine: "executable"
        interval: 0
        onNewData: (sourceName, data) => {
            if (data.stdout) root.parseSample(data.stdout)
            else if (data.stderr) root.markOffline(root.tr("helperError") + ": " + data.stderr)
        }
    }

    Timer {
        interval: root.interval * 1000
        repeat: true
        running: true
        onTriggered: {
            var previousCommand = root.queryCommand
            root.queryNonce = Date.now().toString()
            source.disconnectSource(previousCommand)
            source.connectSource(root.queryCommand)
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: true
        onTriggered: root.elapsedSeconds = Math.floor((Date.now() - root.monitorStartedAt) / 1000)
    }

    Component.onCompleted: source.connectSource(queryCommand)

}
