// SPDX-License-Identifier: GPL-2.0
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import org.subsurfacedivelog.mobile 1.0
import org.kde.kirigami as Kirigami

Item {
	id: detailsEdit
	property int dive_id
	property alias number: txtNumber.text
	property alias dateText: txtDate.text
	property alias locationText: locationBox.editText
	property alias locationIndex: locationBox.currentIndex
	property alias gpsText: txtGps.text
	property alias airtempText: txtAirTemp.text
	property alias watertempText: txtWaterTemp.text
	property alias suitIndex: suitBox.currentIndex
	property alias suitText: suitBox.editText
	property alias buddyIndex: buddyBox.currentIndex
	property alias buddyText: buddyBox.editText
	property alias diveguideIndex: diveguideBox.currentIndex
	property alias diveguideText: diveguideBox.editText
	property alias tagText: txtTag.text
	property alias cylinderIndex0: cylinderBox0.currentIndex
	property alias cylinderIndex1: cylinderBox1.currentIndex
	property alias cylinderIndex2: cylinderBox2.currentIndex
	property alias cylinderIndex3: cylinderBox3.currentIndex
	property alias cylinderIndex4: cylinderBox4.currentIndex
	property alias notesText: txtNotes.text
	property alias durationText: txtDuration.text
	property alias depthText: txtDepth.text
	property alias weightText: txtWeight.text
	property var usedGas: []
	property var endpressure: []
	property var startpressure: []
	property alias suitModel: suitBox.model
	property alias diveguideModel: diveguideBox.model
	property alias buddyModel: buddyBox.model
	property alias cylinderModel0: cylinderBox0.model
	property alias cylinderModel1: cylinderBox1.model
	property alias cylinderModel2: cylinderBox2.model
	property alias cylinderModel3: cylinderBox3.model
	property alias cylinderModel4: cylinderBox4.model
	property alias locationModel: locationBox.model
	property int rating
	property int visibility
	property var usedCyl: []

	// AI-generated
	readonly property int maxCylinders: 5
	property int addedCylinders: 0 // number of rows added since editing started
	readonly property var gasFields: [txtGasMix0, txtGasMix1, txtGasMix2, txtGasMix3, txtGasMix4]
	readonly property var startFields: [txtStartPressure0, txtStartPressure1, txtStartPressure2, txtStartPressure3, txtStartPressure4]
	readonly property var endFields: [txtEndPressure0, txtEndPressure1, txtEndPressure2, txtEndPressure3, txtEndPressure4]

	// Editing a field assigns to its text, which would destroy a binding and
	// make the field show stale values for the next dive. Thus, set explicitly.
	onUsedGasChanged: setTexts(gasFields, usedGas)
	onStartpressureChanged: setTexts(startFields, startpressure)
	onEndpressureChanged: setTexts(endFields, endpressure)

	function setTexts(fields, values) {
		for (var i = 0; i < fields.length; i++)
			fields[i].text = values[i] !== undefined ? values[i] : ""
	}

	function addCylinder() {
		var boxes = [cylinderBox0, cylinderBox1, cylinderBox2, cylinderBox3, cylinderBox4]
		var idx = usedCyl.length
		boxes[idx].currentIndex = PrefEquipment.default_cylinder === "" ? -1 : boxes[idx].find(PrefEquipment.default_cylinder)
		gasFields[idx].text = ""
		startFields[idx].text = ""
		endFields[idx].text = ""
		addedCylinders++
		// reassign instead of modifying in place, so that the row becomes visible
		usedCyl = Array.from(usedCyl).concat([""])
	}

	function removeAddedCylinder() {
		focusReset()
		addedCylinders--
		usedCyl = Array.from(usedCyl).slice(0, -1)
	}

	// Cylinders without a pressure drop of more than 5 bar are considered unused
	// (see dive::is_cylinder_used()) and would not be shown after saving.
	function addedCylindersValid() {
		for (var i = usedCyl.length - addedCylinders; i < usedCyl.length; i++) {
			if (numericEditText(startFields[i].text) === "" || (endFields[i].text !== "" && numericEditText(endFields[i].text) === "") ||
			    manager.pressureToMbar(startFields[i].text) - manager.pressureToMbar(endFields[i].text) <= 5000)
				return false
		}
		return true
	}

	// The end pressure can be unknown. But an end pressure without a start pressure
	// would be lost, because it can't be higher than the start pressure.
	function pressurePairsValid() {
		var rows = Math.min(Math.max(usedCyl.length, 1), maxCylinders) // a dive can have more cylinders than the form
		for (var i = 0; i < rows; i++) {
			var start = startFields[i].text, end = endFields[i].text
			var changed = start !== (startpressure[i] || "") || end !== (endpressure[i] || "")
			if (changed && start === "" && end !== "")
				return false
		}
		return true
	}

	// AI-generated (Claude): iOS does not map the date and time hints to a
	// specialised keyboard. Keep Android's specialised hints while requesting
	// iOS's number-and-punctuation keyboard for fields with separators.
	function punctuationInputMethodHints(platformName, androidHints) {
		return platformName === "ios" ? Qt.ImhPreferNumbers : androidHints
	}


	// AI-generated (Claude)
	function gasEditText(gasMix) {
		if (gasMix === undefined || gasMix === null)
			return "";
		var value = gasMix.toString();
		if (/^AIR$/i.test(value))
			return "21";
		var enrichedAir = /^EAN(\d{1,3})$/i.exec(value);
		return enrichedAir ? enrichedAir[1] : value;
	}

	function gasDisplayText(text, originalDisplay, originalEdit) {
		if (text === originalEdit)
			return originalDisplay;
		if (text.indexOf("/") !== -1 || text === "")
			return text;
		if (/^AIR$/i.test(text))
			return "AIR";
		var enrichedAir = /^EAN(\d{1,3})$/i.exec(text);
		if (enrichedAir)
			return "EAN" + Number(enrichedAir[1]);
		var percent = Number(text);
		// Guard against non-numeric input; never emit an "EANNaN" string.
		if (isNaN(percent))
			return text;
		return percent === 21 ? "AIR" : "EAN" + percent;
	}

	function numericEditText(text) {
		if (!text)
			return "";
		var match = text.match(/[-+]?\d[\d.,]*/);
		return match ? match[0] : "";
	}

	function restoreUnitText(text, originalDisplay, originalEdit, fallbackUnit) {
		if (text === originalEdit)
			return originalDisplay;
		if (text === "")
			return "";
		var suffix = originalDisplay.replace(/[-+]?\d[\d.,]*/, "").trim();
		return text + (suffix !== "" ? suffix : fallbackUnit);
	}

	function durationEditText(text) {
		var values = text.match(/\d+/g);
		if (!values)
			return "0:00";
		var minutes = values.length > 1 ? Number(values[0]) * 60 + Number(values[1]) : Number(values[0]);
		var remainder = minutes % 60;
		return Math.floor(minutes / 60) + ":" + (remainder < 10 ? "0" : "") + remainder;
	}

	function durationDisplayText(text) {
		var match = /^(\d+):([0-5]\d)$/.exec(text);
		if (!match)
			return "";
		var minutes = Number(match[1]) * 60 + Number(match[2]);
		if (Backend.duration_units === Enums.ALWAYS_HOURS ||
		    (Backend.duration_units === Enums.MIXED && minutes >= 60)) {
			var remainder = minutes % 60;
			return Math.floor(minutes / 60) + ":" + (remainder < 10 ? "0" : "") + remainder + qsTr("h");
		}
		return minutes + qsTr("min");
	}

	function beginNumericEdit(field, duration) {
		field.displayText = field.text;
		field.initialEditText = duration ? durationEditText(field.text) : numericEditText(field.text);
		field.text = field.initialEditText;
	}

	function finishNumericEdit(field, fallbackUnit) {
		field.text = restoreUnitText(field.text, field.displayText, field.initialEditText, fallbackUnit);
	}

	function finishDurationEdit(field) {
		if (field.text === field.initialEditText) {
			field.text = field.displayText;
			return;
		}
		var display = durationDisplayText(field.text);
		field.text = display !== "" ? display : field.displayText;
	}

	function focusReset() {
		// set the focus explicitlt (to steal from any other field), then unset
		editArea.focus = true
		editArea.focus = false
		Qt.inputMethod.hide()
	}

	function clearDetailsEdit() {
		detailsEdit.dive_id = 0
		detailsEdit.number = 0
		detailsEdit.dateText = ""
		detailsEdit.locationText = ""
		detailsEdit.durationText = ""
		detailsEdit.depthText = ""
		detailsEdit.airtempText = ""
		detailsEdit.watertempText = ""
		detailsEdit.diveguideText = ""
		detailsEdit.buddyText = ""
		suitBox.currentIndex = -1
		buddyBox.currentIndex = -1
		diveguideBox.currentIndex = -1
		cylinderBox0.currentIndex = -1
		cylinderBox1.currentIndex = -1
		cylinderBox2.currentIndex = -1
		cylinderBox3.currentIndex = -1
		cylinderBox4.currentIndex = -1
		addedCylinders = 0
		detailsEdit.notesText = ""
		detailsEdit.rating = 0
		detailsEdit.visibility = 0
	}

	function saveData() {
		focusReset()
		if (!addedCylindersValid()) {
			showPassiveNotification(qsTr("Please enter the start pressure of the added cylinder. The difference to the end pressure must be more than 5 bar (72 psi)."), 5000)
			return
		}
		if (!pressurePairsValid()) {
			showPassiveNotification(qsTr("Please also enter the start pressure of the cylinder."), 5000)
			return
		}
		var state =  diveDetailsPage.state
		diveDetailsPage.state = "view" // run the transition
		// join cylinder info from separate string into a list.
		// Cylinder 0 is always collected unconditionally: the first-cylinder row
		// is always visible in the edit form, so there is always data to save,
		// even for dives that previously had no used cylinders.
		usedCyl[0] = cylinderBox0.currentText
		usedGas[0] = txtGasMix0.text
		startpressure[0] = txtStartPressure0.text
		endpressure[0] = txtEndPressure0.text
		if (usedCyl[1] !== undefined) {
			usedCyl[1] = cylinderBox1.currentText
			usedGas[1] = txtGasMix1.text
			startpressure[1] = txtStartPressure1.text
			endpressure[1] = txtEndPressure1.text
		}
		if (usedCyl[2] !== undefined) {
			usedCyl[2] = cylinderBox2.currentText
			usedGas[2] = txtGasMix2.text
			startpressure[2] = txtStartPressure2.text
			endpressure[2] = txtEndPressure2.text
		}
		if (usedCyl[3] !== undefined) {
			usedCyl[3] = cylinderBox3.currentText
			usedGas[3] = txtGasMix3.text
			startpressure[3] = txtStartPressure3.text
			endpressure[3] = txtEndPressure3.text
		}
		if (usedCyl[4] !== undefined) {
			usedCyl[4] = cylinderBox4.currentText
			usedGas[4] = txtGasMix4.text
			startpressure[4] = txtStartPressure4.text
			endpressure[4] = txtEndPressure4.text
		}

		// apply the changes to the dive_table
		manager.commitChanges(dive_id, detailsEdit.number, detailsEdit.dateText, locationBox.editText, detailsEdit.gpsText, detailsEdit.durationText,
				      detailsEdit.depthText, detailsEdit.airtempText, detailsEdit.watertempText,
				      suitBox.editText, buddyBox.editText, diveguideBox.editText, detailsEdit.tagText,
				      detailsEdit.weightText, detailsEdit.notesText, startpressure,
				      endpressure, usedGas, usedCyl,
				      detailsEdit.rating,
				      detailsEdit.visibility, state)
		Qt.inputMethod.hide()
		// now make sure we directly show the saved dive (this may be a new dive, or it may have moved)
		clearDetailsEdit()
	}

	// Kirigami.Units.gridUnit may not reflect the actual font size (e.g., XL fonts),
	// so use FontMetrics to get the real effective grid unit for layout decisions
	FontMetrics { id: localFontMetrics }
	property real effectiveGridUnit: localFontMetrics.height
	// adapt layout when, given the font, the editArea is too narrow for our default layout
	property bool narrow: editArea.width < effectiveGridUnit * 28
	height: editArea.height + effectiveGridUnit * 3
	width: diveDetailsPage.width - detailsEditFlickable.leftMargin - detailsEditFlickable.rightMargin
	Item {
		// there is a maximum width above which this becomes less pleasant to use. 42 gridUnits
		// allows for two of the large drop downs or four of the text fields or all of a cylinder
		// to be in one row. More just doesn't look good
		width: Math.min(parent.width - Kirigami.Units.smallSpacing, effectiveGridUnit * 42)
		// weird way to create a little space from the left edge - but I can't do a margin here
		x: Kirigami.Units.smallSpacing
		Flow {
			id: editArea
			// with larger fonts we need more space, or things look too crowded
			spacing: subsurfaceTheme.currentScale > 1.0 ? 1.5 * Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing
			width: parent.width
			flow: GridLayout.LeftToRight
			RowLayout {
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Date/Time:")
				}
				// AI-generated (Claude): Edit with keypad separators and validate before restoring display format.
				SsrfTextField {
					id: txtDate;
					property string displayText: ""
					property string initialEditText: ""
					Layout.preferredWidth: effectiveGridUnit * 10
					inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhDate | Qt.ImhTime)
					flickable: detailsEditFlickable
					onActiveFocusChanged: {
						if (activeFocus) {
							displayText = text;
							var editText = PrefLanguage.dateTimeEditText(text);
							initialEditText = editText !== "" ? editText : text;
							text = initialEditText;
						} else if (text === initialEditText) {
							text = displayText;
						} else {
							var display = PrefLanguage.dateTimeDisplayText(text);
							text = display !== "" ? display : displayText;
						}
					}
				}
				TemplateButton {
					text: qsTr("A/P")
					visible: txtDate.activeFocus && /AP|ap/.test(PrefLanguage.time_format)
					fontSize: subsurfaceTheme.smallPointSize
					padding: 0
					Layout.alignment: Qt.AlignVCenter
					focusPolicy: Qt.NoFocus
					onClicked: txtDate.text = PrefLanguage.toggleMeridiem(txtDate.text, true)
				}
			}
			RowLayout {
				TemplateLabelSmall {
					horizontalAlignment: Text.AlignRight
					Layout.preferredWidth: effectiveGridUnit * 4
					text: qsTr("Dive number:")
				}
				SsrfTextField {
					id: txtNumber;
					sampleText: "0000"
					Layout.preferredWidth: effectiveGridUnit * 3
					inputMethodHints: Qt.ImhDigitsOnly
					flickable: detailsEditFlickable
				}
				Item {
					// if date and dive number are on the same line, don't have the Depth behind them
					// to ensure that we add an element that fills enough of the line that the flow
					// will not pull the next element up
					visible: editArea.width > effectiveGridUnit * 27
					Layout.preferredWidth: editArea.width - effectiveGridUnit * 26
				}
			}
			RowLayout {
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Depth:")
				}
				SsrfTextField {
					property string displayText: ""
					property string initialEditText: ""
					Layout.preferredWidth: effectiveGridUnit * 3
					sampleText: "200.0ft"
					id: txtDepth
					inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhFormattedNumbersOnly)
					validator: RegularExpressionValidator { regularExpression: /[^-]*/ }
					flickable: detailsEditFlickable
					onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
						Backend.length === Enums.METERS ? qsTr("m") : qsTr("ft"))
				}
			}
			RowLayout {
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Duration:")
				}
				// AI-generated (Claude): Duration editing always uses the time keypad's h:mm form.
				SsrfTextField {
					property string displayText: ""
					property string initialEditText: ""
					Layout.preferredWidth: effectiveGridUnit * 3
					sampleText: "0:00min"
					id: txtDuration
					inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhTime)
					validator: RegularExpressionValidator { regularExpression: /[^-]*/ }
					flickable: detailsEditFlickable
					onActiveFocusChanged: activeFocus ? beginNumericEdit(this, true) : finishDurationEdit(this)
				}

			}
			RowLayout {
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Air Temp:")
				}
				SsrfTextField {
					id: txtAirTemp
					property string displayText: ""
					property string initialEditText: ""
					sampleText: "-10.0\u00B0F"
					Layout.preferredWidth: effectiveGridUnit * 3
					inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhFormattedNumbersOnly)
					flickable: detailsEditFlickable
					onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
						Backend.temperature === Enums.CELSIUS ? "°" + qsTr("C") : "°" + qsTr("F"))
				}

			}
			RowLayout {
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Water Temp:")
				}
				SsrfTextField {
					property string displayText: ""
					property string initialEditText: ""
					Layout.preferredWidth: effectiveGridUnit * 3
					sampleText: "-10.0\u00B0F"
					id: txtWaterTemp
					inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhFormattedNumbersOnly)
					flickable: detailsEditFlickable
					onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
						Backend.temperature === Enums.CELSIUS ? "°" + qsTr("C") : "°" + qsTr("F"))
				}
			}
			RowLayout {
				width: Math.min(editArea.width, effectiveGridUnit * 20)
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Location:")
				}
				TemplateEditComboBox {
					// this one needs more space
					id: locationBox
					flickable: detailsEditFlickable
					model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
						       manager.locationList : null
					onAccepted: {
						focus = false
						gpsText = manager.getGpsFromSiteName(editText)
					}
					onActivated: {
						focus = false
						gpsText = manager.getGpsFromSiteName(editText)
					}
				}
			}
			RowLayout {
				spacing: Kirigami.Units.smallSpacing
				Layout.preferredWidth: Math.min(editArea.width, effectiveGridUnit * 20)
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Coordinates:")
				}
				SsrfTextField {
					Layout.preferredWidth: effectiveGridUnit * 16
					id: txtGps
					flickable: detailsEditFlickable
				}
			}
			RowLayout {
				width: Math.min(editArea.width, effectiveGridUnit * 20)
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Suit:")
				}
				TemplateEditComboBox  {
					id: suitBox
					flickable: detailsEditFlickable
					model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
						       manager.suitList : null
				}
			}
			RowLayout {
				width: Math.min(editArea.width, effectiveGridUnit * 20)
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Buddy:")
				}
				TemplateEditComboBox {
					id: buddyBox
					flickable: detailsEditFlickable
					model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
						       manager.buddyList : null
				}
			}
			RowLayout {
				width: Math.min(editArea.width, effectiveGridUnit * 20)
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Dive guide:")
				}
				TemplateEditComboBox {
					id: diveguideBox
					flickable: detailsEditFlickable
					model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
						       manager.diveguideList : null
				}
			}
			RowLayout {
				width: Math.min(editArea.width, effectiveGridUnit * 20)
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Tags:")
				}
				SsrfTextField {
					Layout.preferredWidth: effectiveGridUnit * 16
					id: txtTag
					flickable: detailsEditFlickable
				}
			}

			RowLayout {
				width: Math.min(editArea.width, effectiveGridUnit * 16)
				TemplateLabelSmall {
					Layout.preferredWidth: effectiveGridUnit * 4
					horizontalAlignment: Text.AlignRight
					text: qsTr("Weight:")
				}
				SsrfTextField {
					id: txtWeight
					property string displayText: ""
					property string initialEditText: ""
					Layout.preferredWidth: effectiveGridUnit * 12
					readOnly: text === "cannot edit multiple weight systems"
					inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhFormattedNumbersOnly)
					flickable: detailsEditFlickable
					// AI-generated (Claude): A read-only field must not enter numeric-edit mode, which would overwrite the sentinel message.
					onActiveFocusChanged: {
						if (readOnly)
							return;
						if (activeFocus)
							beginNumericEdit(this, false);
						else
							finishNumericEdit(this, Backend.weight === Enums.KG ? qsTr("kg") : qsTr("lbs"));
					}
				}
			}

			// all cylinder info should be able to become dynamic instead of this blob of code.
			// first cylinder
			Flow {
				width: parent.width
				RowLayout {
					width: effectiveGridUnit * 12
					id: cb1
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Cylinder1:")
					}
					TemplateComboBox {
						id: cylinderBox0
						flickable: detailsEditFlickable
						flat: true
						model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
							       diveDetailsListView.currentItem.modelData.cylinderList : null
						inputMethodHints: Qt.ImhNoPredictiveText
					}
				}
				RowLayout {
					height: cb1.height
					width: effectiveGridUnit * 8
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Gas mix:")
					}
					SsrfTextField {
						id: txtGasMix0
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "18/45"
						Layout.fillWidth: true
						inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhDate)
						validator: RegularExpressionValidator { regularExpression: /(EAN100|EAN\d\d|AIR|100|\d{1,2}|\d{1,2}\/\d{1,2})/i }
						flickable: detailsEditFlickable
						onActiveFocusChanged: {
							if (activeFocus) {
								displayText = text;
								initialEditText = gasEditText(text);
								text = initialEditText;
							} else {
								text = gasDisplayText(text, displayText, initialEditText);
							}
						}
					}
				}
				RowLayout {
					height: cb1.height
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("Start P:") : qsTr("Start Pressure:")
					}
					SsrfTextField {
						id: txtStartPressure0
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}
				}
				RowLayout {
					height: cb1.height
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("End P:") : qsTr("End Pressure:")
					}
					SsrfTextField {
						id: txtEndPressure0
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}
				}
			}
			//second cylinder
			Flow {
				width: parent.width
				visible: usedCyl[1] !== undefined ? true : false
				RowLayout {
					id: cb2
					width: effectiveGridUnit * 12
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Cylinder2:")
					}
					TemplateComboBox {
						id: cylinderBox1
						flickable: detailsEditFlickable
						flat: true
						model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
							       diveDetailsListView.currentItem.modelData.cylinderList : null
						inputMethodHints: Qt.ImhNoPredictiveText
					}
				}
				RowLayout {
					width: effectiveGridUnit * 8
					height: cb2.height
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Gas mix:")
					}
					SsrfTextField {
						id: txtGasMix1
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "18/45"
						Layout.fillWidth: true
						inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhDate)
						validator: RegularExpressionValidator { regularExpression: /(EAN100|EAN\d\d|AIR|100|\d{1,2}|\d{1,2}\/\d{1,2})/i }
						flickable: detailsEditFlickable
						onActiveFocusChanged: {
							if (activeFocus) {
								displayText = text;
								initialEditText = gasEditText(text);
								text = initialEditText;
							} else {
								text = gasDisplayText(text, displayText, initialEditText);
							}
						}
					}
				}
				RowLayout {
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					height: cb2.height
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("Start P:") : qsTr("Start Pressure:")
					}
					SsrfTextField {
						id: txtStartPressure1
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}
				}
				RowLayout {
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					height: cb2.height
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("End P:") : qsTr("End Pressure:")
					}
					SsrfTextField {
						id: txtEndPressure1
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}
				}
			}
			// third cylinder
			Flow {
				width: parent.width
				visible: usedCyl[2] !== undefined ? true : false
				RowLayout {
					id: cb3
					width: effectiveGridUnit * 12
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Cylinder3:")
					}
					TemplateComboBox {
						id: cylinderBox2
						flickable: detailsEditFlickable
						currentIndex: find(usedCyl[2])
						flat: true
						model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
							       diveDetailsListView.currentItem.modelData.cylinderList : null
						inputMethodHints: Qt.ImhNoPredictiveText
					}
				}
				RowLayout {
					width: effectiveGridUnit * 8
					height: cb3.height
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Gas mix:")
					}
					SsrfTextField {
						id: txtGasMix2
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "18/45"
						Layout.fillWidth: true
						inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhDate)
						validator: RegularExpressionValidator { regularExpression: /(EAN100|EAN\d\d|AIR|100|\d{1,2}|\d{1,2}\/\d{1,2})/i }
						flickable: detailsEditFlickable
						onActiveFocusChanged: {
							if (activeFocus) {
								displayText = text;
								initialEditText = gasEditText(text);
								text = initialEditText;
							} else {
								text = gasDisplayText(text, displayText, initialEditText);
							}
						}
					}
				}
				RowLayout {
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					height: cb3.height
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("Start P:") : qsTr("Start Pressure:")
					}
					SsrfTextField {
						id: txtStartPressure2
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}
				}
				RowLayout {
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					height: cb3.height
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("End P:") : qsTr("End Pressure:")
					}
					SsrfTextField {
						id: txtEndPressure2
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}
				}
			}
			// fourth cylinder
			Flow {
				width: parent.width
				visible: usedCyl[3] !== undefined ? true : false
				RowLayout {
					id: cb4
					width: effectiveGridUnit * 12
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Cylinder4:")
					}
					TemplateComboBox {
						id: cylinderBox3
						flickable: detailsEditFlickable
						currentIndex: find(usedCyl[3])
						flat: true
						model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
							       diveDetailsListView.currentItem.modelData.cylinderList : null
						inputMethodHints: Qt.ImhNoPredictiveText
					}

				}
				RowLayout {
					width: effectiveGridUnit * 8
					height: cb4.height
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Gas mix:")
					}
					SsrfTextField {
						id: txtGasMix3
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "18/45"
						Layout.fillWidth: true
						inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhDate)
						validator: RegularExpressionValidator { regularExpression: /(EAN100|EAN\d\d|AIR|100|\d{1,2}|\d{1,2}\/\d{1,2})/i }
						flickable: detailsEditFlickable
						onActiveFocusChanged: {
							if (activeFocus) {
								displayText = text;
								initialEditText = gasEditText(text);
								text = initialEditText;
							} else {
								text = gasDisplayText(text, displayText, initialEditText);
							}
						}
					}

				}
				RowLayout {
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					height: cb4.height
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("Start P:") : qsTr("Start Pressure:")
					}
					SsrfTextField {
						id: txtStartPressure3
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}

				}
				RowLayout {
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					height: cb4.height
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("End P:") : qsTr("End Pressure:")
					}
					SsrfTextField {
						id: txtEndPressure3
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}
				}
			}
			// fifth cylinder
			Flow {
				width: parent.width
				visible: usedCyl[4] !== undefined ? true : false
				RowLayout {
					id: cb5
					width: effectiveGridUnit * 12
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Cylinder5:")
					}
					TemplateComboBox {
						id: cylinderBox4
						flickable: detailsEditFlickable
						currentIndex: find(usedCyl[4])
						flat: true
						model: diveDetailsListView.currentItem && diveDetailsListView.currentItem.modelData !== null ?
							       diveDetailsListView.currentItem.modelData.cylinderList : null
						inputMethodHints: Qt.ImhNoPredictiveText
						Layout.fillWidth: true
					}

				}
				RowLayout {
					width: effectiveGridUnit * 8
					height: cb5.height
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Gas mix:")
					}
					SsrfTextField {
						id: txtGasMix4
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "18/45"
						Layout.fillWidth: true
						inputMethodHints: punctuationInputMethodHints(Qt.platform.os, Qt.ImhDate)
						validator: RegularExpressionValidator { regularExpression: /(EAN100|EAN\d\d|AIR|100|\d{1,2}|\d{1,2}\/\d{1,2})/i }
						flickable: detailsEditFlickable
						onActiveFocusChanged: {
							if (activeFocus) {
								displayText = text;
								initialEditText = gasEditText(text);
								text = initialEditText;
							} else {
								text = gasDisplayText(text, displayText, initialEditText);
							}
						}
					}

				}
				RowLayout {
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					height: cb5.height
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("Start P:") : qsTr("Start Pressure:")
					}
					SsrfTextField {
						id: txtStartPressure4
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}

				}
				RowLayout {
					width: narrow ? Math.floor(editArea.width / 2) : effectiveGridUnit * 10
					height: cb5.height
					TemplateLabelSmall {
						Layout.preferredWidth: narrow ? effectiveGridUnit * 4 : effectiveGridUnit * 6
						horizontalAlignment: Text.AlignRight
						text: narrow ? qsTr("End P:") : qsTr("End Pressure:")
					}
					SsrfTextField {
						id: txtEndPressure4
						property string displayText: ""
						property string initialEditText: ""
						sampleText: "3000psi"
						Layout.fillWidth: true
						inputMethodHints: Qt.ImhDigitsOnly
						flickable: detailsEditFlickable
						onActiveFocusChanged: activeFocus ? beginNumericEdit(this, false) : finishNumericEdit(this,
							Backend.pressure === Enums.BAR ? qsTr("bar") : qsTr("psi"))
					}
				}
			}
			// AI-generated
			RowLayout {
				spacing: effectiveGridUnit
				TemplateButton {
					text: qsTr("Add cylinder")
					visible: usedCyl.length < maxCylinders
					onClicked: addCylinder()
				}
				TemplateButton {
					text: qsTr("Remove cylinder")
					visible: addedCylinders > 0
					onClicked: removeAddedCylinder()
				}
			}
			// rating / visibility
			RowLayout {
				width: parent.width

				RowLayout {
					width: effectiveGridUnit * 10
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Rating:")
					}
					TemplateSpinBox {
						id: ratingPicker
						Layout.preferredWidth: effectiveGridUnit * 6
						from: 0
						to: 5
						value: rating
						onValueChanged: rating = value
					}

				}
				RowLayout {
					width: effectiveGridUnit * 10
					TemplateLabelSmall {
						Layout.preferredWidth: effectiveGridUnit * 4
						horizontalAlignment: Text.AlignRight
						text: qsTr("Visibility:")
					}
					TemplateSpinBox {
						id: visibilityPicker
						Layout.preferredWidth: effectiveGridUnit * 6
						from: 0
						to: 5
						value: visibility
						onValueChanged: visibility = value
					}
					Item { Layout.fillWidth: true }
				}
			}
			ColumnLayout {
				width: parent.width
				TemplateLabelSmall {
					Layout.preferredWidth: parent.width
					text: qsTr("Notes:")
				}
				Controls.TextArea {
					Layout.preferredWidth: parent.width
					width: parent.width
					id: txtNotes
					textFormat: TextEdit.RichText
					focus: true
					color: subsurfaceTheme.textColor
					Layout.fillWidth: true
					Layout.fillHeight: true
					Layout.minimumHeight: effectiveGridUnit * 6
					selectByMouse: true
					wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
					property bool firstTime: true
					onPressed: waitForKeyboard.start()
					onCursorRectangleChanged: {
						ensureVisible()
					}
					// ensure that the y coordinate is inside the visible part of the detailsEditFlickable (our flickable)
					function ensureVisible() {
						// make sure there's enough space for the TextArea above the keyboard and action button
						// and that it's not too far up, either
						var flickable = detailsEditFlickable
						var positionInFlickable = txtNotes.mapToItem(flickable.contentItem, 0, 0)
						var taY = positionInFlickable.y + cursorRectangle.y
						// On Android 16+ the window no longer shrinks when the keyboard appears
						// (edge-to-edge opt-in killed adjustResize), so use the keyboard height
						// directly to determine how much of the flickable is actually visible.
						var keyboardH = Qt.inputMethod.visible ? Qt.inputMethod.keyboardRectangle.height : 0
						var visibleHeight = flickable.height - keyboardH
						if (manager.verboseEnabled)
							manager.appendTextToLog("position check: lower edge of view is " +
										    (0 + flickable.contentY + visibleHeight) +
										    " and text area is at " + taY)
						if (taY > flickable.contentY + visibleHeight - 4 * effectiveGridUnit)
							flickable.contentY = Math.max(0, 4 * effectiveGridUnit + taY - visibleHeight)
						while (taY < flickable.contentY)
							flickable.contentY -= 2 * effectiveGridUnit
					}
					// give the OS enough time to actually resize the flickable
					Timer {
						id: waitForKeyboard
						interval: 300 // 300ms seems like FOREVER
						onTriggered: {
							if (!Qt.inputMethod.visible) {
								if (txtNotes.firstTime) {
									txtNotes.firstTime = false
									restart()
								}
								return
							}
							// make sure at least half the Notes field is visible
							txtNotes.ensureVisible()
						}
					}
				}
			}
		}
		Item {
			anchors.top: editArea.bottom
			height: effectiveGridUnit * 3
			width: height // just to make sure the spacer doesn't produce scrollbars, but also isn't null
		}
	}
}
