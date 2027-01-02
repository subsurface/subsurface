// SPDX-License-Identifier: GPL-2.0
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import org.subsurfacedivelog.mobile 1.0
import org.kde.kirigami as Kirigami

Kirigami.Page {
	id: diveDetailsPage // but this is referenced as detailsWindow
	objectName: "DiveDetails"
	property alias currentIndex: diveDetailsListView.currentIndex
	property alias currentItem: diveDetailsListView.currentItem
	property alias dive_id: detailsEdit.dive_id
	property alias number: detailsEdit.number
	property alias date: detailsEdit.dateText
	property alias airtemp: detailsEdit.airtempText
	property alias watertemp: detailsEdit.watertempText
	property alias buddyIndex: detailsEdit.buddyIndex
	property alias buddyText: detailsEdit.buddyText
	property alias buddyModel: detailsEdit.buddyModel
	property alias diveguideIndex: detailsEdit.diveguideIndex
	property alias diveguideText: detailsEdit.diveguideText
	property alias diveguideModel: detailsEdit.diveguideModel
	property alias tagText: detailsEdit.tagText
	property alias depth: detailsEdit.depthText
	property alias averageDepth: detailsEdit.averageDepthText
	property alias duration: detailsEdit.durationText
	property alias location: detailsEdit.locationText
	property alias gps: detailsEdit.gpsText
	property alias notes: detailsEdit.notesText
	property alias suitIndex: detailsEdit.suitIndex
	property alias suitText: detailsEdit.suitText
	property alias suitModel: detailsEdit.suitModel
	property alias weight: detailsEdit.weightText
	property alias startpressure: detailsEdit.startpressure
	property alias endpressure: detailsEdit.endpressure
	property alias cylinderIndex0: detailsEdit.cylinderIndex0
	property alias cylinderIndex1: detailsEdit.cylinderIndex1
	property alias cylinderIndex2: detailsEdit.cylinderIndex2
	property alias cylinderIndex3: detailsEdit.cylinderIndex3
	property alias cylinderIndex4: detailsEdit.cylinderIndex4
	property alias usedGas: detailsEdit.usedGas
	property alias rating: detailsEdit.rating
	property alias visibility: detailsEdit.visibility
	property alias usedCyl: detailsEdit.usedCyl
	property alias cylinderModel0: detailsEdit.cylinderModel0
	property alias cylinderModel1: detailsEdit.cylinderModel1
	property alias cylinderModel2: detailsEdit.cylinderModel2
	property alias cylinderModel3: detailsEdit.cylinderModel3
	property alias cylinderModel4: detailsEdit.cylinderModel4

	title: currentItem && currentItem.modelData && currentItem.modelData.location && "" !== currentItem.modelData.location ?
		       currentItem.modelData.location : qsTr("Dive details")

	// AI-generated (Claude)
	// Custom title delegate: breadcrumb-style "Dive list > Location" in single column mode,
	// plain title otherwise (when both pages are visible side by side)
	titleDelegate: Item {
		property bool singleColumn: pageStack.columnView.columnResizeMode === Kirigami.ColumnView.SingleColumn
		Layout.fillWidth: true
		Layout.minimumWidth: 0
		Layout.maximumWidth: implicitWidth
		implicitWidth: breadcrumbRow.implicitWidth
		implicitHeight: breadcrumbRow.implicitHeight
		Row {
			id: breadcrumbRow
			anchors.fill: parent
			spacing: Kirigami.Units.smallSpacing
			Kirigami.Heading {
				visible: singleColumn
				text: qsTr("Dive list")
				maximumLineCount: 1
				elide: Text.ElideRight
				textFormat: Text.PlainText
				font: Kirigami.Theme.defaultFont
				color: Kirigami.Theme.textColor
				opacity: 0.6
				verticalAlignment: Text.AlignVCenter
				height: parent.height
				MouseArea {
					anchors.fill: parent
					onClicked: pageStack.goBack()
				}
			}
			Kirigami.Icon {
				visible: singleColumn
				source: "go-next-symbolic"
				implicitHeight: Kirigami.Units.iconSizes.small
				implicitWidth: Kirigami.Units.iconSizes.small
				isMask: true
				color: Kirigami.Theme.textColor
				anchors.verticalCenter: parent.verticalCenter
			}
			Kirigami.Heading {
				text: diveDetailsPage.title
				maximumLineCount: 1
				elide: Text.ElideRight
				textFormat: Text.PlainText
				color: Kirigami.Theme.textColor
				verticalAlignment: Text.AlignVCenter
				height: parent.height
			}
		}
	}

	state: "view"
	leftPadding: 0
	topPadding: Kirigami.Units.gridUnit / 2
	rightPadding: 0
	bottomPadding: 0
	background: Rectangle { color: subsurfaceTheme.backgroundColor }
	width: rootItem.colWidth

	// we want to use our own colors for Kirigami, so let's define our colorset
	Kirigami.Theme.inherit: false
	Kirigami.Theme.colorSet: Kirigami.Theme.Button
	Kirigami.Theme.backgroundColor: subsurfaceTheme.backgroundColor
	Kirigami.Theme.textColor: subsurfaceTheme.textColor

	property QtObject removeDiveFromTripAction: Kirigami.Action {
		text: qsTr ("Remove this dive from trip")
		icon { name: ":/icons/chevron_left.svg" }
		enabled: currentItem && currentItem.modelData && currentItem.modelData.diveInTrip
		onTriggered: {
			manager.appendTextToLog("remove dive #" + currentItem.modelData.number + " from its trip")
			manager.removeDiveFromTrip(currentItem.modelData.id)
		}
	}
	property QtObject addDiveToTripAboveAction: Kirigami.Action {
		text: qsTr ("Add dive to trip above")
		icon { name: ":/icons/expand_less.svg" }
		enabled: currentItem && currentItem.modelData && !currentItem.modelData.diveInTrip && currentItem.modelData.tripAbove !== -1
		onTriggered: {
			manager.appendTextToLog("add dive #" + currentItem.modelData.number + " to trip with id " + currentItem.modelData.tripAbove)
			manager.addDiveToTrip(currentItem.modelData.id, currentItem.modelData.tripAbove)
		}
	}
	property QtObject addDiveToTripBelowAction: Kirigami.Action {
		text: qsTr ("Add dive to trip below")
		icon { name: ":/icons/expand_more.svg" }
		enabled: currentItem && currentItem.modelData && !currentItem.modelData.diveInTrip && currentItem.modelData.tripBelow !== -1
		onTriggered: {
			manager.appendTextToLog("add dive #" + currentItem.modelData.number + " to trip with id " + currentItem.modelData.tripBelow)
			manager.addDiveToTrip(currentItem.modelData.id, currentItem.modelData.tripBelow)
		}
	}
	property QtObject createTripForDiveAction: Kirigami.Action {
		text: qsTr("Create trip with dive")
		icon { name: ":/icons/list-add" }
		enabled: currentItem && currentItem.modelData && currentItem.modelData.diveInTrip === false
		onTriggered: manager.addTripForDive(currentItem.modelData.id)
	}
	property QtObject toggleInvalidAction: Kirigami.Action {
		text: currentItem && currentItem.modelData && currentItem.modelData.isInvalid ? qsTr("Mark dive as valid") : qsTr("Mark dive as invalid")
		visible: currentItem && currentItem.modelData
		onTriggered: manager.toggleDiveInvalid(currentItem.modelData.id)
	}
	property QtObject undoAction: Kirigami.Action {
		text: qsTr("Undo") + " " + manager.undoText
		icon { name: ":/icons/undo.svg" }
		enabled: manager.undoText !== ""
		onTriggered: manager.undo()
	}
	property QtObject redoAction: Kirigami.Action {
		text: qsTr("Redo") + " " + manager.redoText
		icon { name: ":/icons/redo.svg" }
		enabled: manager.redoText !== ""
		onTriggered: manager.redo()
	}
	property var contextactions: [ removeDiveFromTripAction, createTripForDiveAction, addDiveToTripAboveAction, addDiveToTripBelowAction, toggleInvalidAction, deleteAction, mapAction, undoAction, redoAction ]
	property var contextualActions: contextactions

	states: [
		State {
			name: "view"
			PropertyChanges {
				target: diveDetailsPage
				actions: []
				contextualActions: contextactions
			}
		},
		State {
			name: "edit"
			PropertyChanges {
				target: diveDetailsPage
				actions: []
				contextualActions: []
			}
		},
		State {
			name: "add"
			PropertyChanges {
				target: diveDetailsPage
				actions: []
				contextualActions: []
			}
		}
	]
	transitions: [
		Transition {
			from: "view"
			to: "*"
			ParallelAnimation {
				SequentialAnimation {
					NumberAnimation {
						target: detailsEditFlickable
						properties: "visible"
						from: 0
						to: 1
						duration: 10
					}
					ScaleAnimator {
						target: detailsEditFlickable
						from: 0.3
						to: 1
						duration: 400
						easing.type: Easing.InOutQuad
					}
				}

				NumberAnimation {
					target: detailsEditFlickable
					property: "contentY"
					to: 0
					duration: 200
					easing.type: Easing.InOutQuad
				}
			}
		},
		Transition {
			from: "*"
			to: "view"
			SequentialAnimation {
				ScaleAnimator {
					target: detailsEditFlickable
					from: 1
					to: 0.3
					duration: 400
					easing.type: Easing.InOutQuad
				}
				NumberAnimation {
					target: detailsEditFlickable
					properties: "visible"
					from: 1
					to: 0
					duration: 10
				}
			}

		}
	]

	Component.onCompleted: {
		// when we first create this page, we are in "view" mode and shouldn't show
		// a virtual keyboard. This should be unnecessary, but in some circumstances,
		// when the user editied a dive, went back to the dive list, and then tried to
		// view a different dive, the Android keyboard would pop up
		Qt.inputMethod.hide()
	}

	onHeightChanged: {
		// even with the explicit attempt to hide the keyboard above, it STILL sometimes
		// pops up when first showing a dive. So let's get more aggressive
		// QML doesn't let me trigger this based on the visible property of the inputMethod,
		// but when it becomes visible, the height of the page changes, so let's use that
		// Only hide it while viewing this page, not when filtering the dive list.
		if (pageStack.currentItem === diveDetailsPage && Qt.inputMethod.visible && state === "view" &&
		    !(diveList.visible && diveList.filterFieldFocused))
			Qt.inputMethod.hide()
	}

	property QtObject deleteAction: Kirigami.Action {
		text: qsTr("Delete dive")
		icon {
			name: ":/icons/trash-empty.svg"
			color: subsurfaceTheme.textColor
		}
		onTriggered: manager.deleteDive(currentItem.modelData.id)
	}

	property QtObject cancelAction: Kirigami.Action {
		text: qsTr("Cancel edit")
		visible: diveDetailsPage.state === "edit" || diveDetailsPage.state === "add"
		icon {
			name: ":/icons/dialog-cancel.svg"
			color: subsurfaceTheme.textColor
		}
		onTriggered: {
			endEditMode()
		}
	}

	property QtObject mapAction: Kirigami.Action {
		text: qsTr("Show on map")
		icon {
			name: ":/icons/gps"
			color: subsurfaceTheme.textColor
		}
		onTriggered: {
			showMap()
			mapPage.centerOnDiveSite(currentItem.modelData.diveSite)
		}
	}

	Item {
		parent: diveDetailsPage
		z: 999
		anchors.bottom: parent.bottom
		anchors.left: parent.left
		anchors.right: parent.right
		height: Kirigami.Units.gridUnit * 3 + Kirigami.Units.smallSpacing * 2
		Row {
			anchors.centerIn: parent
			spacing: Kirigami.Units.gridUnit
			SsrfToolButton {
				iconSource: diveDetailsPage.state !== "view" ? "qrc:/icons/document-save.svg" : "qrc:/icons/document-edit.svg"
				highlighted: true
				onClicked: {
					if (diveDetailsPage.state === "edit" || diveDetailsPage.state === "add")
						detailsEdit.saveData()
					else
						startEditMode()
				}
			}
			SsrfToolButton {
				visible: diveDetailsPage.state === "edit" || diveDetailsPage.state === "add"
				iconSource: "qrc:/icons/undo.svg"
				onClicked: endEditMode()
			}
		}
	}

	onBackRequested: function(event) {
		// if one of the drawers/menus is open, the back button should close those
		if (globalDrawer.visible) {
			globalDrawer.close()
			event.accepted = true
		}
		if (contextDrawer.visible) {
			contextDrawer.close()
			event.accepted = true
		}
		// if we didn't close either of the drawer, check if we need to close add/edit
		if (event.accepted === false) {
			if (state === "edit") {
				endEditMode()
				event.accepted = true;
			} else if (state === "add") {
				endEditMode() // endEditMode() already calls pageStack.pop() for "add"
				event.accepted = true;
			} else if (state === "view" && rootItem.pageIndex(mapPage) !== -1) {
				// On Android with predictive back the system may pre-navigate from
				// the map page to dive details before delivering Key_Back. If mapPage
				// is still in the stack, pop it so we stay on dive details instead
				// of jumping all the way back to the dive list.
				// Use MapPopped state so onCurrentItemChanged guards against the
				// Kirigami scroll-back anomaly scrolling past us to diveList.
				rootItem.hackToOpenMap = 3 /* MapPopped */
				pageStack.pop()
				event.accepted = true;
			}
		}
		// if we were in view mode (with no map above us) and no menus are open,
		// don't accept the event so Kirigami pops us back to the dive list
	}

	onCurrentItemChanged: {
		if (currentItem && currentItem.modelData) {
			// make sure the core data structures reflect that this dive is selected
			manager.selectDive(currentItem.modelData.id)
			// update the map to show the highlighted flag and center on it
			if (rootItem.pageIndex(mapPage) !== -1) {
				mapPage.reloadMap()
				mapPage.centerOnDiveSite(currentItem.modelData.diveSite)
			}
		}
	}

	function endEditMode() {
		// we need to clean up either an edit or an add - and in case this
		// was an add, we need to undo the addDive action that created the empty dive
		// and we should also go back to the DiveDetails where we came from...
		manager.appendTextToLog("endEditMode called with state " + state)
		var wasAdd = (state === "add")
		// set state to "view" before any pageStack.pop() to prevent re-entrant calls:
		// onCurrentItemChanged in main.qml also calls endEditMode() when navigating
		// away from DiveDetails while in edit/add state, and if state is still "add"
		// when that fires during our own pop(), it would double-pop the stack
		state = "view";
		if (wasAdd) {
			manager.undo()
			pageStack.pop()
		}
		focus = false;
		Qt.inputMethod.hide();
		detailsEdit.clearDetailsEdit();
	}

	function startEditMode() {
		if (!currentItem.modelData) {
			manager.appendTextToLog("DiveDetails trying to access undefined currentItem.modelData")
			return
		}

		// set things up for editing - so make sure that the detailsEdit has
		// all the right data (using the property aliases set up above)
		var modelData = currentItem.modelData
		dive_id = modelData.id
		number = modelData.number
		date = modelData.dateTime
		var locationText = modelData.location !== undefined ? modelData.location : ""
		var locationIndex = manager.locationList.indexOf(modelData.location)
		if (locationIndex >= 0) {
			detailsEdit.locationIndex = locationIndex
			detailsEdit.locationText  = manager.locationList[locationIndex] // this shouldn't be necessary, but apparently it is
		} else {
			detailsEdit.locationText = locationText
		}
		gps = modelData.gps
		duration = modelData.duration
		depth = modelData.depth
		averageDepth = modelData.averageDepth !== undefined ? modelData.averageDepth : ""
		airtemp = modelData.airTemp
		watertemp = modelData.waterTemp
		suitIndex = manager.suitList.indexOf(modelData.suit)
		buddyText = modelData.buddy;
		diveguideText = modelData.diveGuide
		tagText = modelData.tags
		notes = modelData.notes
		if (modelData.singleWeight) {
			// we have only one weight, go ahead, have fun and edit it
			weight = modelData.sumWeight
		} else {
			// careful when translating, this text is "magic" in DiveDetailsEdit.qml
			weight = "cannot edit multiple weight systems"
		}
		startpressure = modelData.startPressure
		endpressure = modelData.endPressure
		usedGas = modelData.firstGas
		usedCyl = modelData.getCylinder
		// For dives with no previously-used cylinders the model roles return
		// empty lists, leaving usedCyl[0] (and friends) undefined.  The edit
		// form always shows a cylinder-0 row, so initialise slot 0 to an empty
		// string here so that saveData can collect it unconditionally.
		if (usedCyl[0] === undefined)      usedCyl[0]      = ""
		if (startpressure[0] === undefined) startpressure[0] = ""
		if (endpressure[0] === undefined)   endpressure[0]   = ""
		if (usedGas[0] === undefined)       usedGas[0]       = ""
		cylinderIndex0 = modelData.cylinderList.indexOf(usedCyl[0])
		cylinderIndex1 = modelData.cylinderList.indexOf(usedCyl[1])
		cylinderIndex2 = modelData.cylinderList.indexOf(usedCyl[2])
		cylinderIndex3 = modelData.cylinderList.indexOf(usedCyl[3])
		cylinderIndex4 = modelData.cylinderList.indexOf(usedCyl[4])
		rating = modelData.rating
		visibility = modelData.viz
		detailsEdit.focusReset()
		diveDetailsPage.state = "edit"
	}

	Item {
		anchors.fill: parent
		visible: diveDetailsPage.state == "view"
		ListView {
			id: diveDetailsListView
			anchors.fill: parent
			model: swipeModel
			currentIndex: -1
			boundsBehavior: Flickable.StopAtBounds
			orientation: ListView.Horizontal
			highlightFollowsCurrentItem: false
			focus: true
			clip: true
			interactive: false  // horizontal swiping handled by DragHandler
			property bool swipeInProgress: false
			onWidthChanged: {
				// after orientation change, realign to current page
				if (currentIndex >= 0) {
					snapAnimation.stop()
					contentX = originX + currentIndex * width
				}
			}
			onOriginXChanged: {
				// originX can shift after width settles during orientation
				// changes as ListView repositions delegates internally
				if (currentIndex >= 0 && !swipeInProgress)
					contentX = originX + currentIndex * width
			}
			delegate: Item {
				width: diveDetailsListView.width
				height: diveDetailsListView.height
				property var modelData: model
				property alias panningProfile: diveDetails.panningProfile

				// reset zoom/pan when this delegate is no longer the current page
				ListView.onIsCurrentItemChanged: {
					if (!ListView.isCurrentItem)
						diveDetails.resetZoom()
				}

				Flickable {
					id: internalScrollView
					anchors.fill: parent
					contentHeight: diveDetails.height
					flickableDirection: Flickable.VerticalFlick
					boundsBehavior: Flickable.StopAtBounds
					bottomMargin: Kirigami.Units.gridUnit * 4

					DiveDetailsView {
						id: diveDetails
						width: internalScrollView.width
						myId: model.id
					}
					ScrollBar.vertical: ScrollBar { }
				}
			}

			// smooth snap animation for horizontal page transitions
			NumberAnimation {
				id: snapAnimation
				target: diveDetailsListView
				property: "contentX"
				duration: 250
				easing.type: Easing.OutCubic
				onRunningChanged: {
					if (!running)
						diveDetailsListView.swipeInProgress = false
				}
			}

			Connections {
				target: swipeModel
				function onCurrentDiveChanged(index) {
					diveDetailsListView.currentIndex = index.row
					// skip positioning during swipe - the snap animation handles it
					if (!diveDetailsListView.swipeInProgress) {
						diveDetailsListView.contentX = diveDetailsListView.originX + diveDetailsListView.currentIndex * diveDetailsListView.width
					}
				}
			}
		}

		// Handle horizontal swipes to switch between dives.
		// Placed on the fixed parent Item (not inside the delegate)
		// to avoid feedback loops from coordinate system changes.
		// DragHandler with yAxis disabled only activates for
		// horizontal drags, letting delegate Flickables handle
		// vertical scrolling without interference.
		DragHandler {
			id: horizontalSwipeHandler
			enabled: !diveDetailsListView.currentItem || !diveDetailsListView.currentItem.panningProfile
			yAxis.enabled: false
			target: null

			property real startContentX
			property real startFingerX
			property real lastTranslationX: 0

			onActiveChanged: {
				if (active) {
					startContentX = diveDetailsListView.contentX
					startFingerX = centroid.position.x
					lastTranslationX = 0
					diveDetailsListView.swipeInProgress = true
				} else {
					// finger released - snap to target page
					// use saved translation since activeTranslation resets on deactivation
					var dx = lastTranslationX
					var pageWidth = diveDetailsListView.width
					var targetIndex = diveDetailsListView.currentIndex
					if (dx < -pageWidth / 4 && targetIndex < diveDetailsListView.count - 1)
						targetIndex++
					else if (dx > pageWidth / 4 && targetIndex > 0)
						targetIndex--
					snapAnimation.to = diveDetailsListView.originX + targetIndex * pageWidth
					snapAnimation.start()
					diveDetailsListView.currentIndex = targetIndex
					manager.selectSwipeRow(targetIndex)
				}
			}

			onActiveTranslationChanged: {
				if (active) {
					var dx = centroid.position.x - startFingerX
					lastTranslationX = dx
					diveDetailsListView.contentX = startContentX - dx
				}
			}
		}
	}
	Flickable {
		id: detailsEditFlickable
		anchors.fill: parent
		leftMargin: Kirigami.Units.smallSpacing + rootItem.safeAreaMargins.left
		rightMargin: Kirigami.Units.smallSpacing + rootItem.safeAreaMargins.right
		// AI-generated: the keyboard covers the end of the page. Without the additional
		// margin the page jumps back behind the keyboard as soon as it's touched.
		bottomMargin: Kirigami.Units.gridUnit * 4 + rootItem.keyboardOverlap()
		contentHeight: detailsEdit.height
		// start invisible and scaled down, to get the transition
		// off to the right start
		visible: false
		scale: 0.3
		DiveDetailsEdit {
			id: detailsEdit
		}
		ScrollBar.vertical: ScrollBar { }
	}
}
