// SPDX-License-Identifier: GPL-2.0
import QtQuick
import QtQuick.Controls
import org.kde.kirigami as Kirigami

Button {
	id: root
	property double fontSize: subsurfaceTheme.regularPointSize
	// AI-generated: don't reserve more space than the background uses
	leftPadding: buttonText.height / 2
	rightPadding: buttonText.height / 2
	background: Rectangle {
		id: buttonBackground
		color: root.enabled? (root.pressed ? subsurfaceTheme.darkerPrimaryColor : subsurfaceTheme.primaryColor) : "gray"
		antialiasing: true
		radius: Kirigami.Units.smallSpacing * 2
		height: buttonText.height * 2
		width: buttonText.width + buttonText.height
	}
	contentItem: Text {
		id: buttonText
		text: root.text
		font.pointSize: root.fontSize
		anchors.centerIn: buttonBackground
		color: root.pressed ? subsurfaceTheme.darkerPrimaryTextColor :subsurfaceTheme.primaryTextColor
	}
}
