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
			// AI-generated (Claude)
			// WheelHandler writes zoomLevel itself and has no bounds, and the map
			// accepts values between 0 and minimumZoomLevel. A correction cannot be
			// made here, because the setter that emitted this signal goes on to apply
			// its own value afterwards, so bring it back once the handler has returned.
			if (wheel.active && zoomLevel < minimumZoomLevel)
				Qt.callLater(keepZoomInRange)
			if (!updatingZoom && !animating && isReady)
				mapHelper.calculateSmallCircleRadius(map.center)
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
				// AI-generated (Claude)
				map.zoomLevel = map.clampZoomLevel(map.zoomLevel + Math.log2(delta))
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
			// AI-generated (Claude)
			newZoom = clampZoomLevel(zoomLevel + zoomStep)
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

		// AI-generated (Claude)
		// A geographic coordinate check for values calculated from valid site
		// locations, such as a rectangle corner or centre. Unlike coordIsValid(),
		// it accepts 0, 0, which is a real point that such a calculation can produce.
		function geoCoordIsValid(coord) {
			return coord != null && isFinite(coord.latitude) && isFinite(coord.longitude) &&
			       Math.abs(coord.latitude) <= 90.0 && Math.abs(coord.longitude) <= 180.0
		}

		function stopZoomAnimations() {
			mapAnimationZoomIn.stop()
			mapAnimationClick.stop()
		}

		// AI-generated (Claude)
		// The zoomLevel setter silently ignores negative values. A search loop that
		// steps zoomLevel down and reads it back therefore never terminates once it
		// would cross zero. The zoom searches below iterate over a local level
		// instead, and treat a refused assignment as the end of the search.
		function trySetZoomLevel(level) {
			if (level < 0.0)
				return false
			zoomLevel = level
			return Math.abs(zoomLevel - level) < 1e-6
		}

		// AI-generated (Claude)
		// The zoom animations do not clamp their target: one aimed below
		// minimumZoomLevel leaves zoomLevel there, and that value then becomes the
		// starting point of every later centring. Keep the targets in range.
		function clampZoomLevel(level) {
			return Math.max(minimumZoomLevel, Math.min(maximumZoomLevel, level))
		}

		// AI-generated (Claude)
		function keepZoomInRange() {
			if (zoomLevel < minimumZoomLevel)
				zoomLevel = minimumZoomLevel
		}

		// AI-generated (Claude)
		// The zoom searches need a viewport to measure against.
		function hasViewport() {
			return width > 0 && height > 0
		}

		function centerOnCoordinate(coord) {
			updatingZoom = true
			stopZoomAnimations()
			if (!coordIsValid(coord)) {
				console.warn("MapWidget.qml: centerOnCoordinate(): !coordIsValid()")
				updatingZoom = false
				return
			}
			if (!hasViewport()) {
				// Nothing can be measured in an empty map: leave zoom and centre alone.
				updatingZoom = false
				return
			}
			var newZoomOutFound = false
			var zoomStored = zoomLevel
			var centerStored = QtPositioning.coordinate(center.latitude, center.longitude)
			newZoomOut = zoomLevel
			newCenter = coord
			// AI-generated (Claude)
			for (var level = Math.floor(zoomStored); level > minimumZoomLevel; level -= 1.0) {
				if (!trySetZoomLevel(level))
					break
				var pt = fromCoordinate(coord)
				if (pointIsVisible(pt)) {
					newZoomOut = level
					newZoomOutFound = true
					break
				}
			}
			if (!newZoomOutFound)
				newZoomOut = defaultZoomOut
			// AI-generated (Claude)
			newZoomOut = clampZoomLevel(newZoomOut)
			zoomLevel = zoomStored
			center = centerStored
			newZoom = clampZoomLevel(zoomStored)
			zoomOutDuration = Math.min(Math.abs(newZoomOut - zoomStored) * 200, 1000)
			updatingZoom = false
			mapAnimationZoomIn.restart()
		}

		function centerOnRectangle(topLeft, bottomRight, centerRect) {
			updatingZoom = true
			stopZoomAnimations()
			// AI-generated (Claude)
			// The caller only builds the rectangle from sites that have a location, so
			// 0, 0 is a legitimate centre or corner here.
			if (!geoCoordIsValid(centerRect) || !geoCoordIsValid(topLeft) || !geoCoordIsValid(bottomRight)) {
				console.warn("MapWidget.qml: centerOnRectangle(): !geoCoordIsValid()")
				updatingZoom = false
				return
			}
			if (!hasViewport()) {
				// Nothing can be measured in an empty map: leave zoom and centre alone.
				updatingZoom = false
				return
			}
			var centerStored = QtPositioning.coordinate(center.latitude, center.longitude)
			var zoomStored = zoomLevel
			var newZoomOutFound = false
			newCenter = centerRect
			// calculate zoom out
			newZoomOut = zoomLevel
			// AI-generated (Claude)
			for (var levelOut = zoomStored; levelOut > minimumZoomLevel; levelOut -= 1.0) {
				if (!trySetZoomLevel(levelOut))
					break
				var ptCenter = fromCoordinate(centerStored)
				var ptCenterRect = fromCoordinate(centerRect)
				if (pointIsVisible(ptCenter) && pointIsVisible(ptCenterRect)) {
					newZoomOut = levelOut
					newZoomOutFound = true
					break
				}
			}
			if (!newZoomOutFound)
				newZoomOut = defaultZoomOut
			// calculate zoom in
			center = newCenter
			var diagonalRect = topLeft.distanceTo(bottomRight)
			// AI-generated (Claude)
			// If no level fits the rectangle, show as much of the world as the map allows,
			// rather than keeping the target of some earlier call.
			newZoom = minimumZoomLevel
			// AI-generated (Claude)
			for (var levelIn = Math.floor(maximumZoomLevel); levelIn > minimumZoomLevel; levelIn -= 1.0) {
				if (!trySetZoomLevel(levelIn))
					break
				var c0 = toCoordinate(Qt.point(0.0, 0.0))
				var c1 = toCoordinate(Qt.point(width, height))
				if (c0.distanceTo(c1) > diagonalRect) {
					newZoom = levelIn - 2.0
					break
				}
			}
			if (newZoom > defaultZoomIn)
				newZoom = defaultZoomIn
			// AI-generated (Claude)
			newZoom = clampZoomLevel(newZoom)
			newZoomOut = clampZoomLevel(newZoomOut)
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
					// AI-generated (Claude)
					map.newZoom = map.clampZoomLevel(map.zoomLevel + map.zoomStep)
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
					// AI-generated (Claude)
					map.newZoom = map.clampZoomLevel(map.zoomLevel - map.zoomStep)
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
