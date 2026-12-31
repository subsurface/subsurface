// SPDX-License-Identifier: GPL-2.0
//
// MapWidget implementation for Qt 6 (also works with Qt 5.15+)
// This file is copied to MapWidget.qml during CMake configuration when building with Qt 6
// Qt 6 requires explicit Input Handlers (WheelHandler, DragHandler, PinchHandler, TapHandler)
// for mouse/touch interaction as MapGestureArea was removed
//
import QtQuick 2.15
import QtLocation 5.3
import QtPositioning 5.3
import org.subsurfacedivelog.mobile 1.0

Item {
	id: rootItem
	property alias mapHelper: mapHelper
	property alias map: map
	property real safeAreaRight: 0

	signal selectedDivesChanged(var list)

	MapWidgetHelper {
		id: mapHelper
		map: map
		editMode: false
		onSelectedDivesChanged: rootItem.selectedDivesChanged(list)
		onEditModeChanged: editMessage.isVisible = editMode === true ? 1 : 0
		onCoordinatesChanged: {}
		Component.onCompleted: {
			map.plugin = Qt.createQmlObject(pluginObject, rootItem)
			map.mapType = { "STREET": map.supportedMapTypes[0], "SATELLITE": map.supportedMapTypes[1] }
			map.activeMapType = map.mapType.SATELLITE
		}
	}

	Map {
		id: map
		anchors.fill: parent
		zoomLevel: defaultZoomIn

		property var startCentroid

		property var mapType
		readonly property var defaultCenter: QtPositioning.coordinate(0, 0)
		readonly property real defaultZoomIn: 12.0
		readonly property real defaultZoomOut: 1.0
		readonly property real textVisibleZoom: 11.0
		readonly property real zoomStep: 2.0
		property var newCenter: defaultCenter
		property real newZoom: 1.0
		property real newZoomOut: 1.0
		property real zoomOutDuration: 0
		property var clickCoord: QtPositioning.coordinate(0, 0)
		property bool isReady: false
		property bool updatingZoom: false
		// Derived: true while either animation is running, so onZoomLevelChanged
		// never re-enables the radius calculation mid-animation even when the two
		// animations briefly overlap (e.g. a double-click during a zoom-fit).
		readonly property bool animating: mapAnimationZoomIn.running || mapAnimationClick.running

		Component.onCompleted: isReady = true
		onAnimatingChanged: {
			// Once all animations have finished, recalculate once.
			if (!animating && isReady)
				mapHelper.calculateSmallCircleRadius(map.center)
		}
		onZoomLevelChanged: {
			if (!updatingZoom && !animating && isReady)
				mapHelper.calculateSmallCircleRadius(map.center)
			communityViewTimer.restart()
		}
		// AI-generated (Claude): the community sites shown follow the view.
		onCenterChanged: communityViewTimer.restart()
		onWidthChanged: communityViewTimer.restart()
		onHeightChanged: communityViewTimer.restart()

		// AI-generated (Claude)
		// Shortly after the map stops moving, tell the community sites what
		// part of the world is in view, so that only the sites there are drawn,
		// and no more than one in each few pixels.
		Timer {
			id: communityViewTimer
			interval: 150
			// The sites aren't drawn until the view is known: before that,
			// the model has every site.
			property bool viewKnown: false
			onTriggered: {
				// Before the map is ready and sized it can't say what it shows.
				if (!map.mapReady || map.width <= 0 || map.height <= 0) {
					restart()
					return
				}
				mapHelper.communityModel.setView(map.toCoordinate(Qt.point(0, 0), false),
								 map.toCoordinate(Qt.point(map.width, map.height), false),
								 map.width, map.height)
				viewKnown = true
				// A card that the move took near the edge changes sides.
				if (communityCard.visible)
					communityCard.updateSide()
				if (flagCard.visible)
					flagCard.updateSide()
			}
		}

		// AI-generated (Claude)
		// Whether a colour, as "#rrggbb", is light enough that white on it is
		// hard to read: dark text and outlines go with it instead.
		function isLightColour(colour) {
			if (typeof colour !== "string" || colour.length !== 7)
				return false
			var r = parseInt(colour.substr(1, 2), 16), g = parseInt(colour.substr(3, 2), 16), b = parseInt(colour.substr(5, 2), 16)
			return 0.299 * r + 0.587 * g + 0.114 * b > 160
		}

		// AI-generated (Claude)
		// text with %1, %2 and so on replaced by the values. Chained calls of
		// arg() would also replace a "%2" in a site's name.
		function fillIn(text, values) {
			return text.replace(/%([1-9])/g, function(marker, number) {
				return number <= values.length ? values[number - 1] : marker
			})
		}

		// AI-generated (Claude)
		// Community dive sites, drawn under the user's own sites in their
		// source's colour: a dot if the site has a name, a ring if not. Ways into
		// the water are the same but square. Things to
		// see on a dive are small white dots edged in that colour, as a trail can
		// have dozens close together. Hints, places still to map, are larger
		// hollow rings. Hovering over one, or
		// clicking it, shows communityCard below. A site linked to one of the
		// user's sites with a position has no dot: the user's flag stands for both.
		// The keyboard reaches them too: Tab moves from site to site, showing
		// each one's card, and Enter or Space pins the card and moves into it.
		MapItemView {
			id: communityItemView
			model: communityViewTimer.viewKnown ? mapHelper.communityModel : null
			delegate: MapQuickItem {
				id: communitySite
				// As CommunitySiteModel::Kind numbers them.
				property bool entryPoint: model.kind === 1
				property bool attraction: model.kind === 2
				property bool filled: model.name !== "" && !attraction && !model.hint
				anchorPoint.x: communityDot.width / 2
				anchorPoint.y: communityDot.height / 2
				coordinate: model.coordinate
				// Where dots overlap, a dive site is on top, and hints are lowest.
				z: model.hint ? -4 : -1 - model.kind
				visible: { mapHelper.logRevision; return !mapHelper.hasLinkedFlag(model.ref) }
				sourceItem: Rectangle {
					id: communityDot
					width: model.hint ? 12 : communitySite.attraction ? 7 : 10
					height: width
					radius: communitySite.entryPoint ? 1 : width / 2
					color: model.hint ? "transparent" : communitySite.filled ? model.colour : "white"
					border.color: !communitySite.filled ? model.colour : map.isLightColour(model.colour) ? "#555555" : "white"
					border.width: model.hint ? 3 : communitySite.filled || communitySite.attraction ? 1 : 2
					activeFocusOnTab: true
					Accessible.role: Accessible.Button
					Accessible.name: model.title
					Accessible.description: model.sourceName
					Accessible.onPressAction: communityCard.showFromKeyboard(model)
					// Tab gives the next site focus before this one loses it, so
					// only hide the card if it still shows this site.
					onActiveFocusChanged: {
						if (activeFocus)
							communityCard.show(model, false)
						else if (communityCard.ref === model.ref)
							communityCard.leave()
					}
					Keys.onReturnPressed: communityCard.showFromKeyboard(model)
					Keys.onSpacePressed: communityCard.showFromKeyboard(model)
					// A ring round the site that has the keyboard focus.
					Rectangle {
						visible: communityDot.activeFocus
						anchors.fill: parent
						anchors.margins: -3
						radius: width / 2
						color: "transparent"
						border.color: "black"
						border.width: 2
					}
					MouseArea {
						anchors.fill: parent
						anchors.margins: -4
						hoverEnabled: true
						onContainsMouseChanged: {
							if (containsMouse)
								communityCard.show(model, false)
							else
								communityCard.leave()
						}
						onClicked: communityCard.show(model, true)
					}
				}
			}
		}

		MapItemView {
			id: mapItemView
			model: mapHelper.model
			delegate: MapQuickItem {
				id: mapItem
				anchorPoint.x: 0
				anchorPoint.y: mapItemImage.height
				coordinate:  model.coordinate
				z: model.z
				sourceItem: Image {
					id: mapItemImage
					source: model.pixmap
					SequentialAnimation {
						id: mapItemImageAnimation
						PropertyAnimation { target: mapItemImage; property: "scale"; from: 1.0; to: 0.7; duration: 120 }
						PropertyAnimation { target: mapItemImage; property: "scale"; from: 0.7; to: 1.0; duration: 80 }
					}
					MouseArea {
						drag.target: (mapHelper.editMode && model.isSelected) ? mapItem : undefined
						anchors.fill: parent
						// AI-generated (Claude): the flag's card, on the desktop.
						hoverEnabled: mapHelper.canUseCommunitySites
						onContainsMouseChanged: {
							if (containsMouse)
								flagCard.show(model.divesite, mapItemImage.width, mapItemImage.height)
							else
								flagCard.leave()
						}
						// The flags are made anew as the log changes, without
						// saying that the mouse left them.
						Component.onDestruction: if (flagCard) flagCard.leave()
						onClicked: {
							if (!mapHelper.editMode && model.divesite)
								mapHelper.selectedLocationChanged(model.divesite)
						}
						onDoubleClicked: map.doubleClickHandler(mapItem.coordinate)
						onReleased: {
							if (mapHelper.editMode && model.isSelected) {
								mapHelper.updateCurrentDiveSiteCoordinatesFromMap(model.divesite, mapItem.coordinate)
							}
						}
					}
					Item {
						// Text with a duplicate for shadow. DropShadow as layer effect is kind of slow here.
						y: mapItemImage.y + mapItemImage.height
						visible: map.zoomLevel >= map.textVisibleZoom
						Text {
							id: mapItemTextShadow
							// AI-generated (Claude): a site's name, perhaps from a community
							// source, is never read as markup, which could load a remote image.
							textFormat: Text.PlainText
							x: mapItemText.x + 2; y: mapItemText.y + 2
							text: mapItemText.text
							font.pointSize: mapItemText.font.pointSize
							color: "black"
						}
						Text {
							id: mapItemText
							textFormat: Text.PlainText
							text: model.label
							font.pointSize: 11.0
							color: model.isSelected ? "white" : "lightgrey"
						}
					}
				}
			}
		}

		// AI-generated (Claude)
		// One card for the community site under the mouse, or the one last
		// clicked: its name, what it is, and a link that opens its page (or, for
		// a place still to map, the page that maps it). On the desktop, a dive
		// site can also be chosen for the selected dives from here. It is
		// declared after the user's own sites so it is drawn over them.
		MapQuickItem {
			id: communityCard
			property string title: ""
			property string details: ""
			property string description: ""
			property string url: ""
			property string linkText: ""
			property string colour: "#1769aa"
			property string ref: ""
			property bool pickable: false
			property string sourceName: ""
			// The user's own site linked to this one, if any, and how many are;
			// whether it is the current dive's site; and how many dives are selected. Read again
			// whenever the log changes, e.g. after the button below linked it.
			property string logbookName: { mapHelper.logRevision; return mapHelper.logbookSiteName(ref) }
			property int logbookCount: { mapHelper.logRevision; return mapHelper.logbookSiteCount(ref) }
			property bool isDiveSite: { mapHelper.logRevision; return mapHelper.isCurrentDiveSite(ref) }
			property int diveCount: { mapHelper.logRevision; return mapHelper.selectedDiveCount() }
			property bool pinned: false
			property bool hovered: false
			property bool onLeft: false
			property real anchorX: -9
			// Long names wrap rather than make the card wider than the map.
			property real maxTextWidth: Math.max(120, map.width - 40)
			property real anchorY: 0
			// A site has been shown. The site as read now, which a fetch or a
			// change of sources can change or take away; a site without a ref
			// can't be looked up, so its card closes when the sites are read
			// again, in case its source has gone.
			property bool hasSite: false
			property int sitesRevision: mapHelper.communityModel.sitesRevision
			onSitesRevisionChanged: if (ref === "") close()
			// The rows shown changed, e.g. as the map moved: the dot under the
			// mouse has gone with them, without saying the mouse left it.
			property int rowsRevision: mapHelper.communityModel.rowsRevision
			onRowsRevisionChanged: if (!pinned) hovered = false
			property var live: { mapHelper.logRevision; return ref !== "" ? mapHelper.communitySite(ref) : null }
			property bool available: ref === "" || (live !== null && live.ref !== undefined)
			onLiveChanged: if (live !== null && live.ref !== undefined) fill(live)
			// The card stays while one of its controls has the keyboard focus.
			visible: hasSite && available && (pinned || hovered || communityCardArea.containsMouse || communityUseArea.containsMouse ||
							  communityLink.activeFocus || communityUseButton.activeFocus || communityCardClose.activeFocus)
			// Beside the dot: to its right, or to its left near the map's right
			// edge; level with it, but never past the map's top or bottom.
			anchorPoint.x: anchorX
			anchorPoint.y: anchorY
			z: 10

			// Show a site's card; a click pins it, a second click on the same site
			// unpins it. Sites without a ref can't be told apart, so each is new.
			// Hovering over another dot shows that site and unpins this one, on
			// purpose: the card always belongs to the last dot pointed at.
			function show(site, pin) {
				if (!communityCard.hasSite || site.ref === "" || site.ref !== communityCard.ref)
					communityCard.pinned = pin
				else if (pin)
					communityCard.pinned = !communityCard.pinned
				fill(site)
				communityCard.hasSite = true
				communityCard.hovered = true
				communityCardLeaveTimer.stop()
				flagCard.hovered = false
			}
			// Show what is known about a site, from its dot or as read again.
			function fill(site) {
				communityCard.coordinate = site.coordinate
				communityCard.title = site.title
				communityCard.details = site.details
				communityCard.description = site.description
				communityCard.url = site.url
				communityCard.linkText = site.linkText
				communityCard.colour = site.colour
				communityCard.ref = site.ref
				communityCard.pickable = site.pickable
				communityCard.sourceName = site.sourceName !== undefined ? site.sourceName : ""
				communityCard.updateSide()
			}
			// Hide the card until another site is shown, even with the mouse
			// still over it.
			function close() {
				communityCard.pinned = false
				communityCard.hovered = false
				communityCard.hasSite = false
			}
			// Enter or Space on a site: pin its card and move into it, to its
			// button or else its link.
			function showFromKeyboard(site) {
				show(site, false)
				communityCard.pinned = true
				if (communityUseButton.visible)
					communityUseButton.forceActiveFocus()
				else if (communityLink.visible)
					communityLink.forceActiveFocus()
			}
			// Put the card to the left of the dot if it wouldn't fit on the
			// right, and move it to keep it all on the map where it can.
			function updateSide() {
				var dot = map.fromCoordinate(communityCard.coordinate, false)
				var width = communityCardBox.width
				var height = communityCardBox.height
				communityCard.onLeft = dot.x + 9 + width > map.width
				var left = communityCard.onLeft ? dot.x - 9 - width : dot.x + 9
				left = Math.max(0, Math.min(left, map.width - width))
				communityCard.anchorX = dot.x - left
				var top = Math.max(0, Math.min(dot.y - height / 2, map.height - height))
				communityCard.anchorY = dot.y - top
			}
			// The mouse left the dot: hide the card soon, unless it moved onto the card.
			function leave() {
				communityCardLeaveTimer.restart()
			}
			Timer {
				id: communityCardLeaveTimer
				interval: 300
				onTriggered: communityCard.hovered = false
			}

			sourceItem: Rectangle {
				id: communityCardBox
				// A pinned card has room on the right for its close button.
				width: communityCardText.width + 12 + (communityCard.pinned ? 16 : 0)
				height: communityCardText.height + 8
				// What the card says, and so its width, changes with the log.
				onWidthChanged: communityCard.updateSide()
				onHeightChanged: communityCard.updateSide()
				radius: 3
				color: "white"
				border.color: communityCard.colour
				Column {
					id: communityCardText
					x: 6; y: 4
					Text {
						// Names come from other people: show any markup in them as text.
						textFormat: Text.PlainText
						text: communityCard.title
						width: Math.min(implicitWidth, communityCard.maxTextWidth)
						wrapMode: Text.Wrap
						maximumLineCount: 3
						elide: Text.ElideRight
						font.pointSize: 9.0
						font.bold: true
					}
					Text {
						visible: communityCard.details !== ""
						textFormat: Text.PlainText
						text: communityCard.details
						width: Math.min(implicitWidth, communityCard.maxTextWidth)
						wrapMode: Text.Wrap
						font.pointSize: 9.0
					}
					// What its mappers say about it, e.g. who may dive there.
					Text {
						visible: communityCard.description !== ""
						textFormat: Text.PlainText
						text: communityCard.description
						width: Math.min(implicitWidth, communityCard.maxTextWidth, 260)
						wrapMode: Text.Wrap
						maximumLineCount: 4
						elide: Text.ElideRight
						font.pointSize: 9.0
					}
					Text {
						// Which source the site is from, in words as well as in
						// the colour of the card and the dot.
						visible: communityCard.sourceName !== ""
						textFormat: Text.PlainText
						//: On a community site's card on the map, e.g. "From OpenStreetMap".
						text: qsTr("From %1").arg(communityCard.sourceName)
						width: Math.min(implicitWidth, communityCard.maxTextWidth)
						wrapMode: Text.Wrap
						maximumLineCount: 2
						elide: Text.ElideRight
						font.pointSize: 9.0
						color: "#555555"
					}
					Text {
						visible: communityCard.logbookName !== ""
						textFormat: Text.PlainText
						text: communityCard.isDiveSite ? qsTr("This dive's site (“%1”)").arg(communityCard.logbookName)
						    : communityCard.logbookCount > 1 ? qsTr("In your log as “%1” and %n more", "", communityCard.logbookCount - 1).arg(communityCard.logbookName)
										     : qsTr("In your log as “%1”").arg(communityCard.logbookName)
						width: Math.min(implicitWidth, communityCard.maxTextWidth)
						wrapMode: Text.Wrap
						font.pointSize: 9.0
						font.italic: true
					}
					Text {
						id: communityLink
						visible: communityCard.url !== ""
						// A hidden item keeps the keyboard focus, a disabled one doesn't.
						enabled: visible
						textFormat: Text.PlainText
						text: communityCard.linkText
						width: Math.min(implicitWidth, communityCard.maxTextWidth)
						wrapMode: Text.Wrap
						font.pointSize: 9.0
						font.underline: true
						color: "#1769aa"
						activeFocusOnTab: true
						Accessible.role: Accessible.Link
						Accessible.name: text
						Accessible.onPressAction: Qt.openUrlExternally(communityCard.url)
						Keys.onReturnPressed: Qt.openUrlExternally(communityCard.url)
						Keys.onSpacePressed: Qt.openUrlExternally(communityCard.url)
						Rectangle {
							visible: communityLink.activeFocus
							anchors.fill: parent
							anchors.margins: -2
							color: "transparent"
							border.color: "#1769aa"
						}
						MouseArea {
							anchors.fill: parent
							cursorShape: Qt.PointingHandCursor
							onClicked: Qt.openUrlExternally(communityCard.url)
						}
					}
					// Hidden when the current dive already has this site: a site
					// edit changes only the selected dives that share the current
					// dive's site, so the button would change nothing.
					Rectangle {
						id: communityUseButton
						visible: mapHelper.canUseCommunitySites && communityCard.pickable &&
							 communityCard.diveCount > 0 && !communityCard.isDiveSite
						enabled: visible // as for the link
						width: communityUseText.width + 12
						height: communityUseText.height + 6
						radius: 3
						color: communityUseArea.pressed ? Qt.darker(communityCard.colour, 1.3) : communityCard.colour
						border.color: "black"
						border.width: activeFocus ? 2 : 0
						activeFocusOnTab: true
						Accessible.role: Accessible.Button
						Accessible.name: communityUseText.text
						Accessible.onPressAction: mapHelper.useCommunitySite(communityCard.ref)
						Keys.onReturnPressed: mapHelper.useCommunitySite(communityCard.ref)
						Keys.onSpacePressed: mapHelper.useCommunitySite(communityCard.ref)
						Text {
							id: communityUseText
							x: 6; y: 3
							textFormat: Text.PlainText
							text: communityCard.diveCount === 1 ? qsTr("Use this site for this dive")
											    : qsTr("Use this site for the %n selected dives", "", communityCard.diveCount)
							width: Math.min(implicitWidth, communityCard.maxTextWidth - 12)
							wrapMode: Text.Wrap
							font.pointSize: 9.0
							// Dark text on a light colour, so it can be read.
							color: map.isLightColour(communityCard.colour) ? "black" : "white"
						}
						MouseArea {
							id: communityUseArea
							anchors.fill: parent
							hoverEnabled: true
							cursorShape: Qt.PointingHandCursor
							onClicked: mapHelper.useCommunitySite(communityCard.ref)
						}
					}
				}
				// A pinned card stays until it is closed here, or another site
				// is clicked; this is also how the keyboard closes it.
				Text {
					id: communityCardClose
					visible: communityCard.pinned
					enabled: visible // as for the link
					anchors.top: parent.top
					anchors.right: parent.right
					anchors.rightMargin: 5
					text: "×"
					font.pointSize: 11.0
					color: "#555555"
					activeFocusOnTab: true
					Accessible.role: Accessible.Button
					//: Closes the card of a community dive site on the map.
					Accessible.name: qsTr("Close")
					Accessible.onPressAction: communityCard.close()
					Keys.onReturnPressed: communityCard.close()
					Keys.onSpacePressed: communityCard.close()
					Rectangle {
						visible: communityCardClose.activeFocus
						anchors.fill: parent
						anchors.margins: -1
						color: "transparent"
						border.color: "#1769aa"
					}
					MouseArea {
						anchors.fill: parent
						anchors.margins: -3
						cursorShape: Qt.PointingHandCursor
						onClicked: communityCard.close()
					}
				}
				// Keeps the card open while the mouse is over it. It sits under
				// the link and the button (z: -1), so they get the clicks.
				MouseArea {
					id: communityCardArea
					anchors.fill: parent
					hoverEnabled: true
					acceptedButtons: Qt.NoButton
					z: -1
				}
			}
		}

		// AI-generated (Claude)
		// The card on one of the user's own flags, shown while the mouse is over
		// the flag or the card: the user's sites at that place, each of which can
		// be used for the selected dives, and a way to make another there. Only
		// flags with something to choose have one; see MapWidgetHelper::flagCard().
		// Clicking a flag still selects its dives, which is why this card is for
		// hovering only: a click would change the dives it is about to edit. Flags
		// can't be reached from the keyboard, but what the card does can be done
		// there too, in the dive's location field and on the dive site's page.
		MapQuickItem {
			id: flagCard
			property real uuid: 0
			property real flagWidth: 0
			property real flagHeight: 0
			property bool hovered: false
			property real anchorX: 0
			property real anchorY: 0
			// Read again whenever the log changes, e.g. after a site was chosen.
			property var info: { mapHelper.logRevision; return mapHelper.flagCard(uuid) }
			property var sites: info.sites !== undefined ? info.sites : []
			property int diveCount: { mapHelper.logRevision; return mapHelper.selectedDiveCount() }
			property real maxTextWidth: Math.max(120, map.width / 2)
			onInfoChanged: {
				if (info.coordinate !== undefined) {
					coordinate = info.coordinate
					updateSide()
				}
			}
			visible: mapHelper.canUseCommunitySites && !mapHelper.editMode && sites.length > 0 &&
				 (hovered || flagCardArea.containsMouse)
			anchorPoint.x: anchorX
			anchorPoint.y: anchorY
			z: 11

			// The mouse is over the flag of this site, drawn this large.
			function show(site, width, height) {
				flagCardLeaveTimer.stop()
				communityCard.hovered = false
				flagCard.flagWidth = width
				flagCard.flagHeight = height
				flagCard.uuid = mapHelper.siteUuid(site)
				flagCard.hovered = true
				flagCardList.contentY = 0
				updateSide()
			}
			// The mouse left the flag: hide the card soon, unless it moved onto the card.
			function leave() {
				flagCardLeaveTimer.restart()
			}
			// Beside the flag, which stands on its left edge: to its right, or to
			// its left near the map's right edge. On a map too narrow for either
			// it goes below or above, so that the flag can still be clicked. It
			// never goes past the map's edges.
			function updateSide() {
				var spot = map.fromCoordinate(flagCard.coordinate, false)
				var width = flagCardBox.width
				var height = flagCardBox.height
				var left = spot.x + flagCard.flagWidth
				var top = spot.y - flagCard.flagHeight / 2 - height / 2
				if (left + width > map.width) {
					left = spot.x - width
					if (left < 0) {
						left = spot.x
						top = spot.y + height <= map.height ? spot.y : spot.y - flagCard.flagHeight - height
					}
				}
				left = Math.max(0, Math.min(left, map.width - width))
				flagCard.anchorX = spot.x - left
				top = Math.max(0, Math.min(top, map.height - height))
				flagCard.anchorY = spot.y - top
			}
			Timer {
				id: flagCardLeaveTimer
				interval: 300
				onTriggered: flagCard.hovered = false
			}

			sourceItem: Rectangle {
				id: flagCardBox
				width: flagCardColumn.width + 12
				height: flagCardColumn.height + 8
				onWidthChanged: flagCard.updateSide()
				onHeightChanged: flagCard.updateSide()
				radius: 3
				color: "white"
				border.color: "#555555"
				Column {
					id: flagCardColumn
					x: 6; y: 4
					spacing: 3
					Text {
						textFormat: Text.PlainText
						text: flagCard.sites.length === 1 ? qsTr("Your site here") : qsTr("Your sites here")
						font.pointSize: 9.0
						font.bold: true
					}
					// About five sites; the rest scroll.
					Flickable {
						id: flagCardList
						width: flagCardRows.width + (flagCardBar.visible ? 8 : 0)
						height: Math.min(flagCardRows.height, 130)
						contentWidth: flagCardRows.width
						contentHeight: flagCardRows.height
						interactive: contentHeight > height
						boundsBehavior: Flickable.StopAtBounds
						clip: true
						Column {
							id: flagCardRows
							spacing: 3
							Repeater {
								model: flagCard.sites
								delegate: Row {
									id: flagRow
									spacing: 8
									// What the name leaves room for, so that the button stays on the map.
									property real besideName: modelData.isDiveSite ? flagHere.width + 8 : flagUse.visible ? flagUse.width + 8 : 0
									Text {
										anchors.verticalCenter: parent.verticalCenter
										textFormat: Text.PlainText
										text: {
											var dives = modelData.dives === 1 ? qsTr("1 dive") : qsTr("%n dives", "", modelData.dives)
											//: One of the diver's own sites and its number of dives, e.g. "Gordons Bay (12 dives)".
											return map.fillIn(qsTr("%1 (%2)"), [modelData.name, dives])
										}
										width: Math.min(implicitWidth, flagCard.maxTextWidth, Math.max(60, map.width - 40 - flagRow.besideName))
										elide: Text.ElideMiddle
										font.pointSize: 9.0
									}
									Text {
										id: flagHere
										visible: modelData.isDiveSite
										anchors.verticalCenter: parent.verticalCenter
										text: qsTr("This dive's site")
										font.pointSize: 9.0
										font.italic: true
									}
									Rectangle {
										id: flagUse
										visible: flagCard.diveCount > 0 && !modelData.isDiveSite
										width: flagUseText.width + 12
										height: flagUseText.height + 6
										radius: 3
										color: flagUseArea.pressed ? "#0f4a78" : "#1769aa"
										Text {
											id: flagUseText
											x: 6; y: 3
											text: flagCard.diveCount === 1 ? qsTr("Use for this dive")
														       : qsTr("Use for the %n selected dives", "", flagCard.diveCount)
											width: Math.min(implicitWidth, flagCard.maxTextWidth - 12)
											wrapMode: Text.Wrap
											font.pointSize: 9.0
											color: "white"
										}
										MouseArea {
											id: flagUseArea
											anchors.fill: parent
											cursorShape: Qt.PointingHandCursor
											onClicked: mapHelper.ownSiteChosen(modelData.uuid)
										}
									}
								}
							}
						}
						// Shows that there is more, and where in the list this is.
						Rectangle {
							id: flagCardBar
							visible: flagCardRows.height > flagCardList.height
							parent: flagCardList
							x: flagCardList.width - 4
							y: flagCardList.visibleArea.yPosition * flagCardList.height
							width: 4
							height: flagCardList.visibleArea.heightRatio * flagCardList.height
							radius: 2
							color: "#aaaaaa"
						}
					}
					Text {
						visible: flagCard.diveCount > 0
						text: qsTr("New site here...")
						font.pointSize: 9.0
						font.underline: true
						color: "#1769aa"
						MouseArea {
							anchors.fill: parent
							cursorShape: Qt.PointingHandCursor
							onClicked: mapHelper.newSiteWanted(flagCard.uuid)
						}
					}
					Text {
						visible: text !== ""
						textFormat: Text.PlainText
						text: {
							var info = flagCard.info
							if (info.communityName === undefined || info.communityName === "")
								return ""
							// With several sites here, say which one is linked.
							if (flagCard.sites.length > 1) {
								//: A dive site's link, e.g. "“E1 shallow loop” is linked to “Gordons Bay” from OpenStreetMap".
								return info.sourceName !== "" ? map.fillIn(qsTr("“%1” is linked to “%2” from %3"), [info.flaggedName, info.communityName, info.sourceName])
											      : map.fillIn(qsTr("“%1” is linked to %2"), [info.flaggedName, info.communityName])
							}
							//: A dive site's link, e.g. "Linked to “Gordons Bay” from OpenStreetMap".
							return info.sourceName !== "" ? map.fillIn(qsTr("Linked to “%1” from %2"), [info.communityName, info.sourceName])
										      : qsTr("Linked to %1").arg(info.communityName)
						}
						width: Math.min(implicitWidth, flagCard.maxTextWidth)
						wrapMode: Text.Wrap
						font.pointSize: 9.0
						color: "#555555"
					}
					// A community site this one may well be, and a way to say so.
					Text {
						visible: flagCard.info.nearbyRef !== undefined
						textFormat: Text.PlainText
						//: A community site close to one of the diver's own, e.g. "Near “Gordons Bay” (62 m)".
						text: visible ? map.fillIn(qsTr("Near “%1” (%2)"), [flagCard.info.nearbyName, flagCard.info.nearbyDistance]) : ""
						width: Math.min(implicitWidth, flagCard.maxTextWidth)
						wrapMode: Text.Wrap
						font.pointSize: 9.0
						color: "#555555"
					}
					Text {
						visible: flagCard.info.nearbyRef !== undefined
						textFormat: Text.PlainText
						// With several sites here, say which one it links.
						text: flagCard.sites.length > 1 ? qsTr("Link “%1” to it").arg(flagCard.info.flaggedName) : qsTr("Link to it")
						width: Math.min(implicitWidth, flagCard.maxTextWidth)
						elide: Text.ElideMiddle
						font.pointSize: 9.0
						font.underline: true
						color: "#1769aa"
						MouseArea {
							anchors.fill: parent
							cursorShape: Qt.PointingHandCursor
							onClicked: mapHelper.linkWanted(flagCard.uuid, flagCard.info.nearbyRef)
						}
					}
				}
				// Keeps the card open while the mouse is over it, and under the
				// buttons (z: -1), so they get the clicks. Clicks elsewhere on the
				// card stop here: on a flag beneath they would change the selection.
				// So does the wheel at the end of the list, which would zoom the map.
				MouseArea {
					id: flagCardArea
					anchors.fill: parent
					hoverEnabled: true
					onWheel: {}
					z: -1
				}
			}
		}

		SequentialAnimation {
			id: mapAnimationZoomIn
			NumberAnimation {
				target: map; property: "zoomLevel"; to: map.newZoomOut; duration: map.zoomOutDuration
			}
			ParallelAnimation {
				CoordinateAnimation { target: map; property: "center"; to: map.newCenter; duration: 2000; easing.type: Easing.OutCubic }
				NumberAnimation {
					target: map; property: "zoomLevel"; to: map.newZoom; duration: 2000
				}
			}
		}

		ParallelAnimation {
			id: mapAnimationClick
			CoordinateAnimation { target: map; property: "center"; to: map.newCenter; duration: 500	}
			NumberAnimation { target: map; property: "zoomLevel"; to: map.newZoom; duration: 500 }
		}

		// Qt 6 uses Input Handlers for map interaction (required for mouse/touch to work)
		// these also work with Qt 5.15
		WheelHandler {
			id: wheel
			onActiveChanged: if (active) map.stopZoomAnimations()
			acceptedDevices: Qt.platform.pluginName === "cocoa" || Qt.platform.pluginName === "wayland"
				? PointerDevice.Mouse | PointerDevice.TouchPad
				: PointerDevice.Mouse
			rotationScale: 1/120 // this gets us reasonably smooth zooming in my testing
			property: "zoomLevel"
		}
		DragHandler {
			id: drag
			target: null
			onActiveChanged: if (active) map.stopZoomAnimations()
			onTranslationChanged: function(delta) { map.pan(-delta.x, -delta.y) }
		}
		PinchHandler {
			id: pinch
			target: null
			onActiveChanged: if (active) {
				map.stopZoomAnimations()
				map.startCentroid = map.toCoordinate(pinch.centroid.position, false)
			}
			onScaleChanged: function(delta) {
				map.zoomLevel += Math.log2(delta)
				map.alignCoordinateToPoint(map.startCentroid, pinch.centroid.position)
			}
			// CanTakeOverFromAnything lets this handler grab the two-finger
			// pinch even when the native map surface plugin has already
			// consumed the touch points.  TakeOverForbidden caused pinch-to-
			// zoom to fail silently on Android because the QtLocation plugin's
			// native touch handler grabbed first and the QML handler was never
			// activated.
			grabPermissions: PointerHandler.CanTakeOverFromAnything
		}
		TapHandler {
			acceptedButtons: Qt.LeftButton
			onDoubleTapped: function(eventPoint, button) {
				map.doubleClickHandler(map.toCoordinate(eventPoint.position))
			}
		}

		function doubleClickHandler(coord) {
			newCenter = coord
			newZoom = zoomLevel + zoomStep
			if (newZoom > maximumZoomLevel)
				newZoom = maximumZoomLevel
			mapAnimationClick.restart()
		}

		function pointIsVisible(pt) {
			return !isNaN(pt.x)
		}

		function coordIsValid(coord) {
			if (coord == null || isNaN(coord.latitude) || isNaN(coord.longitude) ||
			    (coord.latitude === 0.0 && coord.longitude === 0.0))
				return false;
			return true;
		}

		function stopZoomAnimations() {
			mapAnimationZoomIn.stop()
			mapAnimationClick.stop()
		}

		function centerOnCoordinate(coord) {
			updatingZoom = true
			stopZoomAnimations()
			if (!coordIsValid(coord)) {
				console.warn("MapWidget.qml: centerOnCoordinate(): !coordIsValid()")
				updatingZoom = false
				return
			}
			var newZoomOutFound = false
			var zoomStored = zoomLevel
			var centerStored = QtPositioning.coordinate(center.latitude, center.longitude)
			newZoomOut = zoomLevel
			newCenter = coord
			zoomLevel = Math.floor(zoomLevel)
			while (zoomLevel > minimumZoomLevel) {
				var pt = fromCoordinate(coord)
				if (pointIsVisible(pt)) {
					newZoomOut = zoomLevel
					newZoomOutFound = true
					break
				}
				zoomLevel -= 1.0
			}
			if (!newZoomOutFound)
				newZoomOut = defaultZoomOut
			zoomLevel = zoomStored
			center = centerStored
			newZoom = zoomStored
			zoomOutDuration = Math.min(Math.abs(newZoomOut - zoomStored) * 200, 1000)
			updatingZoom = false
			mapAnimationZoomIn.restart()
		}

		function centerOnRectangle(topLeft, bottomRight, centerRect) {
			updatingZoom = true
			stopZoomAnimations()
			if (newCenter.latitude === 0.0 && newCenter.longitude === 0.0) {
				// Do nothing
				updatingZoom = false
				return
			}
			var centerStored = QtPositioning.coordinate(center.latitude, center.longitude)
			var zoomStored = zoomLevel
			var newZoomOutFound = false
			newCenter = centerRect
			// calculate zoom out
			newZoomOut = zoomLevel
			while (zoomLevel > minimumZoomLevel) {
				var ptCenter = fromCoordinate(centerStored)
				var ptCenterRect = fromCoordinate(centerRect)
				if (pointIsVisible(ptCenter) && pointIsVisible(ptCenterRect)) {
					newZoomOut = zoomLevel
					newZoomOutFound = true
					break
				}
				zoomLevel -= 1.0
			}
			if (!newZoomOutFound)
				newZoomOut = defaultZoomOut
			// calculate zoom in
			center = newCenter
			zoomLevel = Math.floor(maximumZoomLevel)
			var diagonalRect = topLeft.distanceTo(bottomRight)
			while (zoomLevel > minimumZoomLevel) {
				var c0 = toCoordinate(Qt.point(0.0, 0.0))
				var c1 = toCoordinate(Qt.point(width, height))
				if (c0.distanceTo(c1) > diagonalRect) {
					newZoom = zoomLevel - 2.0
					break
				}
				zoomLevel -= 1.0
			}
			if (newZoom > defaultZoomIn)
				newZoom = defaultZoomIn
			zoomLevel = zoomStored
			center = centerStored
			zoomOutDuration = Math.min(Math.abs(newZoomOut - zoomStored) * 200, 1000)
			updatingZoom = false
			mapAnimationZoomIn.restart()
		}

		function deselectMapLocation() {
			stopZoomAnimations()
		}
	}

	Canvas {
		id: centreCrosshair
		anchors.centerIn: parent
		visible: mapHelper.showCentreCrosshair
		width: 80
		height: 80
		enabled: false
		onPaint: {
			var ctx = getContext("2d")
			ctx.clearRect(0, 0, width, height)
			var cx = width / 2
			var cy = height / 2
			var arm = 30
			var gap = 6
			// Dark outline pass
			ctx.strokeStyle = "rgba(0, 0, 0, 0.6)"
			ctx.lineWidth = 3
			ctx.lineCap = "round"
			ctx.beginPath()
			ctx.moveTo(cx - arm, cy); ctx.lineTo(cx - gap, cy)
			ctx.moveTo(cx + gap, cy); ctx.lineTo(cx + arm, cy)
			ctx.moveTo(cx, cy - arm); ctx.lineTo(cx, cy - gap)
			ctx.moveTo(cx, cy + gap); ctx.lineTo(cx, cy + arm)
			ctx.stroke()
			// White inner pass
			ctx.strokeStyle = "rgba(255, 255, 255, 0.85)"
			ctx.lineWidth = 1.5
			ctx.beginPath()
			ctx.moveTo(cx - arm, cy); ctx.lineTo(cx - gap, cy)
			ctx.moveTo(cx + gap, cy); ctx.lineTo(cx + arm, cy)
			ctx.moveTo(cx, cy - arm); ctx.lineTo(cx, cy - gap)
			ctx.moveTo(cx, cy + gap); ctx.lineTo(cx, cy + arm)
			ctx.stroke()
		}
	}

	Rectangle {
		id: editMessage
		radius: padding
		color: "#b08000"
		border.color: "white"
		x: (map.width - width) * 0.5; y: padding
		width: editMessageText.width + padding * 2.0
		height: editMessageText.height + padding * 2.0
		visible: false
		opacity: 0.0
		property int isVisible: -1
		property real padding: 10.0
		onOpacityChanged: visible = opacity != 0.0
		states: [
			State { when: editMessage.isVisible === 1; PropertyChanges { target: editMessage; opacity: 1.0 }},
			State { when: editMessage.isVisible === 0; PropertyChanges { target: editMessage; opacity: 0.0 }}
		]
		transitions: Transition { NumberAnimation { properties: "opacity"; easing.type: Easing.InOutQuad }}
		Text {
			id: editMessageText
			y: editMessage.padding; x: editMessage.padding
			verticalAlignment: Text.AlignVCenter
			color: "white"
			font.pointSize: 11.0
			text: qsTr("Drag the selected dive location")
		}
	}

	// AI-generated (Claude)
	// Credit for the community dive sites shown, such as "© OpenStreetMap
	// contributors", which their licence asks for wherever they appear.
	Rectangle {
		id: communityCredit
		visible: mapHelper.communityModel.attribution !== ""
		anchors.right: parent.right
		anchors.bottom: parent.bottom
		anchors.margins: 2
		width: communityCreditText.width + 8
		height: communityCreditText.height + 4
		color: "#c0ffffff"
		Text {
			id: communityCreditText
			x: 4; y: 2
			// Several sources' credits can be long: wrap them rather than run
			// off the map, anywhere if a word is too long, and no more than a
			// few lines, so a source can't cover the map with its credit.
			width: Math.min(implicitWidth, communityCredit.parent.width * 0.6)
			wrapMode: Text.Wrap
			maximumLineCount: 3
			elide: Text.ElideRight
			horizontalAlignment: Text.AlignRight
			textFormat: Text.PlainText
			text: qsTr("Community dive sites: %1").arg(mapHelper.communityModel.attribution)
			font.pointSize: 8.0
		}
	}

	Image {
		id: toggleImage
		x: 10; y: x
		width: 40
		height: 40
		source: "qrc:///map-style-" + (map.activeMapType === map.mapType.SATELLITE ? "map" : "photo") + "-icon"
		SequentialAnimation {
			id: toggleImageAnimation
			PropertyAnimation { target: toggleImage; property: "scale"; from: 1.0; to: 0.8; duration: 120 }
			PropertyAnimation { target: toggleImage; property: "scale"; from: 0.8; to: 1.0; duration: 80 }
		}
		MouseArea {
			anchors.fill: parent
			onClicked: {
				map.activeMapType = map.activeMapType === map.mapType.SATELLITE ? map.mapType.STREET : map.mapType.SATELLITE
				toggleImageAnimation.restart()
			}
		}
	}

	// Zoom buttons in a dedicated overlay Item so they are immune to map
	// layout reflows (which displace hit targets on high-DPI Android).
	Item {
		id: zoomButtonOverlay
		anchors.fill: parent

		Image {
			id: imageZoomIn
			x: 10 + (toggleImage.width - imageZoomIn.width) * 0.5
			y: toggleImage.y + toggleImage.height + 10
			width: 20
			height: 20
			source: "qrc:///zoom-in-icon"
			SequentialAnimation {
				id: imageZoomInAnimation
				PropertyAnimation { target: imageZoomIn; property: "scale"; from: 1.0; to: 0.8; duration: 120 }
				PropertyAnimation { target: imageZoomIn; property: "scale"; from: 0.8; to: 1.0; duration: 80 }
			}
			MouseArea {
				// 44x44 logical-px hit target centred on the 20x20 graphic
				anchors.centerIn: parent
				width: 44
				height: 44
				onClicked: {
					map.stopZoomAnimations()
					map.newCenter = map.center
					map.newZoom = map.zoomLevel + map.zoomStep
					if (map.newZoom > map.maximumZoomLevel)
						map.newZoom = map.maximumZoomLevel
					mapAnimationClick.restart()
					imageZoomInAnimation.restart()
				}
			}
		}

		Image {
			id: imageZoomOut
			x: imageZoomIn.x
			y: imageZoomIn.y + imageZoomIn.height + 10
			source: "qrc:///zoom-out-icon"
			width: 20
			height: 20
			SequentialAnimation {
				id: imageZoomOutAnimation
				PropertyAnimation { target: imageZoomOut; property: "scale"; from: 1.0; to: 0.8; duration: 120 }
				PropertyAnimation { target: imageZoomOut; property: "scale"; from: 0.8; to: 1.0; duration: 80 }
			}
			MouseArea {
				// 44x44 logical-px hit target centred on the 20x20 graphic
				anchors.centerIn: parent
				width: 44
				height: 44
				onClicked: {
					map.stopZoomAnimations()
					map.newCenter = map.center
					map.newZoom = map.zoomLevel - map.zoomStep
					mapAnimationClick.restart()
					imageZoomOutAnimation.restart()
				}
			}
		}
	}

	/*
	 * open coordinates in google maps while attempting to roughly preserve
	 * the zoom level. the mapping between the QML map zoom level and the
	 * Google Maps zoom level is done via exponential regression:
	 *     y = a * exp(b * x)
	 *
	 * data set:
	 *     qml (x)            gmaps (y in meters)
	 *     21                 257
	 *     15.313216749178913 3260
	 *     12.553216749178931 20436
	 *     11.11321674917894  52883
	 *     9.313216749178952  202114
	 *     7.51321674917896   737136
	 *     5.593216749178958  2495529
	 *     4.153216749178957  3895765
	 *     1.753216749178955  18999949
	 */
	function openLocationInGoogleMaps(latitude, longitude) {
		var loc = latitude + "," + longitude
		var poi = latitude + "+" + longitude
		var x = map.zoomLevel
		var a = 53864950.831693
		var b = -0.60455861606547030630
		var zoom = Math.floor(a * Math.exp(b * x))
		var url = "https://www.google.com/maps/place/" + poi + "/@" + loc + "," + zoom + "m/data=!3m1!1e3!4m2!3m1!1s0x0:0x0"
		Qt.openUrlExternally(url)
		console.log("openLocationInGoogleMaps() map.zoomLevel: " + x + ", url: " + url)
	}

	MapWidgetContextMenu {
		id: contextMenu
		y: 10; x: map.width - y - rootItem.safeAreaRight
		onActionSelected: {
			switch (action) {
			case contextMenu.actions.OPEN_LOCATION_IN_GOOGLE_MAPS:
				openLocationInGoogleMaps(map.center.latitude, map.center.longitude)
				break
			case contextMenu.actions.COPY_LOCATION_DECIMAL:
				mapHelper.copyToClipboardCoordinates(map.center, false)
				break
			case contextMenu.actions.COPY_LOCATION_SEXAGESIMAL:
				mapHelper.copyToClipboardCoordinates(map.center, true)
				break
			case contextMenu.actions.SELECT_VISIBLE_LOCATIONS:
				mapHelper.selectVisibleLocations()
				break
			}
		}
	}
}
