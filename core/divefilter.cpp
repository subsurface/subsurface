// SPDX-License-Identifier: GPL-2.0

#include "divefilter.h"
#include "divelist.h"
#include "divelog.h"
#include "gettextfromc.h"
#include "pref.h"
#include "range.h"
#include "selection.h"
#include "subsurface-qt/divelistnotifier.h"

// Set filter status of dive and return whether it has been changed
bool DiveFilter::setFilterStatus(struct dive *d, bool shown, std::vector<dive *> &removeFromSelection) const
{
	bool old_shown, changed;
	if (!d)
		return false;
	old_shown = !d->hidden_by_filter;
	d->hidden_by_filter = !shown;
	if (!shown && d->selected)
		removeFromSelection.push_back(d);
	changed = old_shown != shown;
	if (changed)
		shown_dives += shown - old_shown;
	return changed;
}

void DiveFilter::updateDiveStatus(dive *d, bool newStatus, ShownChange &change, std::vector<dive *> &removeFromSelection) const
{
	if (setFilterStatus(d, newStatus, removeFromSelection)) {
		if (newStatus)
			change.newShown.push_back(d);
		else
			change.newHidden.push_back(d);
	}
}

bool FilterData::operator==(const FilterData &f2) const
{
	return fullText.originalQuery == f2.fullText.originalQuery &&
	       fulltextStringMode == f2.fulltextStringMode &&
	       constraints == f2.constraints;
}

bool FilterData::validFilter() const
{
	return fullText.doit() || !constraints.empty();
}

ShownChange DiveFilter::update(const QVector<dive *> &dives) const
{
	ShownChange res;
	bool doDS = diveSiteMode();
	bool doFullText = filterData.fullText.doit();
	std::vector<dive *> selection = getDiveSelection();
	std::vector<dive *> removeFromSelection;
	for (dive *d: dives) {
		// There are three modes: divesite, fulltext, normal
		bool newStatus = doDS        ? range_contains(dive_sites, d->dive_site) &&
					 (!d->invalid || prefs.display_invalid_dives) :
				 doFullText  ? fulltext_dive_matches(d, filterData.fullText, filterData.fulltextStringMode) && showDive(d) :
					       showDive(d);
		updateDiveStatus(d, newStatus, res, removeFromSelection);
	}
	updateSelection(selection, std::vector<dive *>(), removeFromSelection);
	res.currentChanged = setSelectionKeepCurrent(selection);
	return res;
}

void DiveFilter::reset()
{
	shown_dives = static_cast<int>(divelog.dives.size());
	for (auto &d: divelog.dives)
		d->hidden_by_filter = false;
	updateAll();
}

ShownChange DiveFilter::updateAll() const
{
	ShownChange res;
	std::vector<dive *> selection = getDiveSelection();
	std::vector<dive *> removeFromSelection;
	// There are three modes: divesite, fulltext, normal
	if (diveSiteMode()) {
		for (auto &d: divelog.dives) {
			bool newStatus = range_contains(dive_sites, d->dive_site) &&
					 (!d->invalid || prefs.display_invalid_dives);
			updateDiveStatus(d.get(), newStatus, res, removeFromSelection);
		}
	} else if (filterData.fullText.doit()) {
		FullTextResult ft = fulltext_find_dives(filterData.fullText, filterData.fulltextStringMode);
		for (auto &d: divelog.dives) {
			bool newStatus = ft.dive_matches(d.get()) && showDive(d.get());
			updateDiveStatus(d.get(), newStatus, res, removeFromSelection);
		}
	} else {
		for (auto &d: divelog.dives) {
			bool newStatus = showDive(d.get());
			updateDiveStatus(d.get(), newStatus, res, removeFromSelection);
		}
	}
	updateSelection(selection, std::vector<dive *>(), removeFromSelection);
	res.currentChanged = setSelectionKeepCurrent(selection);
	return res;
}

DiveFilter *DiveFilter::instance()
{
	static DiveFilter self;
	return &self;
}

DiveFilter::DiveFilter() :
	shown_dives(0),
	diveSiteRefCount(0)
{
}

void DiveFilter::diveRemoved(const dive *d) const
{
	if (!d->hidden_by_filter)
		--shown_dives;
}

