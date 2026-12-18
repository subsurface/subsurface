// SPDX-License-Identifier: GPL-2.0
#include "qthelper.h"
#include "dive.h"
#include "divelist.h"
#include "divelog.h"
#include "core/settings/qPrefLanguage.h"
#include "core/settings/qPrefUpdateManager.h"
#include "core/subsurface-qt/divelistnotifier.h"
#include "subsurface-string.h"
#include "gettextfromc.h"
#include "statistics.h"
#include "version.h"
#include "errorhelper.h"
#include "planner.h"
#include "range.h"
#include "subsurface-time.h"
#include "gettextfromc.h"
#include "metadata.h"
#include "exif.h"
#include "file.h"
#include "picture.h"
#include "sample.h"
#include "selection.h"
#include "string-format.h"
#include "tag.h"
#include "imagedownloader.h"
#include "xmlparams.h"
#include <QFile>
#include <cmath>
#include <QRegularExpression>
#include <QDir>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QDateTime>
#include <QImageReader>
#include <QtConcurrent>
#include <QFont>
#include <QApplication>
#include <QTextDocument>
#include <cstdarg>
#include <cstdint>
#ifdef Q_OS_UNIX
#include <sys/utsname.h>
#endif

#include <libxslt/documents.h>

std::string existing_filename;
static QLocale loc;

static inline QString degreeSigns()
{
	return QStringLiteral("dD\u00b0");
}

/**
* Try to parse in a generic manner a coordinate.
*/
static bool parseCoord(const QString &txt, int &pos, const QString &positives,
		       const QString &negatives, const QString &others,
		       double &value)
{
	static const QString separators = QString(",;");
	bool numberDefined = false, degreesDefined = false,
		minutesDefined = false, secondsDefined = false;
	double number = 0.0;
	int posBeforeNumber = pos;
	int sign = 0;
	value = 0.0;
	while (pos < txt.size()) {
		if (txt[pos].isDigit()) {
			if (numberDefined)
				return false;
			QRegularExpression numberRe("\\A(\\d+(?:[\\.,]\\d+)?).*");
			QRegularExpressionMatch match = numberRe.match(txt.mid(pos));
			if (!match.hasMatch())
				return false;
			number = match.captured(1).toDouble();
			numberDefined = true;
			posBeforeNumber = pos;
			pos += match.captured(1).size() - 1;
		} else if (positives.indexOf(txt[pos]) >= 0) {
			if (sign != 0)
				return false;
			sign = 1;
			if (degreesDefined || numberDefined) {
				//sign after the degrees =>
				//at the end of the coordinate
				++pos;
				break;
			}
		} else if (negatives.indexOf(txt[pos]) >= 0) {
			if (sign != 0) {
				if (others.indexOf(txt[pos]) >= 0)
					//special case for the '-' sign => next coordinate
					break;
				return false;
			}
			sign = -1;
			if (degreesDefined || numberDefined) {
				//sign after the degrees =>
				//at the end of the coordinate
				++pos;
				break;
			}
		} else if (others.indexOf(txt[pos]) >= 0) {
			//we are at the next coordinate.
			break;
		} else if (degreeSigns().indexOf(txt[pos]) >= 0 ||
			   (txt[pos].isSpace() && !degreesDefined && numberDefined)) {
			if (!numberDefined)
				return false;
			if (degreesDefined) {
				//next coordinate => need to put back the number
				pos = posBeforeNumber;
				numberDefined = false;
				break;
			}
			value += number;
			numberDefined = false;
			degreesDefined = true;
		} else if (txt[pos] == '\'' || (txt[pos].isSpace() && !minutesDefined && numberDefined)) {
			if (!numberDefined || minutesDefined)
				return false;
			value += number / 60.0;
			numberDefined = false;
			minutesDefined = true;
		} else if (txt[pos] == '"' || (txt[pos].isSpace() && !secondsDefined && numberDefined)) {
			if (!numberDefined || secondsDefined)
				return false;
			value += number / 3600.0;
			numberDefined = false;
			secondsDefined = true;
		} else if ((numberDefined || minutesDefined || secondsDefined) &&
			   separators.indexOf(txt[pos]) >= 0) {
			// separator; this coordinate is finished
			break;
		} else {
			return false;
		}
		++pos;
	}
	if (!degreesDefined && numberDefined)
		value = number; //just a single number => degrees
	else if (!minutesDefined && numberDefined)
		value += number / 60.0;
	else if (!secondsDefined && numberDefined)
		value += number / 3600.0;
	else if (numberDefined)
		return false;

	// We parsed a valid coordinate; eat any subsequent separators and/or
	// whitespace
	while (pos < txt.size() && (txt[pos].isSpace() || separators.indexOf(txt[pos]) >= 0))
		pos++;

	if (sign == -1) value *= -1.0;
	return true;
}

/**
* Parse two plain decimal numbers, each with an optional sign, separated by
* whitespace or by a comma or semicolon with optional whitespace, e.g.
* "46.47 6.78", "12.13, -68.28" or "+151.27;-33.98". parseCoord() cannot be
* used for these: it reads a number after whitespace as minutes, and a comma
* between digits as a decimal comma.
*/
static bool parseSpecialCoords(const QString &txt, double &latitude, double &longitude) {
	static const QRegularExpression xmlFormat("\\A([+-]?\\d+(?:\\.\\d+)?)(?:\\s*[,;]\\s*|\\s+)([+-]?\\d+(?:\\.\\d+)?)\\z");
	QRegularExpressionMatch match = xmlFormat.match(txt);
	if (match.hasMatch()) {
		latitude = match.captured(1).toDouble();
		longitude = match.captured(2).toDouble();
		return true;
	}
	return false;
}

