import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: win
    width: 1120
    height: 760
    minimumWidth: 820
    minimumHeight: 590
    visible: true
    title: qsTr("Chiroprinter")
    readonly property var colors: backend.themes.find(entry => entry.id === backend.themeId) || backend.themes[0]
    readonly property color backgroundColor: colors.background
    readonly property color surfaceColor: colors.surface
    readonly property color alternateColor: colors.background
    readonly property color tableHeaderColor: colors.header
    readonly property color activeColor: Qt.tint(colors.header, Qt.alpha(colors.accent, colors.light ? 0.12 : 0.16))
    readonly property color gridColor: colors.grid
    readonly property color foregroundColor: colors.text
    readonly property color secondaryColor: colors.secondary
    readonly property color selectionColor: colors.accent
    readonly property color editColor: colors.edit
    readonly property color copyColor: colors.copy
    readonly property color dangerColor: colors.remove
    color: backgroundColor
    palette.window: backgroundColor
    palette.windowText: foregroundColor
    palette.base: surfaceColor
    palette.alternateBase: alternateColor
    palette.button: tableHeaderColor
    palette.buttonText: foregroundColor
    palette.text: foregroundColor
    palette.placeholderText: secondaryColor
    palette.highlight: selectionColor
    palette.highlightedText: colors.highlightText
    palette.mid: colors.outline
    palette.toolTipBase: tableHeaderColor
    palette.toolTipText: foregroundColor
    Overlay.modal: Rectangle { color: "#a014151c" }

    property int mode: 0
    property int stage: 0
    property string branchId: ""
    property var queued: []
    property var results: []
    property var selected: Object.create(null)
    property var reviewJobs: []
    property bool autoQuery: true
    property bool batchBusy: false
    readonly property int countFinished: results.filter(row => row.done).length
    property string currentBarcode: ""
    property string batchNote: ""
    readonly property var branch: backend.branches.find(entry => entry.id === branchId) || ({})
    readonly property var templates: branch.templates || []
    readonly property bool canReview: !batchBusy && results.length > 0 && results.every(row =>
        optionsFor(row.record).some(label => label.id === selected[row.barcode]))

    function selectBranch(id) {
        branchId = id
    }

    function resetBatch() {
        queued = []
        results = []
        selected = Object.create(null)
        reviewJobs = []
        batchNote = ""
        stage = 0
        barcode.clear()
        backend.clearItem()
        goTo(0)
    }

    function queueInput() {
        const value = barcode.text.trim()
        if (!value)
            return
        if (queued.includes(value)) {
            batchNote = qsTr("Barcode %1 is already in the queue.").arg(value)
        } else {
            queued = queued.concat([value])
            batchNote = ""
        }
        barcode.clear()
    }

    function addBarcode() {
        queueInput()
        if (autoQuery)
            startQueries(false)
        barcode.forceActiveFocus()
    }

    function submit() {
        if (batchBusy)
            return
        queueInput()
        if (!queued.length)
            return
        stage = 1
        startQueries(true)
    }

    function startQueries(retryFailures) {
        const previous = results
        results = queued.map(value => {
            const row = previous.find(entry => entry.barcode === value)
            return row && !(retryFailures && row.error) ? row
                : {barcode: value, record: {}, error: "", done: false}
        })
        if (!batchBusy && results.some(row => !row.done)) {
            batchBusy = true
            fetchNext()
        }
    }

    function fetchNext() {
        const pending = results.find(row => !row.done)
        if (!pending) {
            batchBusy = false
            return
        }
        currentBarcode = pending.barcode
        backend.lookup(currentBarcode)
    }

    function branchFor(record) {
        const code = String(record.AQ || "").trim().toUpperCase()
        if (!code)
            return null
        const matches = backend.branches.filter(entry => entry.name.trim().toUpperCase() === code)
        return matches.length === 1 ? matches[0] : null
    }

    function optionsFor(record) {
        const matchedBranch = record.AB ? branchFor(record) : null
        return matchedBranch ? backend.matchingTemplates(matchedBranch.templates || [], record) : []
    }

    function selectTemplate(value, id) {
        const choices = Object.assign(Object.create(null), selected)
        choices[value] = id
        selected = choices
    }

    function removeResult(value) {
        results = results.filter(row => row.barcode !== value)
        queued = queued.filter(entry => entry !== value)
        const choices = Object.assign(Object.create(null), selected)
        delete choices[value]
        selected = choices
        reviewJobs = reviewJobs.filter(job => job.barcode !== value)
    }

    function prepareReview() {
        if (!canReview)
            return
        reviewJobs = results.map(row => {
            const label = optionsFor(row.record).find(entry => entry.id === selected[row.barcode])
            const previous = reviewJobs.find(job => job.barcode === row.barcode && job.label.id === label.id)
            return {barcode: row.barcode, title: row.record.AJ || row.barcode, label: label,
                    lines: previous ? previous.lines : backend.resolve(label, row.record).map(line => Object.assign({}, line))}
        })
        goTo(1)
    }

    function goTo(page) {
        mode = page
        if (page === 0 && stage === 0)
            barcode.forceActiveFocus()
    }

    Connections {
        target: backend
        function onLookupFinished(item, error) {
            if (!win.batchBusy)
                return
            win.results = win.results.map(row => row.barcode === win.currentBarcode
                ? {barcode: row.barcode, record: item, error: error, done: true} : row)
            Qt.callLater(win.fetchNext)
        }
    }

    Component.onCompleted: {
        if (backend.branches.length)
            branchId = backend.branches[0].id
        barcode.forceActiveFocus()
    }

    onClosing: function(event) {
        if (editor.opened || branchEditor.opened || sipEditor.opened || settingsEditor.opened || queued.length || reviewJobs.length) {
            event.accepted = false
            quitDialog.open()
        }
    }

    Shortcut { sequence: "Ctrl+L"; enabled: !win.batchBusy && !editor.opened && !branchEditor.opened && !sipEditor.opened && !settingsEditor.opened; onActivated: { win.stage = 0; win.goTo(0); barcode.selectAll() } }
    Shortcut { sequence: "Ctrl+P"; enabled: win.mode === 1; onActivated: confirmation.printLabels() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "F1"; onActivated: helpDialog.open() }

    component Caption: Label {
        color: win.secondaryColor
        wrapMode: Text.Wrap
    }

    component Panel: Rectangle {
        color: win.surfaceColor
        border.color: win.gridColor
        radius: 4
    }

    component ActionIcon: ToolButton {
        id: action
        property string hint
        icon.width: 20
        icon.height: 20
        implicitWidth: 40
        implicitHeight: 36
        ToolTip.visible: hovered
        ToolTip.text: hint
        background: Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width, 38)
            height: Math.min(parent.height, 38)
            radius: 3
            color: action.down ? win.gridColor : action.hovered ? win.activeColor : "transparent"
            border.color: action.activeFocus ? action.icon.color : "transparent"
        }
    }

    component GridDivider: Rectangle {
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        color: win.gridColor
    }

    component GridRow: Rectangle {
        property bool heading: false
        property bool alternate: false
        color: heading ? win.tableHeaderColor : alternate ? win.alternateColor : win.surfaceColor
        border.color: win.gridColor
    }

    component GridHeader: GridRow {
        id: header
        property string leading
        property string middle
        property real middleWidth: 0
        property real actionWidth: 72
        heading: true
        implicitHeight: 36
        RowLayout {
            anchors.fill: parent
            spacing: 0
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 12
                text: header.leading
                color: win.secondaryColor
                font.bold: true
            }
            GridDivider { visible: !!header.middle }
            Label {
                visible: !!header.middle
                Layout.preferredWidth: header.middleWidth - 24
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                text: header.middle
                color: win.secondaryColor
                font.bold: true
            }
            GridDivider {}
            Label {
                Layout.preferredWidth: header.actionWidth
                text: qsTr("Actions")
                color: win.secondaryColor
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    component NavigationButton: Button {
        id: tab
        property bool outlineOnly: false
        implicitHeight: 34
        leftPadding: 15
        rightPadding: 15
        contentItem: Label {
            text: tab.text
            color: tab.checked ? win.selectionColor : win.secondaryColor
            font.bold: tab.checked
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 3
            color: tab.outlineOnly && tab.checked ? "transparent"
                   : tab.checked ? win.activeColor : tab.hovered ? win.alternateColor : "transparent"
            border.color: tab.activeFocus || (tab.outlineOnly && tab.checked) ? win.selectionColor
                          : tab.checked ? win.gridColor : "transparent"
        }
    }

    component PrimaryButton: Button {
        id: primary
        leftPadding: 12
        rightPadding: 12
        highlighted: true
        contentItem: Label {
            text: primary.text
            color: primary.enabled ? win.foregroundColor : win.secondaryColor
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            implicitHeight: 34
            radius: 3
            color: !primary.enabled ? win.alternateColor
                : primary.down ? win.gridColor : primary.hovered ? win.activeColor : win.tableHeaderColor
            border.color: primary.enabled ? win.selectionColor : win.gridColor
            border.width: primary.activeFocus ? 2 : 1
        }
    }

    component BranchTableRow: GridRow {
        id: branchRow
        property string branchName
        signal rename()
        signal remove()
        implicitHeight: 50
        RowLayout {
            anchors.fill: parent
            spacing: 0
            Label {
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                text: branchRow.branchName
                elide: Text.ElideRight
            }
            GridDivider {}
            ActionIcon {
                Layout.preferredWidth: 55
                Layout.fillHeight: true
                icon.source: "qrc:/pencil.svg"
                icon.color: win.editColor
                Accessible.name: qsTr("Rename branch %1").arg(branchRow.branchName)
                hint: qsTr("Rename")
                enabled: !win.batchBusy
                onClicked: branchRow.rename()
            }
            GridDivider {}
            ActionIcon {
                objectName: "removeBranch"
                Layout.preferredWidth: 56
                Layout.fillHeight: true
                icon.source: "qrc:/trash.svg"
                icon.color: win.dangerColor
                Accessible.name: qsTr("Delete branch %1").arg(branchRow.branchName)
                hint: qsTr("Delete branch")
                enabled: !win.batchBusy
                onClicked: branchRow.remove()
            }
        }
    }

    component QueryProgress: RowLayout {
        BusyIndicator { running: parent.visible; Layout.preferredHeight: 32; Layout.preferredWidth: 32 }
        Caption { text: qsTr("%1 of %2 looked up").arg(win.countFinished).arg(win.results.length) }
    }

    component ResultList: ListView {
        id: resultList
        property bool showDetails: false
        clip: true
        spacing: 0
        readonly property real templateWidth: Math.min(264, (width - 12) * 0.44)
        ScrollBar.vertical: ScrollBar {}
        header: GridHeader {
            width: resultList.width - 12
            leading: resultList.showDetails ? qsTr("Item") : qsTr("Barcode")
            middle: resultList.showDetails ? qsTr("Template") : ""
            middleWidth: resultList.templateWidth
            visible: resultList.count > 0
            height: visible ? implicitHeight : 0
        }
        delegate: GridRow {
            id: resultRow
            required property var modelData
            required property int index
            alternate: index % 2 !== 0
            readonly property var matchedBranch: win.branchFor(modelData.record)
            readonly property var options: win.optionsFor(modelData.record)
            width: ListView.view.width - 12
            height: Math.max(resultList.showDetails ? 58 : 42, recordDetails.implicitHeight + 16)
            RowLayout {
                anchors.fill: parent
                spacing: 0
                ColumnLayout {
                    id: recordDetails
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    spacing: 3
                    Label {
                        Layout.fillWidth: true
                        text: resultRow.modelData.record.AJ || resultRow.modelData.barcode
                        elide: Text.ElideRight
                        font.bold: true
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: resultList.showDetails
                        text: resultRow.modelData.error || (resultRow.modelData.done
                            ? qsTr("Barcode %1").arg(resultRow.modelData.barcode)
                            : qsTr("Waiting for lookup…"))
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: resultList.showDetails && !!resultRow.modelData.record.AUTHOR
                        text: qsTr("Author: %1").arg(resultRow.modelData.record.AUTHOR || "")
                    }
                    Flow {
                        Layout.fillWidth: true
                        Layout.preferredHeight: implicitHeight
                        visible: resultList.showDetails && !!resultRow.modelData.record.AB
                        spacing: 8
                        Label {
                            objectName: "resultHomeLibrary"
                            text: qsTr("Home Library: %1").arg(resultRow.modelData.record.AQ || "—")
                            color: win.selectionColor
                        }
                        Label {
                            objectName: "resultItemType"
                            text: qsTr("Item Type: %1").arg(resultRow.modelData.record.TYPE || "—")
                            color: win.editColor
                        }
                        Label {
                            objectName: "resultShelvingLocation"
                            text: qsTr("Shelving Location: %1").arg(resultRow.modelData.record.LOCATION || "—")
                            color: win.copyColor
                        }
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: resultList.showDetails && !!resultRow.modelData.record.AB && !resultRow.matchedBranch
                        text: qsTr("Add a branch whose name matches the Home Library code.")
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: resultList.showDetails && !!resultRow.modelData.record.AB && resultRow.modelData.record.AB !== resultRow.modelData.barcode
                        text: qsTr("Barcode on record in Koha: %1").arg(resultRow.modelData.record.AB || "")
                    }
                }
                GridDivider { visible: resultList.showDetails }
                Item {
                    visible: resultList.showDetails
                    Layout.preferredWidth: resultList.templateWidth
                    Layout.fillHeight: true
                    ComboBox {
                        objectName: visible ? "matchingTemplate" : ""
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        visible: resultList.showDetails && !!resultRow.modelData.record.AB
                        enabled: resultRow.options.length > 0
                        model: resultRow.options
                        textRole: "name"
                        valueRole: "id"
                        currentIndex: resultRow.options.findIndex(entry => entry.id === win.selected[resultRow.modelData.barcode])
                        displayText: currentIndex >= 0 ? currentText : count ? qsTr("Select template") : qsTr("No matching templates")
                        Accessible.name: qsTr("Template for %1").arg(resultRow.modelData.record.AJ || resultRow.modelData.barcode)
                        onActivated: win.selectTemplate(resultRow.modelData.barcode, currentValue)
                    }
                }
                GridDivider {}
                ActionIcon {
                    Layout.preferredWidth: 72
                    Layout.fillHeight: true
                    icon.source: "qrc:/trash.svg"
                    icon.color: win.dangerColor
                    Accessible.name: qsTr("Remove barcode %1").arg(resultRow.modelData.barcode)
                    hint: qsTr("Remove item")
                    enabled: !win.batchBusy
                    onClicked: win.removeResult(resultRow.modelData.barcode)
                }
            }
        }
    }

    component LabelPreview: Item {
        property var rendered: ({})
        property real labelWidth: 0
        property real labelHeight: 0
        readonly property real aspect: labelWidth > 0 && labelHeight > 0 ? labelWidth / labelHeight : 0
        implicitWidth: 205
        implicitHeight: 250
        Image {
            objectName: "labelPreviewImage"
            anchors.centerIn: parent
            source: parent.rendered.image || ""
            width: Math.min(parent.width, parent.height * parent.aspect)
            height: parent.aspect > 0 ? width / parent.aspect : 0
            fillMode: Image.Stretch
            cache: false
        }
    }

    component EditorDialog: Dialog {
        anchors.centerIn: Overlay.overlay
        modal: true
        closePolicy: Popup.NoAutoClose
        background: Panel {}
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 26
        spacing: 14
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Panel {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 12
                spacing: 7
                Image {
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    source: "qrc:/chiroprinter.svg"
                    fillMode: Image.PreserveAspectFit
                }
                Label { text: qsTr("Chiroprinter"); font.pixelSize: 24; font.bold: true }
                Item { Layout.fillWidth: true }
                NavigationButton { outlineOnly: true; text: qsTr("Scan"); checked: win.mode < 2; onClicked: win.goTo(win.mode === 1 ? 1 : 0) }
                NavigationButton { outlineOnly: true; text: qsTr("Templates"); checked: win.mode === 2; onClicked: win.goTo(2) }
                NavigationButton { outlineOnly: true; text: qsTr("Branches"); checked: win.mode === 3; onClicked: win.goTo(3) }
                ActionIcon {
                    objectName: "openSettings"
                    icon.source: "qrc:/gear.svg"
                    icon.color: win.selectionColor
                    Accessible.name: qsTr("Settings")
                    hint: qsTr("Settings")
                    enabled: !win.batchBusy
                    onClicked: settingsEditor.edit()
                }
                ActionIcon {
                    objectName: "openHelp"
                    icon.source: "qrc:/help.svg"
                    icon.color: win.selectionColor
                    Accessible.name: qsTr("Help")
                    hint: qsTr("Help")
                    onClicked: helpDialog.open()
                }
            }
        }

        RowLayout {
            visible: win.mode === 2
            Label { text: qsTr("Branch") }
            ComboBox {
                id: branchSelect
                objectName: "branchSelect"
                Layout.preferredWidth: 265
                model: backend.branches
                textRole: "name"
                valueRole: "id"
                currentIndex: backend.branches.findIndex(entry => entry.id === win.branchId)
                displayText: win.branch.name || qsTr("Choose a branch")
                enabled: !win.batchBusy && win.mode !== 1
                onActivated: win.selectBranch(currentValue)
            }
        }

        StackLayout {
            currentIndex: win.mode
            Layout.fillWidth: true
            Layout.fillHeight: true

            Item {
                StackLayout {
                    anchors.fill: parent
                    currentIndex: win.stage
                    Item {
                        RowLayout {
                            anchors.fill: parent
                            spacing: 18
                            Panel {
                                Layout.preferredWidth: 285
                                Layout.fillHeight: true
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 20
                                    Label { text: qsTr("Scan books"); font.pixelSize: 22; font.bold: true }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: qsTr("Scan each barcode or type it and press Enter to add it to the batch.")
                                    }
                                    TextField {
                                        id: barcode
                                        objectName: "barcode"
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Item barcode")
                                        selectByMouse: true
                                        onAccepted: win.addBarcode()
                                    }
                                    Button {
                                        text: qsTr("Add barcode")
                                        enabled: barcode.text.trim().length > 0
                                        onClicked: win.addBarcode()
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        visible: backend.branches.length === 0
                                        text: qsTr("Add branches named for their Koha Home Library codes to use templates.")
                                    }
                                    Button {
                                        visible: backend.branches.length === 0
                                        text: qsTr("Add branch")
                                        onClicked: branchEditor.edit({})
                                    }
                                    Item { Layout.fillHeight: true }
                                }
                            }
                            Panel {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 20
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: qsTr("Barcode queue"); font.pixelSize: 22; font.bold: true }
                                        Item { Layout.fillWidth: true }
                                        QueryProgress { visible: win.autoQuery && win.batchBusy }
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        text: win.queued.length ? qsTr("%1 barcode(s) in queue.").arg(win.queued.length)
                                                                : qsTr("Scanned barcodes appear here.")
                                    }
                                    ResultList {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        showDetails: win.autoQuery
                                        model: showDetails ? win.results
                                            : win.queued.map(value => ({barcode: value, record: {}, error: "", done: false}))
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        CheckBox {
                                            objectName: "autoQuery"
                                            text: qsTr("Auto-Query")
                                            checked: win.autoQuery
                                            enabled: !win.batchBusy
                                            onToggled: {
                                                win.autoQuery = checked
                                                if (checked)
                                                    win.startQueries(false)
                                                barcode.forceActiveFocus()
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                        PrimaryButton {
                                            objectName: "submitBatch"
                                            text: qsTr("Submit to Koha")
                                            visible: !win.autoQuery
                                            enabled: !win.batchBusy && (win.queued.length > 0 || barcode.text.trim().length > 0)
                                            onClicked: win.submit()
                                        }
                                        PrimaryButton {
                                            objectName: "reviewAutoBatch"
                                            text: qsTr("Review labels")
                                            visible: win.autoQuery
                                            enabled: win.canReview
                                            onClicked: win.prepareReview()
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Item {
                        Panel {
                            anchors.fill: parent
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 20
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: qsTr("Choose templates"); font.pixelSize: 22; font.bold: true }
                                    Item { Layout.fillWidth: true }
                                    QueryProgress { visible: win.batchBusy }
                                }
                                ResultList {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    showDetails: true
                                    model: win.results
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Button { text: qsTr("Back to barcodes"); enabled: !win.batchBusy; onClicked: { win.stage = 0; barcode.forceActiveFocus() } }
                                    Item { Layout.fillWidth: true }
                                    PrimaryButton {
                                        objectName: "reviewBatch"
                                        text: qsTr("Review labels")
                                        enabled: win.canReview
                                        onClicked: win.prepareReview()
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Item {
                id: confirmation
                function printLabels() {
                    return backend.printBatch(win.reviewJobs)
                }
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("Review labels"); font.pixelSize: 22; font.bold: true }
                        Item { Layout.fillWidth: true }
                        Caption { text: qsTr("%1 label(s)").arg(win.reviewJobs.length) }
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: availableWidth
                        clip: true
                        ColumnLayout {
                            width: parent.width
                            spacing: 12
                            Repeater {
                                model: win.reviewJobs
                                delegate: Panel {
                                    id: jobCard
                                    required property var modelData
                                    required property int index
                                    property var rendered: backend.preview(modelData.label, modelData.lines, false)
                                    Layout.fillWidth: true
                                    implicitHeight: Math.max(288, jobContents.implicitHeight + 32)
                                    RowLayout {
                                        id: jobContents
                                        anchors.fill: parent
                                        anchors.margins: 16
                                        spacing: 18
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.alignment: Qt.AlignTop
                                            Label {
                                                Layout.fillWidth: true
                                                text: jobCard.modelData.title
                                                wrapMode: Text.Wrap
                                                font.bold: true
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: qsTr("%1 · %2").arg(jobCard.modelData.barcode).arg(jobCard.modelData.label.name)
                                            }
                                            Repeater {
                                                model: jobCard.modelData.lines
                                                delegate: ColumnLayout {
                                                    id: lineEditor
                                                    required property var modelData
                                                    required property int index
                                                    Layout.fillWidth: true
                                                    Label { text: lineEditor.modelData.code ? win.fieldName(lineEditor.modelData.code) : qsTr("Fixed text") }
                                                    Caption {
                                                        Layout.fillWidth: true
                                                        visible: lineEditor.modelData.missing && editedText.text.trim().length === 0
                                                        text: qsTr("Koha did not return this field. You can enter it here.")
                                                    }
                                                    TextArea {
                                                        id: editedText
                                                        objectName: "reviewText"
                                                        Layout.fillWidth: true
                                                        text: lineEditor.modelData.text
                                                        Accessible.name: lineEditor.modelData.code ? win.fieldName(lineEditor.modelData.code) : qsTr("Fixed text")
                                                        wrapMode: TextEdit.Wrap
                                                        selectByMouse: true
                                                        onTextChanged: if (text !== lineEditor.modelData.text) {
                                                            const job = win.reviewJobs[jobCard.index]
                                                            job.lines[lineEditor.index].text = text
                                                            jobCard.rendered = backend.preview(job.label, job.lines, false)
                                                        }
                                                    }
                                                }
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                visible: jobCard.rendered.missingFonts.length > 0
                                                text: qsTr("Using substitute fonts for: %1").arg(jobCard.rendered.missingFonts.join(", "))
                                            }
                                            Caption {
                                                Layout.fillWidth: true
                                                text: qsTr("Text exceeds the label. Shorten it or adjust the template.")
                                                visible: !jobCard.rendered.fits
                                                color: win.dangerColor
                                            }
                                        }
                                        ColumnLayout {
                                            Layout.preferredWidth: 225
                                            Layout.alignment: Qt.AlignTop
                                            Caption {
                                                text: win.dimensionsText(jobCard.modelData.label.width, jobCard.modelData.label.height)
                                            }
                                            LabelPreview {
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 225
                                                rendered: jobCard.rendered
                                                labelWidth: jobCard.modelData.label.width
                                                labelHeight: jobCard.modelData.label.height
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Button { text: win.autoQuery ? qsTr("Back to scan") : qsTr("Back to templates"); onClicked: win.goTo(0) }
                        Button { text: qsTr("New batch"); onClicked: newBatchDialog.open() }
                        Item { Layout.fillWidth: true }
                        PrimaryButton { text: qsTr("Print batch"); onClicked: confirmation.printLabels() }
                    }
                }
            }

            Item {
                Panel {
                    anchors.fill: parent
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: qsTr("Templates"); font.pixelSize: 22; font.bold: true }
                            Item { Layout.fillWidth: true }
                            PrimaryButton { objectName: "newTemplate"; text: qsTr("New template"); enabled: !!win.branchId; onClicked: editor.edit(backend.newTemplate()) }
                        }
                        Caption {
                            visible: win.templates.length === 0
                            Layout.fillWidth: true
                            text: win.branchId ? qsTr("Create a template for this branch.") : qsTr("Add a branch before creating templates.")
                        }
                        ListView {
                            id: templateGrid
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            readonly property real ruleWidth: Math.min(340, (width - 12) * 0.40)
                            clip: true
                            model: win.templates
                            header: GridHeader {
                                width: templateGrid.width - 12
                                leading: qsTr("Template")
                                middle: qsTr("Matching rule")
                                middleWidth: templateGrid.ruleWidth
                                actionWidth: 144
                                visible: templateGrid.count > 0
                                height: visible ? implicitHeight : 0
                            }
                            delegate: GridRow {
                                id: templateRow
                                required property var modelData
                                required property int index
                                width: ListView.view.width - 12
                                height: 54
                                alternate: index % 2 !== 0
                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 0
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 12
                                        Layout.rightMargin: 12
                                        text: templateRow.modelData.name
                                        elide: Text.ElideRight
                                        font.bold: true
                                    }
                                    GridDivider {}
                                    Label {
                                        Layout.preferredWidth: templateGrid.ruleWidth - 24
                                        Layout.leftMargin: 12
                                        Layout.rightMargin: 12
                                        color: win.secondaryColor
                                        elide: Text.ElideRight
                                        text: templateRow.modelData.matchCode
                                            ? qsTr("%1 matches %2").arg(win.fieldName(templateRow.modelData.matchCode)).arg(templateRow.modelData.matchValue)
                                            : qsTr("Available for all items")
                                    }
                                    GridDivider {}
                                    ActionIcon {
                                        objectName: "editTemplateIcon"
                                        Layout.preferredWidth: 48
                                        Layout.fillHeight: true
                                        icon.source: "qrc:/pencil.svg"
                                        icon.color: win.editColor
                                        Accessible.name: qsTr("Edit template %1").arg(templateRow.modelData.name)
                                        hint: qsTr("Edit template")
                                        onClicked: editor.edit(templateRow.modelData)
                                    }
                                    GridDivider {}
                                    ActionIcon {
                                        objectName: "cloneTemplateIcon"
                                        Layout.preferredWidth: 47
                                        Layout.fillHeight: true
                                        icon.source: "qrc:/copy.svg"
                                        icon.color: win.copyColor
                                        Accessible.name: qsTr("Clone template %1").arg(templateRow.modelData.name)
                                        hint: qsTr("Clone template")
                                        onClicked: { cloneDialog.label = templateRow.modelData; cloneDialog.open() }
                                    }
                                    GridDivider {}
                                    ActionIcon {
                                        objectName: "deleteTemplateIcon"
                                        Layout.preferredWidth: 47
                                        Layout.fillHeight: true
                                        icon.source: "qrc:/trash.svg"
                                        icon.color: win.dangerColor
                                        Accessible.name: qsTr("Delete template %1").arg(templateRow.modelData.name)
                                        hint: qsTr("Delete template")
                                        onClicked: { deleteDialog.label = templateRow.modelData; deleteDialog.open() }
                                    }
                                }
                            }
                            ScrollBar.vertical: ScrollBar {}
                        }
                    }
                }
            }

            Item {
                Panel {
                    anchors.fill: parent
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 20
                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: qsTr("Branches"); font.pixelSize: 22; font.bold: true }
                            Item { Layout.fillWidth: true }
                            PrimaryButton { text: qsTr("Add branch"); onClicked: branchEditor.edit({}) }
                        }
                        Caption { Layout.fillWidth: true; text: qsTr("Each branch has its own templates. All branches use the shared Koha connection.") }
                        ListView {
                            id: branchGrid
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: backend.branches
                            header: GridHeader {
                                width: branchGrid.width - 12
                                leading: qsTr("Branch")
                                actionWidth: 112
                                visible: branchGrid.count > 0
                                height: visible ? implicitHeight : 0
                            }
                            delegate: BranchTableRow {
                                required property var modelData
                                required property int index
                                width: ListView.view.width - 12
                                alternate: index % 2 !== 0
                                branchName: modelData.name
                                onRename: branchEditor.edit(modelData)
                                onRemove: {
                                    deleteBranchDialog.branch = modelData
                                    deleteBranchDialog.open()
                                }
                            }
                            ScrollBar.vertical: ScrollBar {}
                        }
                    }
                }
            }
        }
        Caption { Layout.fillWidth: true; text: win.batchNote || (win.batchBusy ? "" : backend.status); visible: text.length > 0 }
    }

    readonly property bool inches: backend.printSettings.unit !== "mm"

    function dimensionText(mm, useInches) {
        return String(Number((useInches ? mm / 25.4 : mm).toFixed(10)))
    }

    function dimensionsText(width, height) {
        const format = inches ? qsTr("%1 × %2 in") : qsTr("%1 × %2 mm")
        return format.arg(dimensionText(width, inches)).arg(dimensionText(height, inches))
    }

    function fieldKey(text) {
        const key = text.trim()
        return key.includes(".") ? key : key.toUpperCase()
    }

    function fieldName(code) {
        switch (code) {
        case "AB": return qsTr("Barcode (AB)")
        case "AJ": return qsTr("Title (AJ)")
        case "AQ": return qsTr("Home Library (AQ)")
        case "AP": return qsTr("Current location (AP)")
        case "BG": return qsTr("Owner (BG)")
        case "CR": return qsTr("Collection (CR)")
        case "CK": return qsTr("Media type (CK)")
        case "CS": return qsTr("Call number (CS)")
        case "LOCATION": return qsTr("Shelving location")
        case "TYPE": return qsTr("Item type")
        case "AUTHOR": return qsTr("Author")
        case "AUTHOR.last": return qsTr("Author last name")
        case "AUTHOR.first": return qsTr("Author first name")
        case "AUTHOR.initial": return qsTr("Author first initial")
        case "AUTHOR.cutter": return qsTr("Author cutter (3 letters)")
        case "SUBJECT": return qsTr("Biography subject")
        case "SUBJECT.last": return qsTr("Subject last name")
        case "SUBJECT.cutter": return qsTr("Subject cutter (3 letters)")
        case "TITLE.first": return qsTr("First word of title")
        case "SERIES": return qsTr("Series title")
        case "SERIES.volume": return qsTr("Series volume")
        case "YEAR": return qsTr("Publication year")
        case "COPY": return qsTr("Copy number")
        case "ISSUE": return qsTr("Serial issue")
        case "AR.level": return qsTr("Accelerated Reader level")
        case "AR.points": return qsTr("Accelerated Reader points")
        default: return code
        }
    }

    EditorDialog {
        id: branchEditor
        title: branchKey ? qsTr("Rename branch") : qsTr("Add branch")
        width: 430
        property string branchKey: ""
        function edit(entry) {
            branchKey = entry.id || ""
            branchName.text = entry.name || ""
            open()
            branchName.forceActiveFocus()
        }
        function save() {
            if (backend.saveBranch({id: branchKey, name: branchName.text})) {
                if (!win.branchId)
                    win.selectBranch(backend.branches[0].id)
                close()
            }
        }
        contentItem: ColumnLayout {
            Label { text: qsTr("Branch name") }
            TextField {
                id: branchName
                Layout.fillWidth: true
                Accessible.name: qsTr("Branch name")
                onAccepted: branchEditor.save()
            }
            Caption { Layout.fillWidth: true; text: backend.status }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: branchEditor.close() }
                Button { text: qsTr("Save branch"); onClicked: branchEditor.save() }
            }
        }
    }

    EditorDialog {
        id: settingsEditor
        objectName: "settingsEditor"
        title: qsTr("Settings")
        width: Math.min(win.width - 36, 730)
        property string resultStatus: ""
        Connections {
            target: backend
            function onStatusChanged() {
                if (settingsEditor.opened)
                    settingsEditor.resultStatus = backend.status
            }
        }
        function edit() {
            resultStatus = ""
            settingsTabs.currentIndex = 0
            apiEditor.load()
            printEditor.load()
            open()
        }
        contentItem: RowLayout {
            spacing: 14
            ListView {
                id: settingsTabs
                objectName: "settingsTabs"
                Layout.preferredWidth: 158
                Layout.preferredHeight: contentHeight
                Layout.alignment: Qt.AlignTop
                model: [qsTr("Koha API"), qsTr("Print settings"), qsTr("Share configuration"), qsTr("Appearance"), qsTr("About")]
                delegate: NavigationButton {
                    required property int index
                    required property string modelData
                    width: ListView.view.width
                    text: modelData
                    checked: settingsTabs.currentIndex === index
                    onClicked: settingsTabs.currentIndex = index
                }
            }
            GridDivider {}
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: settingsTabs.currentIndex
                ColumnLayout {
                    id: apiEditor
                    function load() {
                        const settings = backend.sipSettings
                        apiUrl.text = settings.url || ""
                        apiClient.text = settings.clientId || ""
                        apiSecret.clear()
                    }
                    function save() {
                        if (backend.saveApiSettings({url: apiUrl.text, clientId: apiClient.text, secret: apiSecret.text})) {
                            apiSecret.clear()
                            settingsEditor.close()
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Caption { Layout.fillWidth: true; text: qsTr("Enter the staff interface URL and the client ID and secret from Koha’s API keys page.") }
                        GridLayout {
                            columns: 2
                            Layout.fillWidth: true
                            Label { text: qsTr("Koha staff URL") }
                            TextField { id: apiUrl; Layout.fillWidth: true; Accessible.name: qsTr("Koha staff URL") }
                            Label { text: qsTr("Client ID") }
                            TextField { id: apiClient; Layout.fillWidth: true; Accessible.name: qsTr("Client ID") }
                            Label { text: qsTr("Client secret") }
                            TextField { id: apiSecret; Layout.fillWidth: true; echoMode: TextInput.Password; Accessible.name: qsTr("Client secret") }
                        }
                        Caption { Layout.fillWidth: true; text: qsTr("The client secret is saved in your system credential store. Leave it blank to keep the saved secret.") }
                        Caption { Layout.fillWidth: true; text: settingsEditor.resultStatus; visible: text.length > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            Button {
                                objectName: "openSipSettings"
                                text: qsTr("SIP settings")
                                onClicked: { apiSecret.clear(); settingsEditor.close(); sipEditor.edit() }
                            }
                            Item { Layout.fillWidth: true }
                            Button { text: qsTr("Cancel"); onClicked: { apiSecret.clear(); settingsEditor.close() } }
                            Button { text: qsTr("Save API settings"); onClicked: apiEditor.save() }
                        }
                    }
                }
                ColumnLayout {
                    id: printEditor
                    property bool inches: true
                    function changeUnits(useInches) {
                        if (inches === useInches)
                            return
                        if (stockWidth.text.trim() && Number.isFinite(Number(stockWidth.text)))
                            stockWidth.text = win.dimensionText(Number(stockWidth.text) * (inches ? 25.4 : 1), useInches)
                        if (stockHeight.text.trim() && Number.isFinite(Number(stockHeight.text)))
                            stockHeight.text = win.dimensionText(Number(stockHeight.text) * (inches ? 25.4 : 1), useInches)
                        inches = useInches
                    }
                    function load() {
                        const settings = backend.printSettings
                        inches = settings.unit !== "mm"
                        stockUnits.currentIndex = inches ? 0 : 1
                        stockWidth.text = win.dimensionText(settings.widthInches * 25.4, inches)
                        stockHeight.text = win.dimensionText(settings.heightInches * 25.4, inches)
                        const names = Array.from(backend.printerNames())
                        if (settings.printer && !names.includes(settings.printer))
                            names.push(settings.printer)
                        stockPrinter.model = [{name: qsTr("System default"), value: ""}].concat(
                            names.map(name => ({name: name, value: name})))
                        stockPrinter.currentIndex = Math.max(0, stockPrinter.indexOfValue(settings.printer))
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Caption { Layout.fillWidth: true; text: qsTr("These dimensions are the starting size for new templates.") }
                        GridLayout {
                            columns: 2
                            Layout.fillWidth: true
                            Label { text: qsTr("Measurement units") }
                            ComboBox {
                                id: stockUnits
                                objectName: "stockUnits"
                                Layout.fillWidth: true
                                model: [qsTr("Inches"), qsTr("Millimeters")]
                                Accessible.name: qsTr("Measurement units")
                                onActivated: printEditor.changeUnits(currentIndex === 0)
                            }
                            Label { text: printEditor.inches ? qsTr("Label width (in)") : qsTr("Label width (mm)") }
                            TextField {
                                id: stockWidth
                                objectName: "stockWidth"
                                Layout.fillWidth: true
                                Accessible.name: printEditor.inches ? qsTr("Label width (in)") : qsTr("Label width (mm)")
                            }
                            Label { text: printEditor.inches ? qsTr("Label height (in)") : qsTr("Label height (mm)") }
                            TextField {
                                id: stockHeight
                                objectName: "stockHeight"
                                Layout.fillWidth: true
                                Accessible.name: printEditor.inches ? qsTr("Label height (in)") : qsTr("Label height (mm)")
                            }
                            Label { text: qsTr("Preferred printer") }
                            ComboBox {
                                id: stockPrinter
                                Layout.fillWidth: true
                                textRole: "name"
                                valueRole: "value"
                                Accessible.name: qsTr("Preferred printer")
                            }
                        }
                        Caption { Layout.fillWidth: true; text: qsTr("The preferred printer opens preselected in the system print dialog.") }
                        Caption { Layout.fillWidth: true; text: settingsEditor.resultStatus; visible: text.length > 0 }
                        RowLayout {
                            Layout.alignment: Qt.AlignRight
                            Button { text: qsTr("Cancel"); onClicked: settingsEditor.close() }
                            Button {
                                objectName: "savePrintSettings"
                                text: qsTr("Save print settings")
                                onClicked: if (backend.savePrintSettings(Number(stockWidth.text) / (printEditor.inches ? 1 : 25.4),
                                    Number(stockHeight.text) / (printEditor.inches ? 1 : 25.4), stockPrinter.currentValue, printEditor.inches ? "in" : "mm"))
                                    settingsEditor.close()
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Caption {
                        Layout.fillWidth: true
                        text: qsTr("Share selected branches and their templates in one file. Connection, credential, and printer settings stay on this computer.")
                    }
                    Caption {
                        Layout.fillWidth: true
                        text: qsTr("Import merges branches by name and keeps both versions when templates differ.")
                    }
                    Caption { Layout.fillWidth: true; text: settingsEditor.resultStatus; visible: text.length > 0 }
                    Item { Layout.fillHeight: true }
                    RowLayout {
                        Layout.alignment: Qt.AlignRight
                        Button { text: qsTr("Close"); onClicked: settingsEditor.close() }
                        Button { text: qsTr("Import…"); onClicked: importConfigDialog.open() }
                        Button {
                            objectName: "chooseExportBranches"
                            text: qsTr("Export…")
                            enabled: backend.branches.length > 0
                            onClicked: exportBranchPicker.choose()
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("Theme") }
                        ComboBox {
                            id: themePicker
                            objectName: "appearanceTheme"
                            Layout.fillWidth: true
                            model: backend.themes
                            textRole: "name"
                            valueRole: "id"
                            currentIndex: backend.themes.findIndex(entry => entry.id === backend.themeId)
                            Accessible.name: qsTr("Theme")
                            onActivated: if (!backend.saveTheme(currentValue))
                                currentIndex = indexOfValue(backend.themeId)
                        }
                    }
                    Row {
                        spacing: 7
                        Repeater {
                            model: [win.backgroundColor, win.surfaceColor, win.tableHeaderColor, win.selectionColor,
                                    win.editColor, win.copyColor, win.dangerColor]
                            delegate: Rectangle {
                                required property color modelData
                                width: 23
                                height: 23
                                radius: 3
                                color: modelData
                                border.color: win.gridColor
                            }
                        }
                    }
                    Caption { Layout.fillWidth: true; text: settingsEditor.resultStatus; visible: text.length > 0 }
                    Item { Layout.fillHeight: true }
                    Button {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Close")
                        onClicked: settingsEditor.close()
                    }
                }
                ColumnLayout {
                    id: licensePage
                    readonly property var licenseLines: backend.licenseText.trim().split("\n")
                    Layout.fillWidth: true
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 8
                        spacing: 4
                        Label { text: qsTr("More Info:") }
                        Button {
                            id: projectLink
                            readonly property url repository: "https://www.github.com/Ampleforth/Chiroprinter"
                            text: "www.github.com/Ampleforth/Chiroprinter"
                            Accessible.name: qsTr("Open Chiroprinter on GitHub")
                            flat: true
                            onClicked: Qt.openUrlExternally(repository)
                            contentItem: Label {
                                text: projectLink.text
                                color: win.selectionColor
                                font.underline: true
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Chiroprinter is licensed under the GNU General Public License version 3 (GPLv3).")
                        wrapMode: Text.Wrap
                    }
                    Label {
                        objectName: "gplLicenseHeading"
                        Layout.fillWidth: true
                        text: licensePage.licenseLines[0] || ""
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        font.bold: true
                    }
                    Label {
                        Layout.fillWidth: true
                        text: (licensePage.licenseLines[1] || "").trim()
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: 300
                        contentWidth: availableWidth
                        clip: true
                        TextArea {
                            objectName: "gplLicenseText"
                            text: licensePage.licenseLines.slice(2).join("\n").trim()
                            topPadding: 10
                            bottomPadding: 10
                            leftPadding: 12
                            rightPadding: 12
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            Accessible.name: qsTr("GPLv3 license text")
                        }
                    }
                    Button {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Close")
                        onClicked: settingsEditor.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: exportBranchPicker
        objectName: "exportBranchPicker"
        title: qsTr("Choose branches to export")
        width: 430
        focus: true
        modal: true
        anchors.centerIn: Overlay.overlay
        background: Panel {}
        property var selected: []
        function selectAll() {
            selected = backend.branches.map(branch => branch.id)
        }
        function choose() {
            selectAll()
            open()
        }
        function select(id, checked) {
            if (checked && !selected.includes(id))
                selected = selected.concat([id])
            else if (!checked)
                selected = selected.filter(entry => entry !== id)
        }
        contentItem: ColumnLayout {
            RowLayout {
                Layout.fillWidth: true
                Button { text: qsTr("Select all"); onClicked: exportBranchPicker.selectAll() }
                Button {
                    objectName: "clearExportBranches"
                    text: qsTr("Clear selection")
                    onClicked: exportBranchPicker.selected = []
                }
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(280, contentHeight)
                model: backend.branches
                clip: true
                ScrollBar.vertical: ScrollBar {}
                delegate: CheckBox {
                    required property var modelData
                    objectName: "exportBranchCheckbox"
                    width: ListView.view.width
                    text: modelData.name
                    checked: exportBranchPicker.selected.includes(modelData.id)
                    onToggled: exportBranchPicker.select(modelData.id, checked)
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: exportBranchPicker.close() }
                Button {
                    objectName: "saveSelectedBranches"
                    text: qsTr("Export selected…")
                    enabled: exportBranchPicker.selected.length > 0
                    onClicked: {
                        exportBranchPicker.close()
                        exportConfigDialog.open()
                    }
                }
            }
        }
    }

    FileDialog {
        id: exportConfigDialog
        title: qsTr("Export branches and templates")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [qsTr("Chiroprinter configuration (*.json)")]
        onAccepted: backend.exportBranchConfig(selectedFile, exportBranchPicker.selected)
    }

    FileDialog {
        id: importConfigDialog
        title: qsTr("Import branches and templates")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Chiroprinter configuration (*.json)")]
        onAccepted: if (backend.importBranchConfig(selectedFile) && !win.branchId && backend.branches.length)
            win.selectBranch(backend.branches[0].id)
    }

    EditorDialog {
        id: sipEditor
        objectName: "sipEditor"
        title: qsTr("Shared Koha connection")
        width: 530
        function edit() {
            const settings = backend.sipSettings
            host.text = settings.host || ""
            port.text = String(settings.port || 6001)
            institution.text = settings.institution || ""
            username.text = settings.username || ""
            password.clear()
            tls.checked = settings.tls || false
            checksum.checked = settings.checksum || false
            open()
            if (host.text.length)
                password.forceActiveFocus()
            else
                host.forceActiveFocus()
        }
        function save() {
            if (backend.saveSipSettings({host: host.text, port: Number(port.text), institution: institution.text,
                    username: username.text, password: password.text, tls: tls.checked, checksum: checksum.checked})) {
                password.clear()
                close()
            }
        }
        contentItem: ColumnLayout {
            Caption { Layout.fillWidth: true; text: qsTr("All branches use this connection. The SIP password is saved in your system credential store.") }
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                columnSpacing: 14
                Label { text: qsTr("SIP server address") }
                TextField { id: host; objectName: "sipHost"; Layout.fillWidth: true; Accessible.name: qsTr("SIP server address") }
                Label { text: qsTr("Port") }
                TextField { id: port; objectName: "sipPort"; Layout.fillWidth: true; Accessible.name: qsTr("Port"); validator: IntValidator { bottom: 1; top: 65535 } }
                Label { text: qsTr("SIP institution code") }
                TextField { id: institution; objectName: "sipInstitution"; Layout.fillWidth: true; Accessible.name: qsTr("SIP institution code") }
                Label { text: qsTr("SIP username") }
                TextField { id: username; objectName: "sipUsername"; Layout.fillWidth: true; Accessible.name: qsTr("SIP username") }
                Label { text: qsTr("SIP password") }
                TextField { id: password; objectName: "sipPassword"; Layout.fillWidth: true; echoMode: TextInput.Password; Accessible.name: qsTr("SIP password") }
            }
            CheckBox { id: tls; text: qsTr("Use TLS") }
            CheckBox { id: checksum; text: qsTr("Use SIP checksums") }
            Caption { Layout.fillWidth: true; text: qsTr("Use TLS when the SIP endpoint supports it. Leave the password blank to keep the saved password for this account.") }
            Caption { Layout.fillWidth: true; text: backend.status }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: { password.clear(); sipEditor.close() } }
                Button { objectName: "saveSipSettings"; text: qsTr("Save SIP settings"); onClicked: sipEditor.save() }
            }
        }
    }

    component FieldOutline: Rectangle {
        property bool focused: false
        anchors.fill: parent
        radius: 2
        color: "transparent"
        border.width: focused ? 2 : 1
        border.color: focused ? win.selectionColor : win.colors.outline
    }

    component TemplateTextField: TextField {
        id: field
        FieldOutline { focused: field.activeFocus }
    }

    component TemplateComboBox: ComboBox {
        id: field
        FieldOutline { focused: field.activeFocus }
    }

    component TemplateSpinBox: SpinBox {
        id: field
        FieldOutline { focused: field.activeFocus }
    }

    component TemplateCheckBox: CheckBox {
        id: field
        FieldOutline {
            parent: field.indicator
            focused: field.activeFocus
        }
    }

    EditorDialog {
        id: editor
        objectName: "templateEditor"
        width: Math.min(win.width - 36, 1010)
        height: win.height - 42
        title: draftId ? qsTr("Edit template") : qsTr("New template")
        property string draftId: ""
        property var sampleLines: []
        readonly property var sampleRecord: Object.keys(backend.item).length ? backend.item
            : ({CS: "027.4794 ORL 2018", AJ: "The Branch Book", AB: "100012345", AQ: "MAIN", AP: "MAIN",
                BG: "MAIN", CR: "NONFICTION", CK: "001", ZL: "STACKS", LOCATION: "STACKS", TYPE: "BOOK",
                AUTHOR: "Garcia, Elena", "AUTHOR.last": "Garcia", "AUTHOR.first": "Elena", "AUTHOR.initial": "E", "AUTHOR.cutter": "GAR",
                SUBJECT: "Jones, Isabel", "SUBJECT.last": "Jones", "SUBJECT.cutter": "JON",
                "TITLE.first": "The", SERIES: "Library Stories", "SERIES.volume": "2", YEAR: "2018",
                COPY: "1", ISSUE: "3", "AR.level": "4.2", "AR.points": "1"})
        readonly property var labelDraft: ({
            id: draftId, name: templateName.text.trim(), width: Number(labelWidth.text) * (win.inches ? 25.4 : 1),
            height: Number(labelHeight.text) * (win.inches ? 25.4 : 1),
            centered: centered.checked, matchCode: win.fieldKey(matchCode.text), matchValue: matchValue.text.trim(),
            lines: sampleLines
        })
        readonly property var rendered: backend.preview(labelDraft, backend.resolve(labelDraft, sampleRecord), true)
        readonly property var trimModes: ["", "firstChars", "lastChars", "beforeNth", "afterNth", "beforeLast", "afterLast"]
        readonly property var choices: ["", "CS", "AB", "AJ", "AUTHOR", "AUTHOR.last", "AUTHOR.first", "AUTHOR.initial",
            "AUTHOR.cutter", "SUBJECT", "SUBJECT.last", "SUBJECT.cutter", "TITLE.first", "SERIES", "SERIES.volume", "YEAR",
            "LOCATION", "CR", "TYPE", "COPY", "ISSUE", "AR.level", "AR.points", "BG", "CK"]
        function edit(label) {
            draftId = label.id
            templateName.text = label.name
            labelWidth.text = win.dimensionText(label.width, win.inches)
            labelHeight.text = win.dimensionText(label.height, win.inches)
            centered.checked = label.centered
            matchCode.text = label.matchCode
            matchValue.text = label.matchValue
            builderRows.clear()
            for (const line of label.lines) {
                const entry = Object.assign({prefix: "", suffix: false, uppercase: false, trimMode: "", trimCount: 3, trimOccurrence: 1, trimDelimiter: ""}, line)
                if (entry.trimMode === "beforeFirst" || entry.trimMode === "afterFirst") {
                    entry.trimMode = entry.trimMode === "beforeFirst" ? "beforeNth" : "afterNth"
                    entry.trimOccurrence = 1
                }
                builderRows.append(entry)
            }
            refresh()
            open()
            templateName.forceActiveFocus()
        }
        function refresh() {
            const collected = []
            for (let i = 0; i < builderRows.count; ++i) {
                const line = builderRows.get(i)
                collected.push({code: line.code, value: line.value, points: line.points, font: line.font,
                                bold: line.bold, split: line.split, prefix: line.prefix, suffix: line.suffix, uppercase: line.uppercase,
                                trimMode: line.trimMode, trimCount: line.trimCount, trimOccurrence: line.trimOccurrence, trimDelimiter: line.trimDelimiter})
            }
            sampleLines = collected
        }
        function update(index, key, value) {
            if (index < builderRows.count && builderRows.get(index)[key] !== value) {
                builderRows.setProperty(index, key, value)
                refresh()
            }
        }
        function addLine() {
            builderRows.append({code: "", value: "", font: backend.newTemplate().lines[0].font, points: 10, bold: false, split: false, prefix: "", suffix: false, uppercase: false, trimMode: "", trimCount: 3, trimOccurrence: 1, trimDelimiter: ""})
            refresh()
            fields.positionViewAtEnd()
        }
        ListModel { id: builderRows }
        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Template name") }
                TemplateTextField { id: templateName; objectName: "templateName"; Layout.fillWidth: true; Accessible.name: qsTr("Template name") }
                Label { text: (win.inches ? qsTr("Width (in)") : qsTr("Width (mm)")) }
                TemplateTextField { id: labelWidth; Layout.preferredWidth: 92; Accessible.name: (win.inches ? qsTr("Width (in)") : qsTr("Width (mm)")); inputMethodHints: Qt.ImhFormattedNumbersOnly }
                Label { text: (win.inches ? qsTr("Height (in)") : qsTr("Height (mm)")) }
                TemplateTextField { id: labelHeight; Layout.preferredWidth: 92; Accessible.name: (win.inches ? qsTr("Height (in)") : qsTr("Height (mm)")); inputMethodHints: Qt.ImhFormattedNumbersOnly }
                TemplateCheckBox { id: centered; text: qsTr("Center text") }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Match only when Koha field") }
                TemplateTextField { id: matchCode; Layout.preferredWidth: 128; maximumLength: 48; placeholderText: "LOCATION"; Accessible.name: qsTr("Match Koha field") }
                Label { text: qsTr("equals") }
                TemplateTextField { id: matchValue; Layout.preferredWidth: 145; placeholderText: "MAIN"; Accessible.name: qsTr("Match value") }
                Caption { Layout.fillWidth: true; text: qsTr("Leave both blank to offer this template for every item in the selected branch.") }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 14
                Panel {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        RowLayout {
                            Label { text: qsTr("Label lines"); font.bold: true; font.pixelSize: 18 }
                            Item { Layout.fillWidth: true }
                            Button { objectName: "addLine"; text: qsTr("Add line"); onClicked: editor.addLine() }
                        }
                        ListView {
                            id: fields
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            model: builderRows
                            spacing: 9
                            clip: true
                            ScrollBar.vertical: ScrollBar {}
                            delegate: Panel {
                                id: builderLine
                                required property int index
                                required property string code
                                required property string value
                                required property string font
                                required property real points
                                required property bool bold
                                required property bool split
                                required property string prefix
                                required property bool suffix
                                required property bool uppercase
                                required property string trimMode
                                required property int trimCount
                                required property int trimOccurrence
                                required property string trimDelimiter
                                readonly property bool trimByLength: trimMode === "firstChars" || trimMode === "lastChars"
                                width: ListView.view.width - 12
                                height: lineContents.implicitHeight + 16
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    width: 4
                                    color: backend.fieldColors[builderLine.index % backend.fieldColors.length] || "transparent"
                                }
                                ColumnLayout {
                                    id: lineContents
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 2
                                    RowLayout {
                                        TemplateComboBox {
                                            Layout.preferredWidth: 192
                                            model: editor.choices.map(code => code ? win.fieldName(code) : qsTr("Fixed text")).concat([qsTr("Custom Koha field")])
                                            currentIndex: editor.choices.includes(builderLine.code) ? editor.choices.indexOf(builderLine.code) : editor.choices.length
                                            onActivated: editor.update(builderLine.index, "code", currentIndex === editor.choices.length ? "ZZ" : editor.choices[currentIndex])
                                        }
                                        TemplateTextField {
                                            Layout.fillWidth: true
                                            visible: !editor.choices.includes(builderLine.code)
                                            text: builderLine.code
                                            maximumLength: 48
                                            Accessible.name: qsTr("Custom Koha field")
                                            onEditingFinished: if (text.trim().length) editor.update(builderLine.index, "code", win.fieldKey(text))
                                        }
                                        TemplateTextField {
                                            Layout.fillWidth: true
                                            visible: !builderLine.code
                                            objectName: visible ? "fixedText" : ""
                                            text: builderLine.value
                                            placeholderText: qsTr("Text to print")
                                            onTextEdited: editor.update(builderLine.index, "value", text)
                                        }
                                        TemplateCheckBox {
                                            visible: !!builderLine.code
                                            text: qsTr("Split words")
                                            checked: builderLine.split
                                            onToggled: editor.update(builderLine.index, "split", checked)
                                        }
                                        Item { Layout.fillWidth: true; visible: !!builderLine.code && editor.choices.includes(builderLine.code) }
                                    }
                                    RowLayout {
                                        TemplateComboBox {
                                            Layout.fillWidth: true
                                            model: backend.fonts
                                            currentIndex: backend.fonts.indexOf(builderLine.font)
                                            displayText: builderLine.font
                                            Accessible.name: qsTr("Font")
                                            onActivated: editor.update(builderLine.index, "font", currentText)
                                        }
                                        Label { text: qsTr("pt") }
                                        TemplateSpinBox {
                                            from: 4
                                            to: 96
                                            editable: true
                                            value: builderLine.points
                                            Accessible.name: qsTr("Font size in points")
                                            onValueModified: editor.update(builderLine.index, "points", value)
                                        }
                                        TemplateCheckBox {
                                            text: qsTr("Bold")
                                            checked: builderLine.bold
                                            onToggled: editor.update(builderLine.index, "bold", checked)
                                        }
                                    }
                                    RowLayout {
                                        TemplateComboBox {
                                            visible: !!builderLine.code
                                            Layout.preferredWidth: 118
                                            model: [qsTr("Prefix"), qsTr("Suffix")]
                                            currentIndex: builderLine.suffix ? 1 : 0
                                            Accessible.name: qsTr("Optional text placement")
                                            onActivated: editor.update(builderLine.index, "suffix", currentIndex === 1)
                                        }
                                        TemplateTextField {
                                            Layout.fillWidth: true
                                            visible: !!builderLine.code
                                            placeholderText: builderLine.suffix ? qsTr("Optional suffix") : qsTr("Optional prefix")
                                            Accessible.name: placeholderText
                                            maximumLength: 80
                                            text: builderLine.prefix
                                            onTextEdited: editor.update(builderLine.index, "prefix", text)
                                        }
                                        TemplateCheckBox {
                                            text: qsTr("Uppercase")
                                            checked: builderLine.uppercase
                                            onToggled: editor.update(builderLine.index, "uppercase", checked)
                                        }
                                    }
                                    RowLayout {
                                        visible: !!builderLine.code
                                        Label { text: qsTr("Trim") }
                                        TemplateComboBox {
                                            Layout.preferredWidth: 226
                                            model: [qsTr("None"), qsTr("First N characters"), qsTr("Last N characters"),
                                                qsTr("Before Nth delimiter"), qsTr("After Nth delimiter"),
                                                qsTr("Before last delimiter"), qsTr("After last delimiter")]
                                            currentIndex: Math.max(0, editor.trimModes.indexOf(builderLine.trimMode))
                                            Accessible.name: qsTr("Trim rule")
                                            onActivated: editor.update(builderLine.index, "trimMode", editor.trimModes[currentIndex])
                                        }
                                        TemplateSpinBox {
                                            visible: builderLine.trimByLength
                                            from: 1
                                            to: 1024
                                            editable: true
                                            value: builderLine.trimCount
                                            Accessible.name: qsTr("Number of characters to keep")
                                            onValueModified: editor.update(builderLine.index, "trimCount", value)
                                        }
                                        TemplateSpinBox {
                                            visible: builderLine.trimMode === "beforeNth" || builderLine.trimMode === "afterNth"
                                            from: 1
                                            to: 1024
                                            editable: true
                                            value: builderLine.trimOccurrence
                                            Accessible.name: qsTr("Delimiter occurrence")
                                            onValueModified: editor.update(builderLine.index, "trimOccurrence", value)
                                        }
                                        TemplateTextField {
                                            visible: !!builderLine.trimMode && !builderLine.trimByLength
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("Delimiter")
                                            Accessible.name: qsTr("Delimiter")
                                            maximumLength: 80
                                            text: builderLine.trimDelimiter
                                            onTextEdited: editor.update(builderLine.index, "trimDelimiter", text)
                                        }
                                        Item { Layout.fillWidth: true; visible: !builderLine.trimMode || builderLine.trimByLength }
                                    }
                                    RowLayout {
                                        Button {
                                            text: qsTr("Move up")
                                            enabled: builderLine.index > 0
                                            onClicked: { builderRows.move(builderLine.index, builderLine.index - 1, 1); editor.refresh() }
                                        }
                                        Button {
                                            text: qsTr("Move down")
                                            enabled: builderLine.index + 1 < builderRows.count
                                            onClicked: { builderRows.move(builderLine.index, builderLine.index + 1, 1); editor.refresh() }
                                        }
                                        Item { Layout.fillWidth: true }
                                        Button {
                                            text: qsTr("Remove")
                                            onClicked: { builderRows.remove(builderLine.index); editor.refresh() }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Panel {
                    Layout.preferredWidth: 230
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        Label { text: qsTr("Label preview"); font.bold: true }
                        Caption { Layout.fillWidth: true; text: Object.keys(backend.item).length ? qsTr("Scanned item") : qsTr("Sample item") }
                        LabelPreview {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            rendered: editor.rendered
                            labelWidth: editor.labelDraft.width
                            labelHeight: editor.labelDraft.height
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: editor.rendered.missingFonts.length > 0
                            text: qsTr("Using substitute fonts for: %1").arg(editor.rendered.missingFonts.join(", "))
                        }
                        Caption { Layout.fillWidth: true; visible: !editor.rendered.fits; text: qsTr("Check that the text fits and the dimensions are valid.") }
                    }
                }
            }
            RowLayout {
                Caption { Layout.fillWidth: true; text: backend.status }
                Button { text: qsTr("Cancel"); onClicked: editor.close() }
                Button { objectName: "saveTemplate"; text: qsTr("Save template"); onClicked: if (backend.saveTemplate(win.branchId, editor.labelDraft)) editor.close() }
            }
        }
    }

    Dialog {
        id: cloneDialog
        objectName: "cloneTemplateDialog"
        focus: true
        width: 360
        property var label: ({})
        title: qsTr("Clone %1").arg(label.name || "")
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Cancel
        contentItem: ColumnLayout {
            Label { text: qsTr("Destination branch") }
            ComboBox { id: destination; Layout.preferredWidth: 285; model: backend.branches; textRole: "name"; valueRole: "id" }
            Caption { Layout.fillWidth: true; text: backend.status }
            Button {
                text: qsTr("Clone template")
                Layout.alignment: Qt.AlignRight
                enabled: destination.currentIndex >= 0
                onClicked: if (backend.cloneTemplate(destination.currentValue, cloneDialog.label)) cloneDialog.close()
            }
        }
    }

    Dialog {
        id: deleteDialog
        objectName: "deleteTemplateDialog"
        focus: true
        width: 420
        property var label: ({})
        title: qsTr("Delete %1?").arg(label.name || "")
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: backend.removeTemplate(win.branchId, label.id)
    }

    Dialog {
        id: deleteBranchDialog
        objectName: "deleteBranchDialog"
        focus: true
        width: 430
        property var branch: ({})
        title: qsTr("Delete branch %1?").arg(branch.name || "")
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: ColumnLayout {
            Caption { Layout.fillWidth: true; text: qsTr("This will permanently delete the branch and all of its templates.") }
            Caption {
                Layout.fillWidth: true
                visible: win.results.some(row => win.branchFor(row.record)?.id === deleteBranchDialog.branch.id)
                text: qsTr("Items from this branch will need another matching template.")
            }
        }
        onAccepted: {
            const removedId = branch.id
            if (backend.removeBranch(removedId) && removedId === win.branchId)
                win.selectBranch(backend.branches.length ? backend.branches[0].id : "")
        }
    }

    Dialog {
        id: quitDialog
        width: 430
        title: qsTr("Quit and discard the open edits?")
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: Qt.quit()
    }

    Dialog {
        id: newBatchDialog
        title: qsTr("Start a new batch?")
        width: 430
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Caption { text: qsTr("The current barcode queue and label edits will be cleared.") }
        onAccepted: win.resetBatch()
    }

    Dialog {
        id: helpDialog
        objectName: "help"
        title: qsTr("Chiroprinter Help")
        width: Math.min(710, win.width - 40)
        height: Math.min(640, win.height - 40)
        focus: true
        anchors.centerIn: Overlay.overlay
        modal: true
        background: Panel {}
        standardButtons: Dialog.Close

        contentItem: ScrollView {
            id: helpScroll
            objectName: "helpScroll"
            leftPadding: 14
            rightPadding: 18
            topPadding: 8
            bottomPadding: 8
            ScrollBar.vertical.policy: ScrollBar.AlwaysOn
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: helpScroll.availableWidth
                spacing: 12

                Repeater {
                    model: [
                        {heading: qsTr("1. Connect to Koha"), body: qsTr("In Koha, enable RESTOAuth2ClientCredentials and create an API key under More → Manage API keys for an account with catalogue permissions. In Chiroprinter, open the Settings gear and choose Koha API. Enter the staff HTTPS base URL, client ID and client secret, then save. The secret stays in your system credential store. For legacy connections, open SIP settings from the Koha API page and enter the server, port, institution and account details.")},
                        {heading: qsTr("2. Add branches and configure printing"), body: qsTr("Under Branches, add one entry per Koha Home Library code. Use the short code as the branch name so scanned items find the right templates. Under Settings → Print settings, set the global units, preferred printer and default size for new templates. Stock defaults to 1.25 inches wide by 1 inch tall. Existing templates have their own dimensions. On Windows, install the printer driver and select the matching stock in the system print dialog.")},
                        {heading: qsTr("3. Build a spine-label template"), body: qsTr("Open Templates, choose a branch, then select New template. Name the template and check its dimensions. Add lines containing fixed text or Koha fields such as call number, author cutter, series volume or Accelerated Reader level. Set each line’s font, size and capitalization. Use Trim to keep characters or text around a delimiter, and add a prefix or suffix if needed. The preview links each line to its output by color. Add a match rule if the template should appear only for a specific field value. Save the template. The pencil edits, the copy icon clones, and the trash can deletes after confirmation.")},
                        {heading: qsTr("4. Scan items and choose templates"), body: qsTr("Use a scanner in keyboard mode that sends Enter after each barcode, or type the barcode and press Enter. Auto-Query is on by default. It looks up each barcode as you add it and lets you pick templates directly on Scan. Turn Auto-Query off to queue barcodes and look them up together with Submit to Koha. Each result shows its Home Library and offers templates for that branch. If a result has no matching templates, check the branch code and template rules. Use the trash can to remove an item from the queue.")},
                        {heading: qsTr("5. Review and print"), body: qsTr("Select a template for every item, then open Review labels. Compare the preview with the stock and edit any label text that needs adjustment. Review edits affect only this batch. Select Print batch, confirm the printer and stock in the system dialog, and print. Choose New batch when you are ready to scan again.")},
                        {heading: qsTr("6. Share templates and change the appearance"), body: qsTr("In Settings → Share configuration, choose Export, check the branches to include, and save the JSON file. On another workstation, import it from the same screen and configure Koha and printing there. Settings → Appearance changes the theme for the current workstation. Dracula is the default, and Catppuccin Latte and Solarized Light are light options.")},
                        {heading: qsTr("Keyboard shortcuts"), body: qsTr("Enter   Add the barcode to the queue\nCtrl+L   Focus the barcode\nCtrl+P   Print the reviewed batch\nCtrl+Q   Quit\nF1   Open Help")}
                    ]
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: modelData.heading
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.body
                            wrapMode: Text.Wrap
                            color: win.secondaryColor
                        }
                    }
                }
            }
        }
    }
}