// Check the active filter independently of the invalid-dive preference.
bool DiveFilter::matchesActiveFilter(const dive *d) const
{
    if (!d)
        return false;

    if (diveSiteMode())
        return range_contains(dive_sites, d->dive_site);

	if (filterData.fullText.doit()) {
		FullTextResult result = fulltext_find_dives(
			filterData.fullText,
			filterData.fulltextStringMode);

		if (!result.dive_matches(d))
			return false;
	}

    if (!filterData.validFilter())
        return true;

    return std::all_of(filterData.constraints.begin(),
                       filterData.constraints.end(),
                       [d] (const filter_constraint &c) {
                           return filter_constraint_match_dive(c, d);
                       });
}

bool DiveFilter::showDive(const struct dive *d) const
{
	if (d->invalid && !prefs.display_invalid_dives)
		return false;

	if (!filterData.validFilter())
		return true;

	return std::all_of(filterData.constraints.begin(), filterData.constraints.end(),
			   [d] (const filter_constraint &c) { return filter_constraint_match_dive(c, d); });
}

#if !defined(SUBSURFACE_MOBILE) && !defined(SUBSURFACE_DOWNLOADER) && !defined(SUBSURFACE_CLI)
void DiveFilter::startFilterDiveSites(std::vector<dive_site *> ds)
{
	if (++diveSiteRefCount > 1) {
		setFilterDiveSite(std::move(ds));
	} else {
		std::sort(ds.begin(), ds.end());
		dive_sites = std::move(ds);
		// Notify listeners that dive-site filter mode was entered; a
		// listening map widget will reload to show only filtered sites.
		emit diveListNotifier.diveSiteFilterModeChanged();
		emit diveListNotifier.filterReset();
	}
}

void DiveFilter::stopFilterDiveSites()
{
	if (--diveSiteRefCount > 0)
		return;
	dive_sites.clear();
	emit diveListNotifier.filterReset();
	// Notify listeners that dive-site filter mode was left.
	emit diveListNotifier.diveSiteFilterModeChanged();
}

void DiveFilter::setFilterDiveSite(std::vector<dive_site *> ds)
{
	// If the filter didn't change, return early to avoid a full
	// map reload. For a well-defined comparison, sort the vector first.
	std::sort(ds.begin(), ds.end());
	if (ds == dive_sites)
		return;
	dive_sites = std::move(ds);

	emit diveListNotifier.filterReset();
	// Notify UI listeners (map widget, dive list view) that the set of
	// filtered dive sites has changed. Keeping this as a signal avoids
	// pulling desktop-widget headers/symbols into core.
	emit diveListNotifier.filteredDiveSitesChanged(dive_sites);
}

const std::vector<dive_site *> &DiveFilter::filteredDiveSites() const
{
	return dive_sites;
}

bool DiveFilter::diveSiteMode() const
{
	return diveSiteRefCount > 0;
}
#else
bool DiveFilter::diveSiteMode() const
{
	return false;
}
#endif

QString DiveFilter::shownText() const
{
	size_t num = divelog.dives.size();

	if (diveSiteMode() || filterData.validFilter()) {
		return gettextFromC::tr("%L1/%L2 shown").arg(shown_dives).arg(num);
	} else {
		size_t invalid = 0;
		if (!prefs.display_invalid_dives)
			invalid = invalidDives().size();

		if (invalid) {
			return gettextFromC::tr("%L1 dives (%L2 hidden)").arg(num).arg(invalid);
		} else {
			return gettextFromC::tr("%L1 dives").arg(num);
		}
	}
}

int DiveFilter::shownDives() const
{
	return shown_dives;
}

void DiveFilter::setFilter(const FilterData &data)
{
	filterData = data;
	emit diveListNotifier.filterReset();
}

std::vector<dive *> DiveFilter::visibleDives() const
{
	if (shown_dives <= 0)
		return {};

	std::vector<dive *> res;
	res.reserve(shown_dives);

	for (auto &d: divelog.dives) {
		if (!d->hidden_by_filter)
			res.push_back(d.get());
	}
	return res;
}

std::vector<dive *> DiveFilter::invalidDives() const
{
	std::vector<dive *> res;

	for (auto &d: divelog.dives) {
		if (d->invalid)
			res.push_back(d.get());
	}
	return res;
}