// Parse GPS text in any of the supported formats into a latitude and a
// longitude, without checking that they describe a real location. Empty
// text gives 0, 0. Returns false if the text cannot be read.
bool parseGpsTextUnchecked(const QString &gps_text, double *latitude, double *longitude)
{
	static const QString POS_LAT = QString("+N") + gettextFromC::tr("N");
	static const QString NEG_LAT = QString("-S") + gettextFromC::tr("S");
	static const QString POS_LON = QString("+E") + gettextFromC::tr("E");
	static const QString NEG_LON = QString("-W") + gettextFromC::tr("W");

	// Remove the useless spaces (but keep the ones separating numbers)
	// and normalize different ways of writing separators.
	static const QRegularExpression spaceCleaner("\\s*([" + POS_LAT + NEG_LAT + POS_LON +
		NEG_LON + degreeSigns() + "'\"\\s])\\s*");
	const QString normalized = gps_text.trimmed().toUpper().
		replace(spaceCleaner, "\\1").
		replace(QStringLiteral("′"), "'").
		replace(QStringLiteral("’"), "'").
		replace(QStringLiteral("''"), "\"").
		replace(QStringLiteral("″"), "\"");

	if (normalized.isEmpty()) {
		*latitude = 0.0;
		*longitude = 0.0;
		return true;
	}
	// Use the text before normalization, which removes the whitespace in
	// front of a "+" sign.
	if (parseSpecialCoords(gps_text.trimmed(), *latitude, *longitude))
		return true;
	int pos = 0;
	return parseCoord(normalized, pos, POS_LAT, NEG_LAT, POS_LON + NEG_LON, *latitude) &&
		parseCoord(normalized, pos, POS_LON, NEG_LON, "", *longitude) &&
		pos == normalized.size();
}

// AI-generated (Claude)
// True if the latitude is within -90..90 and the longitude within -180..180.
bool gpsCoordinatesInRange(double latitude, double longitude)
{
	return std::fabs(latitude) <= 90.0 && std::fabs(longitude) <= 180.0;
}

// Parse GPS text into a real location: as parseGpsTextUnchecked(), but swap
// two plain decimal numbers that are clearly latitude and longitude the wrong
// way round, and reject any other coordinates that cannot exist.
bool parseGpsText(const QString &gps_text, double *latitude, double *longitude)
{
	if (!parseGpsTextUnchecked(gps_text, latitude, longitude))
		return false;
	if (gpsCoordinatesInRange(*latitude, *longitude))
		return true;

	// Two plain decimal numbers whose first cannot be a latitude but
	// whose second can, e.g. "151.27, -33.98": latitude and longitude
	// were entered the wrong way round, and swapping them is the only
	// reading that gives a real location. Only do this for plain numbers,
	// as with N/S/E/W or degree notation the user said which is which.
	double first, second;
	if (parseSpecialCoords(gps_text.trimmed(), first, second) &&
	    std::fabs(first) > 90.0 && gpsCoordinatesInRange(second, first)) {
		*latitude = second;
		*longitude = first;
		return true;
	}

	// Reject any other coordinates that cannot exist. Such a location
	// would otherwise be stored and confuse the map, which cannot place it.
	return false;
}

static xmlDocPtr get_stylesheet_doc(const xmlChar *uri, xmlDictPtr, int, void *, xsltLoadType)
{
	std::string filename = std::string(":/xslt/") + (const char *)uri;
	QFile f(filename.c_str());
	if (!f.open(QIODevice::ReadOnly)) {
		if (verbose > 0) {
			report_info("cannot open stylesheet %s %s", filename.c_str(), qPrintable(f.errorString()));
			return NULL;
		}
	}
	/* Load and parse the data */
	QByteArray source = f.readAll();

	xmlDocPtr doc = xmlParseMemory(source, source.size());
	return doc;
}

xsltStylesheetPtr get_stylesheet(const char *name)
{
	// this needs to be done only once, but doesn't hurt to run every time
	xsltSetLoaderFunc(get_stylesheet_doc);

	// get main document:
	xmlDocPtr doc = get_stylesheet_doc((const xmlChar *)name, NULL, 0, NULL, XSLT_LOAD_START);
	if (!doc)
		return NULL;

	//	xsltSetGenericErrorFunc(stderr, NULL);
	xsltStylesheetPtr xslt = xsltParseStylesheetDoc(doc);
	if (!xslt) {
		xmlFreeDoc(doc);
		return NULL;
	}

	return xslt;
}

std::string move_away(const std::string &old_path)
{
	if (verbose > 1)
		report_info("move away %s", old_path.c_str());
	QDir oldDir(old_path.c_str());
	QDir newDir;
	std::string newPath;
	int i = 0;
	do {
		newPath = old_path + "." + std::to_string(++i);
		newDir.setPath(newPath.c_str());
	} while(newDir.exists());
	if (verbose > 1)
		report_info("renaming toi %s", newPath.c_str());
	if (!oldDir.rename(old_path.c_str(), newPath.c_str())) {
		if (verbose)
			report_info("rename of %s to %s failed", old_path.c_str(), newPath.c_str());
		// this next one we only try on Windows... if we are on a different platform
		// we simply give up and return an empty string
#ifdef WIN32
		if (subsurface_dir_rename(old_path.c_str(), newPath.c_str()) == 0)
#endif
			return std::string();
	}
	return newPath;
}

std::string get_file_name(const std::string &fileName)
{
	QFileInfo fileInfo(fileName.c_str());
	return fileInfo.fileName().toStdString();
}

static bool lessThan(const QPair<QString, int> &a, const QPair<QString, int> &b)
{
	return a.second < b.second;
}

