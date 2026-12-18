// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "cylinderchanges.h"
#include "gettext.h"
#include "pref.h"

#include <QDateTime>
#include <QFile>
#include <QSaveFile>

static std::vector<std::string> cylinder_changes;

/**
 * @brief clear_cylinder_changes forgets the cylinder changes of the last import
 */
void clear_cylinder_changes()
{
	cylinder_changes.clear();
}

/**
 * @brief add_cylinder_change adds the cylinder changes of one dive
 * @param text The changes, one or more lines ending in a newline.
 */
void add_cylinder_change(std::string text)
{
	cylinder_changes.push_back(std::move(text));
}

/**
 * @brief get_cylinder_changes gives the cylinder changes of the last import
 * @return One text per changed dive.
 */
const std::vector<std::string> &get_cylinder_changes()
{
	return cylinder_changes;
}

/**
 * @brief cylinder_changes_text gives the cylinder changes of the last import as
 * the text of the file that write_cylinder_changes() writes
 * @return The text, with a heading, or an empty string if there are no changes.
 */
std::string cylinder_changes_text()
{
	if (cylinder_changes.empty())
		return std::string();
	std::string text = translate("gettextFromC", "Cylinders changed by downloading dives again");
	text += "\n\n";
	for (const std::string &change: cylinder_changes)
		text += change + "\n";
	return text;
}

/**
 * @brief write_cylinder_changes writes the cylinder changes of the last import to
 * a new text file, named after the time, in a directory
 * If there is already a file of that name, from an import in the same second, a
 * number is added to the name. The name is claimed by creating an empty file,
 * which fails if the file already exists, so two imports writing at the same
 * moment can't pick the same name, and an existing list is never replaced.
 * The list is then written under another name and only renamed to the claimed
 * one if all of it was written, so a failed write doesn't leave part of a list
 * behind; the empty file is removed in that case.
 * @param dir The directory.
 * @return The path of the file, or an empty string if there are no changes or the
 * file can't be written.
 */
std::string write_cylinder_changes(const std::string &dir)
{
	std::string text = cylinder_changes_text();
	if (text.empty())
		return std::string();

	QString base = QString::fromStdString(dir) + "/cylinder-changes-" +
		       QDateTime::currentDateTime().toString("yyyy-MM-dd-HHmmss");
	QString path;
	for (int i = 1;; i++) {
		if (i > 1000)
			return std::string();
		path = i == 1 ? base + ".txt" : QStringLiteral("%1-%2.txt").arg(base).arg(i);
		QFile claim(path);
		if (claim.open(QIODevice::WriteOnly | QIODevice::NewOnly))
			break;
		// Not taken, so it can't be created at all, e.g. in a read-only directory.
		if (!claim.exists())
			return std::string();
	}

	// Only rename the list onto the claimed name if all of it was written.
	QSaveFile f(path);
	qint64 size = static_cast<qint64>(text.size());
	if (f.open(QIODevice::WriteOnly | QIODevice::Text) &&
	    f.write(text.data(), size) == size && f.flush() && f.commit())
		return path.toStdString();
	QFile::remove(path);
	return std::string();
}

/**
 * @brief write_cylinder_changes writes the cylinder changes of the last import to
 * a new text file in the default directory for the dive log, see
 * write_cylinder_changes(const std::string &)
 * @return The path of the file, or an empty string if there are no changes or the
 * file can't be written.
 */
std::string write_cylinder_changes()
{
	return write_cylinder_changes(system_default_directory());
}
