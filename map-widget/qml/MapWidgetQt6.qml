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
		}

		// AI-generated (Claude)
		// Dive sites from OpenStreetMap, drawn under the user's own sites: a
		// dot if the site has a name, a ring if not. Hovering over one, or
		// clicking it, shows osmCard below.
		MapItemView {
			id: osmItemView
			model: mapHelper.osmModel
			delegate: MapQuickItem {
				id: osmSite
				property bool named: model.name !== ""
				anchorPoint.x: osmDot.width / 2
				anchorPoint.y: osmDot.height / 2
				coordinate: model.coordinate
				z: -1
				sourceItem: Rectangle {
					id: osmDot
					width: 10; height: 10; radius: 5
					color: osmSite.named ? "#1769aa" : "white"
					border.color: osmSite.named ? "white" : "#1769aa"
					border.width: osmSite.named ? 1 : 2
					MouseArea {
						anchors.fill: parent
						anchors.margins: -4
						hoverEnabled: true
						onContainsMouseChanged: {
							if (containsMouse)
								osmCard.show(model.coordinate, model.name, model.details, model.url, false)
							else
								osmCard.leave()
						}
						onClicked: osmCard.show(model.coordinate, model.name, model.details, model.url, true)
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
							x: mapItemText.x + 2; y: mapItemText.y + 2
							text: mapItemText.text
							font.pointSize: mapItemText.font.pointSize
							color: "black"
						}
						Text {
							id: mapItemText
							text: model.name
							font.pointSize: 11.0
							color: model.isSelected ? "white" : "lightgrey"
						}
					}
				}
			}
		}

		// AI-generated (Claude)
		// One card for the OpenStreetMap site under the mouse, or the one last
		// clicked: its name, what it is, and a link that opens its page. It is
		// declared after the user's own sites so it is drawn over them.
		MapQuickItem {
			id: osmCard
			property string name: ""
			property string details: ""
			property string url: ""
			property bool pinned: false
			property bool hovered: false
			property bool onLeft: false
			visible: url !== "" && (pinned || hovered || osmCardArea.containsMouse)
			// Beside the dot: to its right, or to its left near the map's right edge.
			anchorPoint.x: onLeft ? osmCardBox.width + 9 : -9
			anchorPoint.y: osmCardBox.height / 2
			z: 10

			// Show a site's card; a click pins it, a second click on the same site unpins it.
			function show(coordinate, name, details, url, pin) {
				if (url !== osmCard.url)
					osmCard.pinned = pin
				else if (pin)
					osmCard.pinned = !osmCard.pinned
				// Always refresh the content: a new extract can change a site under the same URL.
				osmCard.coordinate = coordinate
				osmCard.name = name
				osmCard.details = details
				osmCard.url = url
				osmCard.onLeft = map.fromCoordinate(coordinate, false).x + 9 + osmCardBox.width > map.width
				osmCard.hovered = true
				osmCardLeaveTimer.stop()
			}
			// The mouse left the dot: hide the card soon, unless it moved onto the card.
			function leave() {
				osmCardLeaveTimer.restart()
			}
			Timer {
				id: osmCardLeaveTimer
				interval: 300
				onTriggered: osmCard.hovered = false
			}

			sourceItem: Rectangle {
				id: osmCardBox
				width: osmCardText.width + 12
				height: osmCardText.height + 8
				radius: 3
				color: "white"
				border.color: "#1769aa"
				Column {
					id: osmCardText
					x: 6; y: 4
					Text {
						// Names come from OpenStreetMap: show any markup in them as text.
						textFormat: Text.PlainText
						text: osmCard.name !== "" ? osmCard.name : qsTr("Dive site without a name")
						font.pointSize: 9.0
						font.bold: true
					}
					Text {
						visible: osmCard.details !== ""
						textFormat: Text.PlainText
						text: osmCard.details
						font.pointSize: 9.0
					}
					Text {
						text: qsTr("Open in OpenStreetMap")
						font.pointSize: 9.0
						font.underline: true
						color: "#1769aa"
					}
				}
				MouseArea {
					id: osmCardArea
					anchors.fill: parent
					hoverEnabled: true
					cursorShape: Qt.PointingHandCursor
					onClicked: Qt.openUrlExternally(osmCard.url)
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