QVector<QPair<QString, int>> selectedDivesGasUsed()
{
	QMap<QString, int> gasUsed;
	for (dive *d: getDiveSelection()) {
		std::vector<volume_t> diveGases = get_gas_used(d);
		for (size_t j = 0; j < d->cylinders.size(); j++) {
			if (diveGases[j].mliter) {
				QString gasName = QString::fromStdString(d->get_cylinder(j)->gasmix.name());
				gasUsed[gasName] += diveGases[j].mliter;
			}
		}
	}
	QVector<QPair<QString, int>> gasUsedOrdered;
	gasUsedOrdered.reserve(gasUsed.size());
	for (auto it = gasUsed.cbegin(); it != gasUsed.cend(); ++it)
		gasUsedOrdered.append(qMakePair(it.key(), it.value()));
	std::sort(gasUsedOrdered.begin(), gasUsedOrdered.end(), lessThan);

	return gasUsedOrdered;
}

QString getUserAgent()
{
	QString arch;
	// fill in the system data - use ':' as separator
	// replace all other ':' with ' ' so that this is easy to parse
#ifdef SUBSURFACE_MOBILE
	QString userAgent = QString("Subsurface-mobile:%1:").arg(subsurface_canonical_version());
#elif SUBSURFACE_DOWNLOADER
	QString userAgent = QString("Subsurface-downloader:%1:").arg(subsurface_canonical_version());
#else
	QString userAgent = QString("Subsurface:%1:").arg(subsurface_canonical_version());
#endif
	QString prettyOsName = QSysInfo::prettyProductName();
#if defined(Q_OS_UNIX) && !defined(Q_OS_MAC) && !defined(Q_OS_ANDROID)
	// QSysInfo::kernelType() returns lowercase ("linux" instead of "Linux")
	struct utsname u;
	if (uname(&u) == 0)
		prettyOsName = QString::fromLatin1(u.sysname) + QLatin1String(" (") + prettyOsName + QLatin1Char(')');
#endif

	userAgent.append(prettyOsName.replace(':', ' ') + ":");
	arch = QSysInfo::buildCpuArchitecture().replace(':', ' ');
	userAgent.append(arch);
	if (arch == "i386")
		userAgent.append("/" + QSysInfo::currentCpuArchitecture());
	userAgent.append(":" + getUiLanguage());
	return userAgent;

}

std::string subsurface_user_agent()
{
	return getUserAgent().toStdString();
}

QString getUiLanguage()
{
	return QString::fromStdString(prefs.locale.lang_locale);
}

static std::vector<std::string> get_languages(const QLocale &loc)
{
	std::vector<std::string> res;
	for (const QString &s: loc.uiLanguages())
		res.push_back(s.toStdString());
	return res;
}

/* TOOD: Move this to SettingsObjectWrapper, and also fix this complexity.
 * gezus.
 */
void initUiLanguage()
{
	// set loc as system language or selected language
	loc = QLocale(qPrefLanguage::lang_locale());
	if (qPrefLanguage::use_system_language() && !QLocale().uiLanguages().isEmpty()) {
		loc = QLocale(QLocale().uiLanguages().first());
	}

	// Find language code with one '-', or use the first entry.
	std::vector<std::string> languages = get_languages(loc);
	std::string uiLang;
	if (!languages.empty()) {
		auto it = std::find_if(languages.begin(), languages.end(), [](const std::string &s)
					{ return std::count(s.begin(), s.end(), '-') == 1; });
		uiLang = it == languages.end() ? languages[0] : *it;
	}
#ifdef SUBSURFACE_MOBILE
	report_info("uiLanguages was %s, picked %s", join(languages, ", ").c_str(), uiLang.c_str());
#endif

	// there's a stupid Qt bug on MacOS where uiLanguages doesn't give us the country info
	if (!contains(uiLang, '-') && uiLang != loc.bcp47Name().toStdString()) {
		QLocale loc2(loc.bcp47Name());
		loc = loc2;
		std::vector<std::string> languages = get_languages(loc2);

		if (!languages.empty()) {
			auto it = std::find_if(languages.begin(), languages.end(), [](const std::string &s)
					{ return contains(s, '-'); });
			uiLang = it == languages.end() ? languages[0] : *it;
		}
#ifdef SUBSURFACE_MOBILE
		report_info("bcp47 based languages was %s, picked %s", join(languages, ", ").c_str(), uiLang.c_str());
#endif
	}

	prefs.locale.lang_locale = uiLang;

	qPrefLanguage::applyLocaleDefaults(loc);
}

QLocale getLocale()
{
	return loc;
}

QString getSubsurfaceDataPath(QString folderToFind)
{
	QString execdir;
	QDir folder;

	// first check if we are running in the build dir, so the path that we
	// are looking for is just a  subdirectory of the execution path;
	// this also works on Windows as there we install the dirs
	// under the application path
	execdir = QCoreApplication::applicationDirPath();
	folder = QDir(execdir.append(QDir::separator()).append(folderToFind));
	if (folder.exists())
		return folder.absolutePath();

	// next check for the Linux typical $(prefix)/share/subsurface
	execdir = QCoreApplication::applicationDirPath();
	if (execdir.contains("bin")) {
		folder = QDir(execdir.replace("bin", "share/subsurface/").append(folderToFind));
		if (folder.exists())
			return folder.absolutePath();
	}
	// then look for the usual locations on a Mac
	execdir = QCoreApplication::applicationDirPath();
	folder = QDir(execdir.append("/../Resources/share/").append(folderToFind));
	if (folder.exists())
		return folder.absolutePath();
	execdir = QCoreApplication::applicationDirPath();
	folder = QDir(execdir.append("/../Resources/").append(folderToFind));
	if (folder.exists())
		return folder.absolutePath();
	return QString();
}

static const char *printing_templates = "printing_templates";

QString getPrintingTemplatePathUser()
{
	// Function-local statics are initialized on first invocation
	static QString path(QString::fromStdString(system_default_directory()) +
			    QDir::separator() +
			    QString(printing_templates));
	return path;
}

QString getPrintingTemplatePathBundle()
{
	// Function-local statics are initialized on first invocation
	static QString path(getSubsurfaceDataPath(printing_templates));
	return path;
}

QDateTime timestampToDateTime(timestamp_t when)
{
	// Subsurface always uses "local time" as in "whatever was the local time at the location"
	// so all time stamps have no time zone information and are in UTC
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
	return QDateTime::fromMSecsSinceEpoch(1000 * when, QTimeZone::utc());
#else
	return QDateTime::fromMSecsSinceEpoch(1000 * when, Qt::UTC);
#endif
}

timestamp_t dateTimeToTimestamp(const QDateTime &t)
{
	return t.toSecsSinceEpoch();
}

int parseDurationToSeconds(const QString &text)
{
	int secs;
	QString numOnly = text;
	QString hours, minutes, seconds;
	numOnly.replace(",", ".").remove(QRegularExpression("[^-0-9.:]"));
	if (numOnly.isEmpty())
		return 0;
	if (numOnly.contains(':')) {
		hours = numOnly.left(numOnly.indexOf(':'));
		minutes = numOnly.right(numOnly.length() - hours.length() - 1);
		if (minutes.contains(':')) {
			numOnly = minutes;
			minutes = numOnly.left(numOnly.indexOf(':'));
			seconds = numOnly.right(numOnly.length() - minutes.length() - 1);
		}
	} else {
		hours = QStringLiteral("0");
		minutes = std::move(numOnly);
	}
	secs = lrint(hours.toDouble() * 3600 + minutes.toDouble() * 60 + seconds.toDouble());
	return secs;
}

int parseLengthToMm(const QString &text)
{
	int mm;
	QString numOnly = text;
	numOnly.replace(",", ".").remove(QRegularExpression("[^-0-9.]"));
	if (numOnly.isEmpty())
		return 0;
	double number = numOnly.toDouble();
	if (text.contains(gettextFromC::tr("m"), Qt::CaseInsensitive)) {
		mm = lrint(number * 1000);
	} else if (text.contains(gettextFromC::tr("ft"), Qt::CaseInsensitive)) {
		mm = feet_to_mm(number);
	} else {
		switch (prefs.units.length) {
		case units::FEET:
			mm = feet_to_mm(number);
			break;
		case units::METERS:
			mm = lrint(number * 1000);
			break;
		default:
			mm = 0;
		}
	}
	return mm;

}

int parseTemperatureToMkelvin(const QString &text)
{
	int mkelvin;
	QString numOnly = text;
	numOnly.replace(",", ".").remove(QRegularExpression("[^-0-9.]"));
	if (numOnly.isEmpty())
		return 0;
	double number = numOnly.toDouble();
	if (text.contains(gettextFromC::tr("C"), Qt::CaseInsensitive)) {
		mkelvin = C_to_mkelvin(number);
	} else if (text.contains(gettextFromC::tr("F"), Qt::CaseInsensitive)) {
		mkelvin = F_to_mkelvin(number);
	} else {
		switch (prefs.units.temperature) {
		case units::CELSIUS:
			mkelvin = C_to_mkelvin(number);
			break;
		case units::FAHRENHEIT:
			mkelvin = F_to_mkelvin(number);
			break;
		default:
			mkelvin = 0;
		}
	}
	return mkelvin;
}

int parsePressureToMbar(const QString &text)
{
	int mbar;
	QString numOnly = text;
	// different locales use different symbols as group separator or decimal separator
	// (I think it's usually '.' and ',' - but maybe there are others?)
	// let's use Qt's help to get the parsing right
	QString validNumberCharacters("0-9");
	validNumberCharacters += loc.decimalPoint();
	validNumberCharacters += loc.groupSeparator();
	numOnly.remove(QRegularExpression(QString("[^%1]").arg(validNumberCharacters)));
	if (numOnly.isEmpty())
		return 0;
	double number = loc.toDouble(numOnly);
	if (text.contains(gettextFromC::tr("bar"), Qt::CaseInsensitive)) {
		mbar = lrint(number * 1000);
	} else if (text.contains(gettextFromC::tr("psi"), Qt::CaseInsensitive)) {
		mbar = psi_to_mbar(number);
	} else {
		switch (prefs.units.pressure) {
		case units::BAR:
			mbar = lrint(number * 1000);
			break;
		case units::PSI:
			mbar = psi_to_mbar(number);
			break;
		default:
			mbar = 0;
		}
	}
	return mbar;
}

int parseGasMixO2(const QString &text)
{
	QString gasString = text;
	int o2, number;
	if (gasString.contains(gettextFromC::tr("AIR"), Qt::CaseInsensitive)) {
		o2 = O2_IN_AIR;
	} else if (gasString.contains(gettextFromC::tr("EAN"), Qt::CaseInsensitive)) {
		gasString.remove(QRegularExpression("[^0-9]"));
		number = gasString.toInt();
		o2 = number * 10;
	} else if (gasString.contains("/")) {
		QStringList gasSplit = gasString.split("/");
		number = gasSplit[0].toInt();
		o2 = number * 10;
	} else {
		number = gasString.toInt();
		o2 = number * 10;
	}
	return o2;
}

int parseGasMixHE(const QString &text)
{
	QString gasString = text;
	int he, number;
	if (gasString.contains("/")) {
		QStringList gasSplit = gasString.split("/");
		number = gasSplit[1].toInt();
		he = number * 10;
	} else {
		he = 0;
	}
	return he;
}

// Get local seconds since Epoch from ISO formatted UTC date time + offset string
time_t get_dive_datetime_from_isostring(const char *when) {
	QDateTime divetime = QDateTime::fromString(when, Qt::ISODate);
	return (time_t)(divetime.toSecsSinceEpoch());
}

QString get_short_dive_date_string(timestamp_t when)
{
	QDateTime ts;
	ts.setMSecsSinceEpoch(when * 1000L);
	return loc.toString(ts.toUTC(), QString::fromStdString(prefs.date_format_short + " " + prefs.time_format));
}

static QString get_dive_only_date_string(timestamp_t when)
{
	QDateTime ts;
	ts.setMSecsSinceEpoch(when * 1000L);
	return loc.toString(ts.toUTC(), QString::fromStdString(prefs.date_format));
}

QString get_first_dive_date_string()
{
	const dive_table &dives = divelog.dives;
	return !dives.empty() ? get_dive_only_date_string(dives[0]->when) : gettextFromC::tr("no dives");
}

QString get_last_dive_date_string()
{
	const dive_table &dives = divelog.dives;
	return !dives.empty() ? get_dive_only_date_string(dives.back()->when) : gettextFromC::tr("no dives");
}

std::string get_current_date()
{
	QDateTime ts(QDateTime::currentDateTime());;
	QString current_date;

	current_date = loc.toString(ts, QString::fromStdString(prefs.date_format_short));

	return current_date.toStdString();
}

static QMutex hashOfMutex;
static QHash<QString, QString> localFilenameOf;

std::string hashfile_name()
{
	return std::string(system_default_directory()) + "/hashes";
}

static QString thumbnailDir()
{
	return QString::fromStdString(system_default_directory() + "/thumbnails/");
}

// Calculate thumbnail filename by hashing name of file.
QString thumbnailFileName(const QString &filename)
{
	if (filename.isEmpty())
		return QString();
	QCryptographicHash hash(QCryptographicHash::Sha1);
	hash.addData(filename.toUtf8());
	return thumbnailDir() + hash.result().toHex();
}

// TODO: This is a temporary helper struct. Remove in due course with convertLocalFilename().
struct HashToFile {
	QByteArray hash;
	QString filename;
	bool operator< (const HashToFile &h) const {
		return hash < h.hash;
	}
};

// During a transition period, convert the hash->localFilename into a canonicalFilename->localFilename.
// TODO: remove this code in due course
static void convertLocalFilename(const QHash<QString, QByteArray> &hashOf, const QHash<QByteArray, QString> &hashToLocal)
{
	// Bail out early if there is nothing to do
	if (hashToLocal.isEmpty())
		return;

	// Create a vector of hash/filename pairs and sort by hash.
	// Elements can then be accessed with binary search.
	QHash<QByteArray, QString> canonicalFilenameByHash;
	QVector<HashToFile> h2f;
	h2f.reserve(hashOf.size());
	for (auto it = hashOf.cbegin(); it != hashOf.cend(); ++it)
		h2f.append({ it.value(), it.key() });
	std::sort(h2f.begin(), h2f.end());

	// Make the canonical-to-local connection
	for (auto it = hashToLocal.cbegin(); it != hashToLocal.cend(); ++it) {
		QByteArray hash = it.key();
		HashToFile dummy { hash, QString() };
		for(auto it2 = std::lower_bound(h2f.begin(), h2f.end(), dummy);
		    it2 != h2f.end() && it2->hash == hash; ++it2) {
			// Note that learnPictureFilename cares about all the special cases,
			// i.e. either filename being empty or both filenames being equal.
			learnPictureFilename(it2->filename, it.value());
		}
		QString canonicalFilename = canonicalFilenameByHash.value(it.key());
	}
}

void read_hashes()
{
	QFile hashfile(QString::fromStdString(hashfile_name()));
	if (hashfile.open(QIODevice::ReadOnly)) {
		QDataStream stream(&hashfile);
		QHash<QByteArray, QString> localFilenameByHash;
		QHash<QString, QByteArray> hashOf;
		stream >> localFilenameByHash;		// For backwards compatibility
		stream >> hashOf;			// For backwards compatibility
		QHash <QString, QImage> thumbnailCache;
		stream >> thumbnailCache;		// For backwards compatibility
		QMutexLocker locker(&hashOfMutex);
		stream >> localFilenameOf;
		locker.unlock();
		hashfile.close();
		convertLocalFilename(hashOf, localFilenameByHash);
	}
	QMutexLocker locker(&hashOfMutex);
	localFilenameOf.remove("");

	// Make sure that the thumbnail directory exists
	QDir().mkpath(thumbnailDir());
}

void write_hashes()
{
	QSaveFile hashfile(QString::fromStdString(hashfile_name()));
	QMutexLocker locker(&hashOfMutex);

	if (hashfile.open(QIODevice::WriteOnly)) {
		QDataStream stream(&hashfile);
		stream << QHash<QByteArray, QString>();	// Empty hash to filename - for backwards compatibility
		stream << QHash<QString, QByteArray>(); // Empty hashes - for backwards compatibility
		stream << QHash<QString,QImage>();	// Empty thumbnailCache - for backwards compatibility
		stream << localFilenameOf;
		hashfile.commit();
	} else {
		qWarning() << "Cannot open hashfile for writing: " << hashfile.fileName();
	}
}

void learnPictureFilename(const QString &originalName, const QString &localName)
{
	if (originalName.isEmpty() || localName.isEmpty())
		return;
	QMutexLocker locker(&hashOfMutex);
	// Only keep track of images where original and local names differ
	if (originalName == localName)
		localFilenameOf.remove(originalName);
	else
		localFilenameOf[originalName] = localName;
}

QString localFilePath(const QString &originalFilename)
{
	QMutexLocker locker(&hashOfMutex);
	return localFilenameOf.value(originalFilename, originalFilename);
}

// TODO: Apparently Qt has no simple way of listing the supported video
// codecs? Do we have to query them by hand using QMediaPlayer::hasSupport()?
const QStringList videoExtensionsList = {
	"*.avi", "*.mp4", "*.mov", "*.mpeg", "*.mpg", "*.wmv"
};

// Raw extensions according to https://en.wikipedia.org/wiki/Raw_image_format
static const QStringList rawExtensionsList = {
#ifdef LIBRAW_SUPPORT
	"*.3fr", "*.ari", "*.arw", "*.bay", "*.braw", "*.crw", "*.cr2", "*.cr3", "*.cap",
	"*.data", "*.dcs", "*.dcr", "*.dng", "*.drf", "*.eip", "*.erf", "*.fff", "*.gpr",
	"*.iiq", "*.k25", "*.kdc", "*.mdc", "*.mef", "*.mos", "*.mrw", "*.nef", "*.nrw",
	"*.obm", "*.orf", "*.pef", "*.ptx", "*.pxn", "*.r3d", "*.raf", "*.raw", "*.rwl",
	"*.rw2", "*.rwz", "*.sr2", "*.srf", "*.srw", "*.x3f"
#endif
};

QStringList mediaExtensionFilters()
{
	return imageExtensionFilters() + videoExtensionsList;
}

QStringList imageExtensionFilters()
{
	QStringList filters;
	for (QString format: QImageReader::supportedImageFormats())
		filters.append("*." + format);
	return filters + rawExtensionsList;
}

std::string local_file_path(const struct picture &picture)
{
	return localFilePath(QString::fromStdString(picture.filename)).toStdString();
}

QString get_gas_string(struct gasmix gas)
{
	return QString::fromStdString(gas.name());
}

QString get_dive_gas(const struct dive *d, int dcNr, int cylinderId)
{
	const cylinder_t *cyl = d->get_cylinder(cylinderId);
	const divecomputer *dc = d->get_dc(dcNr);

	bool showUse = (dc->divemode == CCR) | !is_cylinder_use_appropriate(*dc, *cyl, false);

	QString gasType = get_gas_string(cyl->gasmix);
	QString gasName;
	/* Check if we have the same gasmix two or more times
	 * If yes return more verbose string */
	int same_gas = same_gasmix_cylinder(*cyl, cylinderId, d, true);
	if (same_gas != -1) {
		gasType += QString(" (%1 %2").arg(gettextFromC::tr("cyl.")).arg(cylinderId + 1);
		gasName = QString::fromStdString(d->get_cylinder(cylinderId)->type.description);
	}

	if (showUse) {
		if (gasName.isNull())
			gasType += " (";
		else
			gasType += ", ";
		gasType += gettextFromC::tr(cylinderuse_text[d->get_cylinder(cylinderId)->cylinder_use]);
	}

	if (!gasName.isNull())
		gasType += QString(", %1").arg(gasName);

	if (!gasName.isNull() || showUse)
		gasType += ")";

	return gasType;
}

std::vector<std::pair<int, QString>> get_dive_gas_list(const struct dive *d, int dcNr, bool showOnlyAppropriate)
{
	const divecomputer *dc = d->get_dc(dcNr);
	std::vector<std::pair<int, QString>> list;
	for (unsigned int i = 0; i < d->cylinders.size(); i++) {
		if (showOnlyAppropriate && !is_cylinder_use_appropriate(*dc, *d->get_cylinder(i), false))
			continue;

		list.push_back(std::pair(i, get_dive_gas(d, dcNr, i)));
	}

	return list;
}

std::vector<std::pair<int, QString>> get_tank_sensor_list(const divecomputer &dc)
{
	std::vector<std::tuple<int, pressure_t, pressure_t>> sensorRecords;
	for (const auto &sample: dc.samples) {
		for (int s = 0; s < MAX_SENSORS; ++s) {
			if (sample.pressure[s].mbar) {
				int sensorNumber = sample.sensor[s];
				auto sensorRecord = std::find_if(sensorRecords.begin(), sensorRecords.end(), [sensorNumber](const auto sensorRecord ) { return std::get<0>(sensorRecord) == sensorNumber; });
				if (sensorRecord == sensorRecords.end()) {
					sensorRecords.push_back({ sensorNumber, sample.pressure[s], sample.pressure[s] });
				} else {
					if (sample.pressure[s].mbar > std::get<1>(*(sensorRecord)).mbar)
						std::get<1>(*(sensorRecord)) = sample.pressure[s];
					if (sample.pressure[s].mbar < std::get<2>(*(sensorRecord)).mbar)
						std::get<2>(*(sensorRecord)) = sample.pressure[s];
				}
			}
		}
	}

	std::sort(sensorRecords.begin(), sensorRecords.end(), [](const auto &a, const auto &b) { return std::get<0>(a) < std::get<0>(b); });

	std::vector<std::pair<int, QString>> list;
	for (auto &sensorRecord: sensorRecords) {
		int sensorNumber = std::get<0>(sensorRecord);
		list.push_back(std::pair(std::get<0>(sensorRecord), QStringLiteral("%1: %2 to %3 ").arg(sensorNumber >= 0 ? QString::number(sensorNumber + 1) : "-").arg(get_pressure_string(std::get<1>(sensorRecord), true), get_pressure_string(std::get<2>(sensorRecord), true))));
	}

	return list;
}

QStringList stringToList(const QString &s)
{
	QStringList res = s.split(",", SKIP_EMPTY);
	for (QString &str: res)
		str = str.trimmed();
	return res;
}

// AI-generated (Claude)
/**
 * @brief find_urls finds the web addresses in a text, such as a dive's notes
 * An address starts with a scheme and "://", for example "https://", and
 * runs up to the next space. Punctuation at its end, such as a full stop or a
 * closing bracket without an opening one in the address, is taken to belong
 * to the sentence around it, not to the address.
 * @param text The text to search.
 * @return The start and the length of each address, in the order they appear.
 */
std::vector<std::pair<int, int>> find_urls(const QString &text)
{
	// Unicode properties, so that \s also stops at a non-breaking space,
	// which text pasted from web pages often has. The scheme may follow any
	// character that can't be part of it, so that an address straight after
	// text in, for example, Chinese is found too.
	static const QRegularExpression urlRe(R"((?<![A-Za-z0-9+.\-])[A-Za-z][A-Za-z0-9+.\-]*://[^\s<>"]+)",
					      QRegularExpression::UseUnicodePropertiesOption);
	static const QString trailing = QStringLiteral(".,;:!?'\"");
	std::vector<std::pair<int, int>> res;
	QRegularExpressionMatchIterator it = urlRe.globalMatch(text);
	while (it.hasNext()) {
		QRegularExpressionMatch match = it.next();
		QString url = match.captured();
		int schemeEnd = url.indexOf("://") + 3;
		// Unmatched closing brackets: more closing than opening ones.
		qsizetype parens = url.count(')') - url.count('(');
		qsizetype squares = url.count(']') - url.count('[');
		while (url.size() > schemeEnd) {
			QChar last = url.back();
			if (last == ')' && parens > 0)
				--parens;
			else if (last == ']' && squares > 0)
				--squares;
			else if (!trailing.contains(last))
				break;
			url.chop(1);
		}
		if (url.size() > schemeEnd)
			res.emplace_back(match.capturedStart(), url.size());
	}
	return res;
}

weight_t string_to_weight(const char *str)
{
	const char *end;
	double value = permissive_strtod(str, &end);
	QString rest = QString(end).trimmed();
	QString local_kg = gettextFromC::tr("kg");
	QString local_lbs = gettextFromC::tr("lbs");
	weight_t weight;

	if (rest.startsWith("kg") || rest.startsWith(local_kg))
		goto kg;
	// using just "lb" instead of "lbs" is intentional - some people might enter the singular
	if (rest.startsWith("lb") || rest.startsWith(local_lbs))
		goto lbs;
	if (prefs.units.weight == prefs.units.LBS)
		goto lbs;
kg:
	weight.grams = lrint(value * 1000);
	return weight;
lbs:
	weight.grams = lbs_to_grams(value);
	return weight;
}

depth_t string_to_depth(const char *str)
{
	const char *end;
	double value = permissive_strtod(str, &end);
	QString rest = QString(end).trimmed();
	QString local_ft = gettextFromC::tr("ft");
	QString local_m = gettextFromC::tr("m");
	depth_t depth;

	if (value < 0)
		value = 0;
	if (rest.startsWith("m") || rest.startsWith(local_m))
		goto m;
	if (rest.startsWith("ft") || rest.startsWith(local_ft))
		goto ft;
	if (prefs.units.length == prefs.units.FEET)
		goto ft;
m:
	depth.mm = lrint(value * 1000);
	return depth;
ft:
	depth.mm = feet_to_mm(value);
	return depth;
}

pressure_t string_to_pressure(const char *str)
{
	const char *end;
	double value = permissive_strtod(str, &end);
	QString rest = QString(end).trimmed();
	QString local_psi = gettextFromC::tr("psi");
	QString local_bar = gettextFromC::tr("bar");
	pressure_t pressure;

	if (rest.startsWith("bar") || rest.startsWith(local_bar))
		goto bar;
	if (rest.startsWith("psi") || rest.startsWith(local_psi))
		goto psi;
	if (prefs.units.pressure == prefs.units.PSI)
		goto psi;
bar:
	pressure.mbar = lrint(value * 1000);
	return pressure;
psi:
	pressure.mbar = psi_to_mbar(value);
	return pressure;
}

volume_t string_to_volume(const char *str, pressure_t workp)
{
	const char *end;
	double value = permissive_strtod(str, &end);
	QString rest = QString(end).trimmed();
	QString local_l = gettextFromC::tr("l");
	QString local_cuft = gettextFromC::tr("cuft");
	volume_t volume;

	if (rest.startsWith("L") || rest.startsWith("l") || rest.startsWith("ℓ") || rest.startsWith(local_l))
		goto l;
	if (rest.startsWith("cuft") || rest.startsWith(local_cuft))
		goto cuft;
	/*
	 * If we don't have explicit units, and there is no working
	 * pressure, we're going to assume "liter" even in imperial
	 * measurements.
	 */
	if (!workp.mbar)
		goto l;
	if (prefs.units.volume == prefs.units.LITER)
		goto l;
cuft:
	if (workp.mbar)
		value /= bar_to_atm(workp.mbar / 1000.0);
	value = cuft_to_l(value);
l:
	volume.mliter = lrint(value * 1000);
	return volume;
}

fraction_t string_to_fraction(const char *str)
{
	const char *end;
	double value = permissive_strtod(str, &end);
	fraction_t fraction;

	fraction.permille = lrint(value * 10);
	/*
	 * Don't permit values less than zero or greater than 100%
	 */
	// TODO: use std::clamp() once we have comparison on unit types
	if (fraction.permille < 0)
		fraction = 0_percent;
	else if (fraction.permille > 1000)
		fraction = 100_percent;
	return fraction;
}

// Sadly, the standard C++ library's regexp support is mediocre at best.
static void sanitize_email(std::string &email)
{
	size_t j = 0;
	for (char c: email) {
		if (isalnum(c) || c == '@' || c == '.' ||
		    c == '_' || c == '+' || c == '-')
			email[j++] = c;
	}
	email.resize(j);
}

std::optional<std::string> getCloudURL()
{
	std::string email(prefs.cloud_storage_email);
	sanitize_email(email);
	if (email.empty() || prefs.cloud_storage_password.empty()) {
		report_error("Please configure Cloud storage email and password in the preferences");
		return {};
	}
	prefs.cloud_storage_email_encoded = email;
	std::string filename = std::string(prefs.cloud_base_url) + "git/" + email + "[" + email + "]";
	if (verbose)
		report_info("returning cloud URL %s", filename.c_str());
	return filename;
}

void subsurface_mkdir(const char *dir)
{
	QDir directory;
	if (!directory.mkpath(QString(dir)))
		report_info("failed to create path %s", dir);
}

void init_proxy()
{
	QNetworkProxy proxy;
	proxy.setType(QNetworkProxy::ProxyType(prefs.proxy_type));
	proxy.setHostName(QString::fromStdString(prefs.proxy_host));
	proxy.setPort(prefs.proxy_port);
	if (prefs.proxy_auth) {
		proxy.setUser(QString::fromStdString(prefs.proxy_user));
		proxy.setPassword(QString::fromStdString(prefs.proxy_pass));
	}
	QNetworkProxy::setApplicationProxy(proxy);
}

void parse_seabear_header(const char *filename, struct xml_params *params)
{
	QFile f(filename);

	if (!f.open(QFile::ReadOnly))
		return;

	QString parseLine = f.readLine();

	/*
	 * Parse dive number from Seabear CSV header
	 */

	while ((parseLine = f.readLine().trimmed()).length() > 0 && !f.atEnd()) {
		if (parseLine.contains("//DIVE NR: ")) {
			xml_params_add(params, "diveNro",
				       qPrintable(parseLine.replace(QString::fromLatin1("//DIVE NR: "), QString::fromLatin1(""))));
			break;
		}
	}
	f.seek(0);

	/*
	 * Parse header - currently only interested in sample
	 * interval and hardware version. If we have old format
	 * the interval value is missing from the header.
	 */

	while ((parseLine = f.readLine().trimmed()).length() > 0 && !f.atEnd()) {
		if (parseLine.contains("//Hardware Version: ")) {
			xml_params_add(params, "hw",
				       qPrintable(parseLine.replace(QString::fromLatin1("//Hardware Version: "),
						  QString::fromLatin1("\"Seabear ")).trimmed().append("\"")));
			break;
		}
	}
	f.seek(0);

	/*
	 * Grab the sample interval
	 */

	while ((parseLine = f.readLine().trimmed()).length() > 0 && !f.atEnd()) {
		if (parseLine.contains("//Log interval: ")) {
			xml_params_add(params, "delta",
				       qPrintable(parseLine.remove(QString::fromLatin1("//Log interval: ")).trimmed().remove(QString::fromLatin1(" s"))));
			break;
		}
	}
	f.seek(0);

	/*
	 * Dive mode, can be: OC, APNEA, BOTTOM TIMER, CCR, CCR SENSORBOARD
	 * Note that we scan over the "Log interval" on purpose
	 */

	while ((parseLine = f.readLine().trimmed()).length() > 0 && !f.atEnd()) {
		QString needle = "//Mode: ";
		if (parseLine.contains(needle)) {
			QString mode = parseLine.replace(needle, QString::fromLatin1(""));
			if (mode == "CCR" || mode == "CCR SENSORBOARD")
				// If this is a CCR dive, add a default setpoint to trigger the creation of a diluent cylinder
				xml_params_add_int(params, "setpointField", 1300);

			xml_params_add(params, "diveMode", qPrintable(mode.prepend("\"").append("\"")));
		}
	}
	f.seek(0);

	/*
	 * Grabbing some fields for the extradata
	 */

	while ((parseLine = f.readLine().trimmed()).length() > 0 && !f.atEnd()) {
		QString needle = "//Firmware Version: ";
		if (parseLine.contains(needle)) {
			xml_params_add(params, "Firmware",
				       qPrintable(parseLine.replace(needle, QString::fromLatin1("")).prepend("\"").append("\"")));
		}
	}
	f.seek(0);

	while ((parseLine = f.readLine().trimmed()).length() > 0 && !f.atEnd()) {
		QString needle = "//Serial number: ";
		if (parseLine.contains(needle)) {
			xml_params_add(params, "Serial",
				       qPrintable(parseLine.replace(needle, QString::fromLatin1("")).prepend("\"").append("\"")));
		}
	}
	f.seek(0);

	while ((parseLine = f.readLine().trimmed()).length() > 0 && !f.atEnd()) {
		QString needle = "//GF: ";
		if (parseLine.contains(needle)) {
			xml_params_add(params, "GF",
				       qPrintable(parseLine.replace(needle, QString::fromLatin1("")).prepend("\"").append("\"")));
		}
	}
	f.seek(0);

	while ((parseLine = f.readLine().trimmed()).length() > 0 && !f.atEnd()) {
	}

	/*
	 * Parse CSV fields
	 */

	parseLine = f.readLine().trimmed();

	const QStringList currColumns = parseLine.split(';');
	unsigned short index = 0;
	for (const QString &columnText: currColumns) {
		if (columnText == "Time") {
			xml_params_add_int(params, "timeField", index++);
		} else if (columnText == "Depth") {
			xml_params_add_int(params, "depthField", index++);
		} else if (columnText == "Temperature") {
			xml_params_add_int(params, "tempField", index++);
		} else if (columnText == "NDT") {
			xml_params_add_int(params, "ndlField", index++);
		} else if (columnText == "TTS") {
			xml_params_add_int(params, "ttsField", index++);
		} else if (columnText == "pO2_1") {
			xml_params_add_int(params, "o2sensor1Field", index++);
		} else if (columnText == "pO2_2") {
			xml_params_add_int(params, "o2sensor2Field", index++);
		} else if (columnText == "pO2_3") {
			xml_params_add_int(params, "o2sensor3Field", index++);
		} else if (columnText == "Ceiling") {
			/* TODO: Add support for dive computer reported ceiling*/
			xml_params_add_int(params, "ceilingField", index++);
		} else if (columnText == "Tank pressure") {
			xml_params_add_int(params, "pressureField", index++);
		} else {
			// We do not know about this value
			report_info("Seabear import found an un-handled field: %s", qPrintable(columnText));
		}
	}

	/* Separator is ';' and the index for that in DiveLogImportDialog constructor is 2 */
	xml_params_add_int(params, "separatorIndex", 2);

	/* And metric units */
	xml_params_add_int(params, "units", 0);

	f.close();
}

// function to call to allow the UI to show updates for longer running activities
void (*uiNotificationCallback)(QString msg) = nullptr;

void uiNotification(const QString &msg)
{
	if (uiNotificationCallback != nullptr)
		uiNotificationCallback(msg);
}

void emit_reset_signal()
{
	emit diveListNotifier.dataReset();
}
