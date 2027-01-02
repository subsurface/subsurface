// SPDX-License-Identifier: GPL-2.0
#ifdef __clang__
// Clang has a bug on zero-initialization of C structs.
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#endif

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _MSC_VER
#include <io.h>
#define write _write
#define close _close
#define unlink _unlink
#define R_OK 4
#define W_OK 2
#else
#include <unistd.h>
#endif
#include <inttypes.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <chrono>
#include "gettext.h"
#include "divelog.h"
#include "divesite.h"
#include "sample.h"
#include "subsurface-float.h"
#include "subsurface-string.h"
#include "format.h"
#include "device.h"
#include "dive.h"
#include "errorhelper.h"
#include "event.h"
#include "sha1.h"
#include "subsurface-time.h"

#include <libdivecomputer/version.h>
#include <libdivecomputer/usbhid.h>
#include <libdivecomputer/usb.h>
#include <libdivecomputer/serial.h>
#include <libdivecomputer/irda.h>
#include <libdivecomputer/bluetooth.h>

#include "libdivecomputer.h"
#include "core/version.h"
#include "core/string-format.h"
#include "core/qthelper.h"
#include "core/pref.h"
#include "core/file.h"
#include "core/bluetoothaddress.h"
#include "core/tankgasguess.h"
#include <algorithm>
#include <array>
#include <charconv>

std::string dumpfile_name;
std::string logfile_name;
std::string progress_bar_text;
void (*progress_callback)(const std::string &text) = NULL;
double progress_bar_fraction = 0.0;

static int stoptime, stopdepth, ndl, po2, cns, heartbeat, bearing;
static bool in_deco, first_temp_is_air;
// AI-generated (Claude)
// Whether the current sample reported a TTS or RBT itself, see sample_cb()
static bool sample_got_tts, sample_got_rbt;
static int current_gas_index;
// AI-generated (Claude)
// The cylinder of each gas mix index reported by libdivecomputer
static std::vector<int> gas_cylinder;
#ifdef DC_SAMPLE_LOCATION
static dc_location_t first_location, last_location;
static bool got_first_location, got_last_location;
#endif
static dc_location_t field_location;
static bool got_field_location;

#define INFO(fmt, ...) report_info("INFO: " fmt, ##__VA_ARGS__)
#define ERROR(fmt, ...)	report_info("ERROR: " fmt, ##__VA_ARGS__)

device_data_t::device_data_t()
{
}

device_data_t::~device_data_t()
{
	if (descriptor)
		dc_descriptor_free(descriptor);
}

/*
 * Directly taken from libdivecomputer's examples/common.c to improve
 * the error messages resulting from libdc's return codes
 */
const char *errmsg (dc_status_t rc)
{
	switch (rc) {
	case DC_STATUS_SUCCESS:
		return "Success";
	case DC_STATUS_UNSUPPORTED:
		return "Unsupported operation";
	case DC_STATUS_INVALIDARGS:
		return "Invalid arguments";
	case DC_STATUS_NOMEMORY:
		return "Out of memory";
	case DC_STATUS_NODEVICE:
		return "No device found";
	case DC_STATUS_NOACCESS:
		return "Access denied";
	case DC_STATUS_IO:
		return "Input/output error";
	case DC_STATUS_TIMEOUT:
		return "Timeout";
	case DC_STATUS_PROTOCOL:
		return "Protocol error";
	case DC_STATUS_DATAFORMAT:
		return "Data format error";
	case DC_STATUS_CANCELLED:
		return "Cancelled";
	default:
		return "Unknown error";
	}
}

/**
 * @brief get_deeper_gasmix Returns the gas mix with the deeper MOD.
 * NOTE: Parameters are passed by value in order to use them as local working
 * storage.
 * Invalid gas mixes are converted to air for the purpose of this operation.
 * The gas mix with the lower MOD is taken as the one with the lower O2 content,
 * or, if equal, the one with the higher HE content. No actual MOD calculations
 * are performed.
 * @param a The first gas mix to compare.
 * @param b The second gas mix to compare.
 * @return The gas mix with the deeper MOD.
 */
static struct gasmix get_deeper_gasmix(struct gasmix a, struct gasmix b)
{
	if (same_gasmix(a, gasmix_invalid)) {
		a = gasmix_air;
	}
	if (same_gasmix(b, gasmix_invalid)) {
		b = gasmix_air;
	}

	if (get_o2(a) < get_o2(b)) {
		return a;
	}
	if (get_o2(a) > get_o2(b)) {
		return b;
	}
	return get_he(a) < get_he(b) ? b : a;
}

/**
 * @brief cylinder_use_from_tank_usage derives a cylinder's use from the tank usage the dive computer reported
 * @param current_use The use already derived from DC_FIELD_GASMIX, or NOT_USED if none was.
 * @param tank_usage The dc_tank_t::usage value the dive computer reported for this tank.
 * @param divemode The dive mode of the dive computer.
 * @param ngases The number of gas mixes reported for the dive.
 * @param ntanks The number of tank sensors reported for the dive.
 * @return The cylinder use to apply.
 */
enum cylinderuse cylinder_use_from_tank_usage(enum cylinderuse current_use, dc_tank_usage_t tank_usage,
					      enum divemode_t divemode, unsigned int ngases, unsigned int ntanks)
{
	// A tank explicitly excluded from the diver's own gas consumption
	// (e.g. a watched/buddy transmitter) must never be counted, even if
	// a DC_FIELD_GASMIX slot already assigned it a use.
	if (tank_usage == DC_TANK_USAGE_EXCLUDED)
		return NOT_USED;

	// A tank the dive computer explicitly flags as part of a combined
	// sidemount bottom gas (single gas mix, two tank sensors) is in use,
	// even though it has no gas mix of its own. Garmin reports the
	// sidemount equivalent as DC_TANK_USAGE_INCLUDED on both tank pods.
	// Never override a cylinder_use already derived from DC_FIELD_GASMIX.
	if (divemode == OC && ngases == 1 && ntanks == 2 && current_use == NOT_USED &&
	    (tank_usage == DC_TANK_USAGE_SIDEMOUNT || tank_usage == DC_TANK_USAGE_INCLUDED))
		return OC_GAS;

	return current_use;
}

// AI-generated (Claude)
/**
 * @brief tanks_linked_to_gasmixes tells whether the dive computer links any tank
 * to a gas mix other than the one at the same index
 * @param tank_gasmix The gas mix index the dive computer reports for each tank,
 * -1 for none.
 * @param ngases The number of gas mixes.
 * @return true if a tank is linked to a valid gas mix with another index.
 */
bool tanks_linked_to_gasmixes(const std::vector<int> &tank_gasmix, unsigned int ngases)
{
	for (size_t i = 0; i < tank_gasmix.size(); i++) {
		int gasmix = tank_gasmix[i];
		if (gasmix >= 0 && (unsigned int)gasmix < ngases && (size_t)gasmix != i)
			return true;
	}
	return false;
}

// AI-generated (Claude)
/**
 * @brief match_tanks_to_gasmixes works out the gas mix and tank of each cylinder
 * Without links (see tanks_linked_to_gasmixes()), the gas mixes are matched to the
 * tanks by position, as before. With links, cylinder i is tank i with its linked gas
 * mix, or none, several tanks can share a gas mix, and the gas mixes without a tank
 * are added as cylinders after the tanks. A tank without a link then has no gas mix,
 * not the one at its index, as the tank and gas mix orders are evidently unrelated.
 * Either way cylinder i is tank i, because the pressure samples identify tanks by
 * index.
 * @param tank_gasmix The gas mix index the dive computer reports for each tank,
 * -1 for none.
 * @param ngases The number of gas mixes.
 * @return The gas mix and tank index of each cylinder, -1 for none.
 */
std::vector<cylinder_source> match_tanks_to_gasmixes(const std::vector<int> &tank_gasmix, unsigned int ngases)
{
	std::vector<cylinder_source> cylinders;
	size_t ntanks = tank_gasmix.size();
	if (!tanks_linked_to_gasmixes(tank_gasmix, ngases)) {
		for (size_t i = 0; i < std::max((size_t)ngases, ntanks); i++)
			cylinders.push_back({ i < ngases ? (int)i : -1, i < ntanks ? (int)i : -1 });
		return cylinders;
	}
	std::vector<bool> has_tank(ngases, false);
	for (size_t i = 0; i < ntanks; i++) {
		int gasmix = tank_gasmix[i];
		if (gasmix < 0 || (unsigned int)gasmix >= ngases)
			gasmix = -1;
		else
			has_tank[gasmix] = true;
		cylinders.push_back({ gasmix, (int)i });
	}
	for (unsigned int i = 0; i < ngases; i++) {
		if (!has_tank[i])
			cylinders.push_back({ (int)i, -1 });
	}
	return cylinders;
}

// AI-generated (Claude)
/**
 * @brief gasmix_cylinders works out the cylinder of each gas mix, for the gas
 * changes, which libdivecomputer reports by gas mix index
 * If several cylinders have a gas mix, e.g. a sidemount pair, it is the first one
 * that is used, e.g. not a buddy's tank the dive computer excludes, or else the
 * first one.
 * @param cylinders The gas mix and tank of each cylinder, see match_tanks_to_gasmixes().
 * @param ngases The number of gas mixes.
 * @param used For each cylinder, whether it is used. If empty, all are.
 * @return The cylinder index of each gas mix, -1 for none.
 */
std::vector<int> gasmix_cylinders(const std::vector<cylinder_source> &cylinders, unsigned int ngases,
				  const std::vector<bool> &used)
{
	std::vector<int> result(ngases, -1);
	for (size_t c = 0; c < cylinders.size(); c++) {
		int gasmix = cylinders[c].gasmix;
		if (gasmix < 0 || (unsigned int)gasmix >= ngases)
			continue;
		bool is_used = c >= used.size() || used[c];
		int current = result[gasmix];
		if (current < 0 || (is_used && (size_t)current < used.size() && !used[current]))
			result[gasmix] = (int)c;
	}
	return result;
}

// AI-generated (Claude)
// The gas mix in use and the tank pressures at each sample, for guess_tank_gasmixes()
struct tank_gas_trace {
	std::vector<tank_gas_sample> samples;
	size_t ntanks = 0;
	int gasmix = -1;
};

/**
 * @brief tank_gas_sample_cb collects the gas mix in use and the tank pressures of
 * each sample, as a libdivecomputer sample callback
 * Each sample starts with its time. A pressure without a sample, or for a tank
 * the dive computer doesn't report, is ignored.
 * @param type The type of the sample value.
 * @param pvalue The sample value.
 * @param userdata The tank_gas_trace to add to.
 */
static void tank_gas_sample_cb(dc_sample_type_t type, const dc_sample_value_t *pvalue, void *userdata)
{
	tank_gas_trace *trace = static_cast<tank_gas_trace *>(userdata);

	switch (type) {
	case DC_SAMPLE_TIME:
		// Each sample starts with its time
		trace->samples.push_back(tank_gas_sample { trace->gasmix, std::vector<int>(trace->ntanks, 0) });
		break;
	case DC_SAMPLE_GASMIX:
		trace->gasmix = pvalue->gasmix == DC_GASMIX_UNKNOWN ? -1 : (int)pvalue->gasmix;
		if (!trace->samples.empty())
			trace->samples.back().gasmix = trace->gasmix;
		break;
	case DC_SAMPLE_PRESSURE:
		// A reading that isn't a plausible tank pressure, e.g. from a parser's
		// counter running past zero, would look like a huge drop or rise
		if (!trace->samples.empty() && pvalue->pressure.tank < trace->ntanks &&
		    pvalue->pressure.value > 0 && pvalue->pressure.value < 1000)
			trace->samples.back().pressure[pvalue->pressure.tank] = lrint(pvalue->pressure.value * 1000);
		break;
	default:
		break;
	}
}

// AI-generated (Claude)
/**
 * @brief apply_tank_gas_guesses adds the guessed gas mixes to the tanks the dive
 * computer doesn't link to a gas mix
 * The links the dive computer reports are kept, and the tanks it excludes from the
 * diver's gas, e.g. a buddy's, are left out. Nothing changes if nothing was guessed,
 * or if the dive computer links no tank to a gas mix and the guesses only confirm
 * the order of the tanks: then the tanks without a guess keep the gas mixes at their
 * index too, as without the guess. If the dive computer links a tank to a gas mix
 * other than the one at its index, any guess changes the tank it is added to, which
 * would otherwise get the deepest gas mix.
 * @param tank_gasmix The gas mix of each tank, -1 for none. The guesses are added.
 * @param guess The guessed gas mix of each tank, -1 for none.
 * @param tank_usage The usage the dive computer reports for each tank.
 * @param ngases The number of gas mixes.
 * @return true if the guesses changed the links.
 */
bool apply_tank_gas_guesses(std::vector<int> &tank_gasmix, const std::vector<int> &guess,
			    const std::vector<dc_tank_usage_t> &tank_usage, unsigned int ngases)
{
	std::vector<int> result = tank_gasmix;
	for (size_t i = 0; i < result.size() && i < guess.size(); i++) {
		bool excluded = i < tank_usage.size() && tank_usage[i] == DC_TANK_USAGE_EXCLUDED;
		if (result[i] < 0 && !excluded)
			result[i] = guess[i];
	}
	if (result == tank_gasmix || !tanks_linked_to_gasmixes(result, ngases))
		return false;
	tank_gasmix = result;
	return true;
}

// AI-generated (Claude)
/**
 * @brief guess_unlinked_tank_gasmixes guesses the gas mixes of the tanks the dive
 * computer doesn't link to a gas mix, see guess_tank_gasmixes(), and notes in the
 * extra data of the dive computer if that changes the cylinders
 * The tanks the dive computer excludes from the diver's gas, e.g. a buddy's, are
 * left out. This makes an extra pass over the samples, as the one that adds them to
 * the dive only comes after the cylinders are set up. libdivecomputer parsers parse
 * the samples again from the start on each pass.
 * @param dive The dive.
 * @param parser The libdivecomputer parser data.
 * @param tank_gasmix The gas mix of each tank, -1 for none. The guesses are added.
 * @param tank_usage The usage the dive computer reports for each tank.
 * @param ngases The number of gas mixes.
 */
static void guess_unlinked_tank_gasmixes(struct dive *dive, dc_parser_t *parser, std::vector<int> &tank_gasmix,
					 const std::vector<dc_tank_usage_t> &tank_usage, unsigned int ngases)
{
	tank_gas_trace trace;
	trace.ntanks = tank_gasmix.size();
	if (dc_parser_samples_foreach(parser, tank_gas_sample_cb, &trace) != DC_STATUS_SUCCESS)
		return;

	std::vector<bool> sidemount(tank_usage.size());
	for (size_t i = 0; i < tank_usage.size(); i++)
		sidemount[i] = tank_usage[i] == DC_TANK_USAGE_SIDEMOUNT;
	std::vector<int> guess = guess_tank_gasmixes(trace.samples, sidemount, ngases);
	if (apply_tank_gas_guesses(tank_gasmix, guess, tank_usage, ngases))
		add_extra_data(&dive->dcs[0], "Tank gas mixes", "guessed by Subsurface");
}

/**
 * @brief parse_gasmixes matches gas mixes with cylinders
 * This function retrieves all tanks and gas mixes reported by libdivecomputer
 * and attempts to match them. The matching logic assigns the mixes to the
 * tanks in a 1:1 ordering.
 * If there are more gas mixes than tanks, additional tanks are created.
 * If there are fewer gas mixes than tanks, the remaining tanks are assigned to
 * the gas mix with the lowest (deepest) MOD.
 * If the dive computer links tanks to other gas mixes, the tanks get their linked
 * gas mixes instead, see match_tanks_to_gasmixes().
 * On open circuit dives, if the user has asked for it in the preferences, the gas
 * mixes of the tanks the dive computer doesn't link are guessed first, see
 * guess_unlinked_tank_gasmixes().
 * @param devdata The dive computer data.
 * @param dive The dive to which these tanks and gas mixes will be assigned.
 * @param parser The libdivecomputer parser data.
 * @param ngases The number of gas mixes to process.
 * @return DC_STATUS_SUCCESS on success, otherwise an error code.
 */
static dc_status_t parse_gasmixes(device_data_t *devdata, struct dive *dive, dc_parser_t *parser, unsigned int ngases)
{
	static bool shown_warning = false;
	unsigned int i;
	dc_status_t rc;

	unsigned int ntanks = 0;
	rc = dc_parser_get_field(parser, DC_FIELD_TANK_COUNT, 0, &ntanks);
	if (rc != DC_STATUS_SUCCESS)
		ntanks = 0;

	// AI-generated (Claude)
	// The gas mix each tank is linked to, if the dive computer says
	std::vector<int> tank_gasmix(ntanks, -1);
	std::vector<dc_tank_usage_t> tank_usage(ntanks, DC_TANK_USAGE_NONE);
	for (i = 0; i < ntanks; i++) {
		dc_tank_t tank = { 0 };
		tank.gasmix = DC_GASMIX_UNKNOWN;
		if (dc_parser_get_field(parser, DC_FIELD_TANK, i, &tank) != DC_STATUS_SUCCESS)
			continue;
		tank_usage[i] = tank.usage;
		if (tank.gasmix == DC_GASMIX_UNKNOWN)
			continue;
		if (tank.gasmix < ngases) {
			tank_gasmix[i] = (int)tank.gasmix;
		} else if (tank.gasmix != i) {
			report_error("gasmix %u for tank %u doesn't exist", tank.gasmix, i);
		}
	}
	// If the user asks for it, guess the gas mixes of the other tanks
	if (prefs.guess_tank_gasmixes && dive->dcs[0].divemode == OC && ngases > 0 &&
	    std::find(tank_gasmix.begin(), tank_gasmix.end(), -1) != tank_gasmix.end())
		guess_unlinked_tank_gasmixes(dive, parser, tank_gasmix, tank_usage, ngases);

	// With links, the numbers of gas mixes and tanks needn't match
	if (!tanks_linked_to_gasmixes(tank_gasmix, ngases)) {
		if (ntanks && ntanks < ngases) {
			shown_warning = true;
			report_error("Warning: different number of gases (%d) and cylinders (%d)", ngases, ntanks);
		} else if (ntanks > ngases) {
			shown_warning = true;
			report_error("Warning: smaller number of gases (%d) than cylinders (%d).", ngases, ntanks);
		}
	}
	bool no_volume = true;
	struct gasmix bottom_gas = { 100_percent, 0_percent }; /* Default to pure O2, or air if there are no mixes defined */
	if (ngases == 0) {
		bottom_gas = gasmix_air;
	}

	// AI-generated (Claude)
	bool linked = tanks_linked_to_gasmixes(tank_gasmix, ngases);
	std::vector<cylinder_source> sources = match_tanks_to_gasmixes(tank_gasmix, ngases);
	std::vector<cylinder_t> cylinders(sources.size());
	std::vector<bool> excluded(sources.size(), false);
	for (size_t c = 0; c < sources.size(); c++) {
		cylinder_t &cyl = cylinders[c];
		const cylinder_source &source = sources[c];
		cyl.cylinder_use = NOT_USED;

		if (source.gasmix >= 0) {
			dc_gasmix_t gasmix = { 0 };
			int o2, he;

			rc = dc_parser_get_field(parser, DC_FIELD_GASMIX, source.gasmix, &gasmix);
			if (rc == DC_STATUS_SUCCESS) {
				o2 = lrint(gasmix.oxygen * 1000);
				he = lrint(gasmix.helium * 1000);

				/* Ignore bogus data - libdivecomputer does some crazy stuff */
				if (o2 + he <= O2_IN_AIR || o2 > 1000) {
					if (!shown_warning) {
						shown_warning = true;
						report_error("unlikely dive gas data from libdivecomputer: o2 = %.3f he = %.3f", gasmix.oxygen, gasmix.helium);
					}
					o2 = 0;
				}
				if (he < 0 || o2 + he > 1000) {
					if (!shown_warning) {
						shown_warning = true;
						report_error("unlikely dive gas data from libdivecomputer: o2 = %.3f he = %.3f", gasmix.oxygen, gasmix.helium);
					}
					he = 0;
				}
				cyl.gasmix.o2.permille = o2;
				cyl.gasmix.he.permille = he;
				bottom_gas = get_deeper_gasmix(bottom_gas, cyl.gasmix);

				switch (gasmix.usage) {
				case DC_USAGE_DILUENT:
					cyl.cylinder_use = DILUENT;

					break;
				case DC_USAGE_OXYGEN:
					cyl.cylinder_use = OXYGEN;

					break;
				case DC_USAGE_OPEN_CIRCUIT:
					cyl.cylinder_use = OC_GAS;

					break;
				default:
					if (dive->dcs[0].divemode == CCR)
						cyl.cylinder_use = DILUENT;
					else
						cyl.cylinder_use = OC_GAS;

					break;
				}
			}
		}

		if (source.tank >= 0) {
			// A tank without a gas mix gets the bottom gas, once all gas
			// mixes are known, below.
			dc_tank_t tank = { 0 };
			rc = dc_parser_get_field(parser, DC_FIELD_TANK, source.tank, &tank);
			if (rc == DC_STATUS_SUCCESS) {
				excluded[c] = tank.usage == DC_TANK_USAGE_EXCLUDED;
				cyl.type.size.mliter = lrint(tank.volume * 1000);
				cyl.type.workingpressure.mbar = lrint(tank.workpressure * 1000);

				if (tank.type & DC_TANKVOLUME_IMPERIAL) {
					if (devdata->model == "Suunto EON Steel") {
						/* Suunto EON Steele gets this wrong. Badly.
						 * but on the plus side it only supports a few imperial sizes,
						 * so let's try and guess at least the most common ones.
						 * First, the pressures are off by a constant factor. WTF?
						 * Then we can round the wet sizes so we get to multiples of 10
						 * for cuft sizes (as that's all that you can enter) */
						cyl.type.workingpressure.mbar = lrint(
							cyl.type.workingpressure.mbar * 206.843 / 206.7 );
						char name_buffer[17];
						int rounded_size = lrint(ml_to_cuft(cyl.gas_volume(
							cyl.type.workingpressure).mliter));
						rounded_size = (int)((rounded_size + 5) / 10) * 10;
						switch (cyl.type.workingpressure.mbar) {
						case 206843:
							snprintf(name_buffer, sizeof(name_buffer), "AL%d", rounded_size);
							break;
						case 234422: /* this is wrong - HP tanks tend to be 3440, but Suunto only allows 3400 */
							snprintf(name_buffer, sizeof(name_buffer), "HP%d", rounded_size);
							break;
						case 179263:
							snprintf(name_buffer, sizeof(name_buffer), "LP+%d", rounded_size);
							break;
						case 165474:
							snprintf(name_buffer, sizeof(name_buffer), "LP%d", rounded_size);
							break;
						default:
							snprintf(name_buffer, sizeof(name_buffer), "%d cuft", rounded_size);
							break;
						}
						cyl.type.description = name_buffer;
						cyl.type.size.mliter = lrint(cuft_to_l(rounded_size) * 1000 /
											mbar_to_atm(cyl.type.workingpressure.mbar));
					}
				}
				cyl.cylinder_use = cylinder_use_from_tank_usage(cyl.cylinder_use, tank.usage,
								dive->dcs[0].divemode, ngases, ntanks);
			}
			if (!nearly_0(tank.volume))
				no_volume = false;

			// this new API also gives us the beginning and end pressure for the tank
			// normally 0 is not a valid pressure, but for some Uwatec dive computers we
			// don't get the actual start and end pressure, but instead a start pressure
			// that matches the consumption and an end pressure of always 0
			// In order to make this work, we arbitrary shift this up by 30bar so the
			// rest of the code treats this as if they were valid values
			if (!nearly_0(tank.beginpressure)) {
				if (!nearly_0(tank.endpressure)) {
					cyl.start.mbar = lrint(tank.beginpressure * 1000);
					cyl.end.mbar = lrint(tank.endpressure * 1000);
				} else if (devdata->vendor == "Uwatec") {
					cyl.start.mbar = lrint(tank.beginpressure * 1000 + 30000);
					cyl.end = 30_bar;
				}
			}
		}
		if (no_volume) {
			/* for the first tank, if there is no tanksize available from the
			 * dive computer, fill in the default tank information (if set) */
			fill_default_cylinder(dive, &cyl);
		}
		// AI-generated (Claude)
		// libdivecomputer does not supply switch depths. Apply the deco pO2
		// depth after default-cylinder metadata, which may have set a bottom MOD.
		cyl.depth = calculate_deco_switch_depth(dive, cyl.gasmix);
		/* whatever happens, make sure there is a name for the cylinder */
		if (cyl.type.description.empty())
			cyl.type.description = translate("gettextFromC", "unknown");
	}
	// AI-generated (Claude)
	// The tanks without a gas mix get the bottom gas. If the dive computer links
	// other tanks to gas mixes, such a tank is one whose gas mix it doesn't know,
	// rather than one more tank than gas mixes, so on open circuit it counts as
	// used, unless the dive computer excludes it.
	std::vector<bool> used(sources.size());
	for (size_t c = 0; c < sources.size(); c++) {
		cylinder_t &cyl = cylinders[c];
		if (sources[c].gasmix < 0 && sources[c].tank >= 0) {
			cyl.gasmix = bottom_gas;
			cyl.depth = calculate_deco_switch_depth(dive, cyl.gasmix);
			if (linked && cyl.cylinder_use == NOT_USED && !excluded[c] && dive->dcs[0].divemode == OC)
				cyl.cylinder_use = OC_GAS;
		}
		used[c] = cyl.cylinder_use != NOT_USED;
	}
	gas_cylinder = gasmix_cylinders(sources, ngases, used);
	dive->cylinders.assign(std::make_move_iterator(cylinders.begin()), std::make_move_iterator(cylinders.end()));
	return DC_STATUS_SUCCESS;
}

/* we mark these for translation here, but we store the untranslated strings
 * and only translate them when they are displayed on screen */
static const char *get_event_name(int type)
{
	switch (type) {
	case SAMPLE_EVENT_NONE:			return QT_TRANSLATE_NOOP("gettextFromC", "none");
	case SAMPLE_EVENT_DECOSTOP:		return QT_TRANSLATE_NOOP("gettextFromC", "deco stop");
	case SAMPLE_EVENT_RBT:			return QT_TRANSLATE_NOOP("gettextFromC", "rbt");
	case SAMPLE_EVENT_ASCENT:		return QT_TRANSLATE_NOOP("gettextFromC", "ascent");
	case SAMPLE_EVENT_CEILING:		return QT_TRANSLATE_NOOP("gettextFromC", "ceiling");
	case SAMPLE_EVENT_WORKLOAD:		return QT_TRANSLATE_NOOP("gettextFromC", "workload");
	case SAMPLE_EVENT_TRANSMITTER:		return QT_TRANSLATE_NOOP("gettextFromC", "transmitter");
	case SAMPLE_EVENT_VIOLATION:		return QT_TRANSLATE_NOOP("gettextFromC", "violation");
	case SAMPLE_EVENT_BOOKMARK:		return QT_TRANSLATE_NOOP("gettextFromC", "bookmark");
	case SAMPLE_EVENT_SURFACE:		return QT_TRANSLATE_NOOP("gettextFromC", "surface");
	case SAMPLE_EVENT_SAFETYSTOP:		return QT_TRANSLATE_NOOP("gettextFromC", "safety stop");
	case SAMPLE_EVENT_GASCHANGE:		return QT_TRANSLATE_NOOP("gettextFromC", "gaschange");
	case SAMPLE_EVENT_SAFETYSTOP_VOLUNTARY:	return QT_TRANSLATE_NOOP("gettextFromC", "safety stop (voluntary)");
	case SAMPLE_EVENT_SAFETYSTOP_MANDATORY:	return QT_TRANSLATE_NOOP("gettextFromC", "safety stop (mandatory)");
	case SAMPLE_EVENT_DEEPSTOP:		return QT_TRANSLATE_NOOP("gettextFromC", "deepstop");
	case SAMPLE_EVENT_CEILING_SAFETYSTOP:	return QT_TRANSLATE_NOOP("gettextFromC", "ceiling (safety stop)");
	// The third argument to QT_TRANSLATE_NOOP3 is a comment for translators:
	// "event showing dive is below deco floor and adding deco time"
	case SAMPLE_EVENT_FLOOR:		return QT_TRANSLATE_NOOP("gettextFromC", "below floor");
	case SAMPLE_EVENT_DIVETIME:		return QT_TRANSLATE_NOOP("gettextFromC", "divetime");
	case SAMPLE_EVENT_MAXDEPTH:		return QT_TRANSLATE_NOOP("gettextFromC", "maxdepth");
	case SAMPLE_EVENT_OLF:			return QT_TRANSLATE_NOOP("gettextFromC", "OLF");
	case SAMPLE_EVENT_PO2:			return QT_TRANSLATE_NOOP("gettextFromC", "pO₂");
	case SAMPLE_EVENT_AIRTIME:		return QT_TRANSLATE_NOOP("gettextFromC", "airtime");
	case SAMPLE_EVENT_RGBM:			return QT_TRANSLATE_NOOP("gettextFromC", "rgbm");
	case SAMPLE_EVENT_HEADING:		return QT_TRANSLATE_NOOP("gettextFromC", "heading");
	case SAMPLE_EVENT_TISSUELEVEL:		return QT_TRANSLATE_NOOP("gettextFromC", "tissue level warning");
	case SAMPLE_EVENT_GASCHANGE2:		return QT_TRANSLATE_NOOP("gettextFromC", "gaschange");
	default:				return nullptr;
	}
}

// AI-generated (Claude)
/**
 * @brief handle_event adds an event that libdivecomputer reports to a dive computer
 * A gas change event refers to a gas mix index, which is mapped to its cylinder.
 * @param dc The dive computer.
 * @param sample The sample the event belongs to.
 * @param value The event from libdivecomputer.
 */
static void handle_event(struct divecomputer *dc, const struct sample &sample, dc_sample_value_t value)
{
	int type, time;
	struct event *ev;
	const char *name;

	/*
	 * Other evens might be more interesting, but for now we just print them out.
	 */
	type = value.event.type;
	name = get_event_name(type);
	if (!name)
		name = QT_TRANSLATE_NOOP("gettextFromC", "invalid event number");
#ifdef SAMPLE_EVENT_STRING
	if (type == SAMPLE_EVENT_STRING)
		name = value.event.name;
#endif

	time = value.event.time;
	time += sample.time.seconds;

	ev = add_event(dc, time, type, value.event.flags, value.event.value, name);
	if (ev->is_gaschange() && ev->gas.index >= 0) {
		// AI-generated (Claude)
		// The event has the gas mix index, which needn't be the cylinder index
		if ((size_t)ev->gas.index < gas_cylinder.size() && gas_cylinder[ev->gas.index] >= 0)
			ev->gas.index = gas_cylinder[ev->gas.index];
		current_gas_index = ev->gas.index;
	}
}

// AI-generated (Claude)
/**
 * @brief handle_gasmix adds a gas change to a dive computer
 * @param dc The dive computer.
 * @param sample The sample at which the gas changes.
 * @param idx The index of the new gas mix, as libdivecomputer reports it, which
 * is mapped to the cylinder with that gas mix.
 */
static void handle_gasmix(struct divecomputer *dc, const struct sample &sample, int idx)
{
	/* TODO: Verify that index is not higher than the number of cylinders */
	if (idx < 0)
		return;
	// AI-generated (Claude)
	// libdivecomputer reports the gas mix index, which needn't be the cylinder index
	if ((size_t)idx < gas_cylinder.size() && gas_cylinder[idx] >= 0)
		idx = gas_cylinder[idx];
	add_event(dc, sample.time.seconds, SAMPLE_EVENT_GASCHANGE2, idx+1, 0, "gaschange");
	current_gas_index = idx;
}

void
sample_cb(dc_sample_type_t type, const dc_sample_value_t *pvalue, void *userdata)
{
	struct divecomputer *dc = (divecomputer *)userdata;
	dc_sample_value_t value = *pvalue;

	/*
	 * DC_SAMPLE_TIME is special: it creates a new sample.
	 * Other types fill in an existing sample.
	 */
	if (type == DC_SAMPLE_TIME) {
		// Create a new sample.
		// Mark depth as negative
		struct sample *sample = prepare_sample(dc);
		sample->time.seconds = value.time / 1000;
		sample->depth.mm = -1;
		// The current sample gets some sticky values
		// that may have been around from before, these
		// values will be overwritten by new data if available
		sample->in_deco = in_deco;
		sample->ndl.seconds = ndl;
		sample->stoptime.seconds = stoptime;
		sample->stopdepth.mm = stopdepth;
		sample->setpoint.mbar = po2;
		sample->cns = cns;
		sample->heartbeat = heartbeat;
		sample->bearing.degrees = bearing;
		// AI-generated (Claude)
		// A record without a depth, e.g. one for an event between two
		// regular samples, usually doesn't report a TTS or RBT, so it
		// keeps those of the sample before it instead of showing a false
		// zero. A value the record reports itself, also a zero, replaces
		// them. A depth makes it a regular sample, which shows only its
		// own values (see DC_SAMPLE_DEPTH).
		if (dc->samples.size() >= 2) {
			const struct sample &prev = dc->samples[dc->samples.size() - 2];
			sample->tts = prev.tts;
			sample->rbt = prev.rbt;
		}
		sample_got_tts = sample_got_rbt = false;
		return;
	}

	if (dc->samples.empty())
		prepare_sample(dc);
	struct sample &sample = dc->samples.back();

	switch (type) {
	case DC_SAMPLE_DEPTH:
		sample.depth.mm = lrint(value.depth * 1000);
		// AI-generated (Claude)
		// A regular sample keeps no TTS or RBT from the sample before it:
		// without a value of its own, it has none
		if (!sample_got_tts)
			sample.tts.seconds = 0;
		if (!sample_got_rbt)
			sample.rbt.seconds = 0;
		break;
	case DC_SAMPLE_PRESSURE:
		add_sample_pressure(&sample, value.pressure.tank, lrint(value.pressure.value * 1000));
		break;
	case DC_SAMPLE_GASMIX:
		handle_gasmix(dc, sample, value.gasmix);
		break;
	case DC_SAMPLE_TEMPERATURE:
		sample.temperature.mkelvin = C_to_mkelvin(value.temperature);
		break;
	case DC_SAMPLE_EVENT:
		handle_event(dc, sample, value);
		break;
	case DC_SAMPLE_RBT:
		// AI-generated (Claude)
		// libdivecomputer reports the remaining bottom time in minutes for
		// every dive computer, the Suunto EON Steel family included
		sample.rbt.seconds = value.rbt * 60;
		sample_got_rbt = true;
		break;
#ifdef DC_SAMPLE_TTS
	case DC_SAMPLE_TTS:
		sample.tts.seconds = value.time;
		sample_got_tts = true;
		break;
#endif
#ifdef DC_SAMPLE_LOCATION
	case DC_SAMPLE_LOCATION:
		// AI-generated (Claude)
		if (!got_first_location) {
			first_location = value.location;
			got_first_location = true;
		}
		last_location = value.location;
		got_last_location = true;
		break;
#endif
	case DC_SAMPLE_HEARTBEAT:
		sample.heartbeat = heartbeat = value.heartbeat;
		break;
	case DC_SAMPLE_BEARING:
		sample.bearing.degrees = bearing = value.bearing;
		break;
#ifdef DEBUG_DC_VENDOR
	case DC_SAMPLE_VENDOR:
		printf("   <vendor time='%u:%02u' type=\"%u\" size=\"%u\">", FRACTION_TUPLE(sample.time.seconds, 60),
		       value.vendor.type, value.vendor.size);
		for (int i = 0; i < value.vendor.size; ++i)
			printf("%02X", ((unsigned char *)value.vendor.data)[i]);
		printf("</vendor>\n");
		break;
#endif
	case DC_SAMPLE_SETPOINT:
		/* for us a setpoint means constant pO2 from here */
		sample.setpoint.mbar = po2 = lrint(value.setpoint * 1000);
		break;
	case DC_SAMPLE_PPO2: {
		unsigned int sensor_id = value.ppo2.sensor;
		if (sensor_id == DC_SENSOR_NONE) {
			sample.o2sensor[DC_REPORTED_PPO2].mbar = lrint(value.ppo2.value * 1000);
		} else if (sensor_id >= MAX_O2_SENSORS) {
			report_error("%d is more o2 sensors than we can handle", sensor_id + 1);

			break;
		} else {
			sample.o2sensor[sensor_id].mbar = lrint(value.ppo2.value * 1000);

			// Set the amount of detected o2 sensors
			if (sensor_id + 1 > dc->no_o2sensors)
				dc->no_o2sensors = sensor_id + 1;
		}
		break;
	}
	case DC_SAMPLE_CNS:
		sample.cns = cns = lrint(value.cns * 100);
		break;
	case DC_SAMPLE_DECO:
		if (value.deco.type == DC_DECO_NDL) {
			sample.ndl.seconds = ndl = value.deco.time;
			sample.stopdepth.mm = stopdepth = lrint(value.deco.depth * 1000.0);
			sample.in_deco = in_deco = false;
			// AI-generated (Claude)
			// a valid NDL means there is no stop, so don't carry the
			// duration of the last deco stop into the following samples
			sample.stoptime.seconds = stoptime = 0;
		} else if (value.deco.type == DC_DECO_DECOSTOP ||
			   value.deco.type == DC_DECO_DEEPSTOP) {
			sample.stopdepth.mm = stopdepth = lrint(value.deco.depth * 1000.0);
			sample.stoptime.seconds = stoptime = value.deco.time;
			sample.in_deco = in_deco = stopdepth > 0;
			ndl = 0;
		} else if (value.deco.type == DC_DECO_SAFETYSTOP) {
			sample.in_deco = in_deco = false;
			sample.stopdepth.mm = stopdepth = lrint(value.deco.depth * 1000.0);
			sample.stoptime.seconds = stoptime = value.deco.time;
		}
		if (value.deco.tts) {
			sample.tts.seconds = value.deco.tts;
			sample_got_tts = true;
		}

		break;
	default:
		break;
	}
}

static void dev_info(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	progress_bar_text = vformat_string_std(fmt, ap);
	va_end(ap);
	if (verbose)
		INFO("dev_info: %s", progress_bar_text.c_str());

	if (progress_callback)
		(*progress_callback)(progress_bar_text);
}

static int import_dive_number = 0;

static void download_error(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	std::string buffer = vformat_string_std(fmt, ap);
	va_end(ap);
	report_error("Dive %d: %s", import_dive_number, buffer.c_str());
}

static dc_status_t parse_samples(device_data_t *, struct divecomputer *dc, dc_parser_t *parser)
{
	// Parse the sample data.
	return dc_parser_samples_foreach(parser, sample_cb, dc);
}

static int might_be_same_dc(const struct divecomputer &a, const struct divecomputer &b)
{
	if (a.model.empty() || b.model.empty())
		return 1;
	if (strcasecmp(a.model.c_str(), b.model.c_str()))
		return 0;
	if (!a.deviceid || !b.deviceid)
		return 1;
	return a.deviceid == b.deviceid;
}

// AI-generated (Claude): return the matching dive computer, not just a flag,
// so that the caller can see which deviceid / diveid the existing dive uses.
static const struct divecomputer *match_one_dive(const struct divecomputer &a, const struct dive &dive)
{
	/*
	 * Walk the existing dive computer data,
	 * see if we have a match (or an anti-match:
	 * the same dive computer but a different
	 * dive ID).
	 */
	for (auto &b: dive.dcs) {
		if (match_one_dc(a, b) > 0)
			return &b;
	}

	/* Ok, no exact dive computer match. Does the date match? */
	for (auto &b: dive.dcs) {
		if (a.when == b.when && might_be_same_dc(a, b))
			return &b;
	}

	return nullptr;
}

/*
 * Check if this dive already existed before the import.
 * Returns the matching dive computer of the existing dive, or nullptr.
 */
static const struct divecomputer *find_dive(const struct divecomputer &match)
{
	for (auto it = divelog.dives.rbegin(); it != divelog.dives.rend(); ++it) {
		if (const struct divecomputer *dc = match_one_dive(match, **it))
			return dc;
	}
	return nullptr;
}

/*
 * The dive ID for libdivecomputer dives is the first word of the
 * SHA1 of the fingerprint, if it exists.
 *
 * NOTE! This is byte-order dependent, and I don't care.
 */
static uint32_t calculate_diveid(const unsigned char *fingerprint, unsigned int fsize)
{
	if (!fingerprint || !fsize)
		return 0;

	return SHA1_uint32(fingerprint, fsize);
}

uint32_t calculate_string_hash(const char *str)
{
	return calculate_diveid((const unsigned char *)str, strlen(str));
}

static void parse_string_field(device_data_t *devdata, struct dive *dive, dc_field_string_t *str, bool got_location)
{
	// Our dive ID is the string hash of the "Dive ID" string
	if (!strcmp(str->desc, "Dive ID")) {
		if (!dive->dcs[0].diveid)
			dive->dcs[0].diveid = calculate_string_hash(str->value);
		return;
	}

	// This will pick up serial number and firmware data
	add_extra_data(&dive->dcs[0], str->desc, str->value);

	/* GPS data? */
	if (!got_location && !strncmp(str->desc, "GPS", 3)) {
		char *line = (char *)str->value;
		location_t location;

		/* Do we already have a divesite? */
		if (dive->dive_site) {
			/*
			 * "GPS1" always takes precedence, anything else
			 * we'll just pick the first "GPS*" that matches.
			 */
			if (strcmp(str->desc, "GPS1") != 0)
				return;
		}
		parse_location(line, &location);

		if (location.lat.udeg && location.lon.udeg) {
			unregister_dive_from_dive_site(dive);
			devdata->log->sites.create(std::string(str->value), location)->add_dive(dive);
		}
	}
}

static dc_status_t libdc_header_parser(dc_parser_t *parser, device_data_t *devdata, struct dive *dive)
{
	dc_status_t rc = static_cast<dc_status_t>(0);
	dc_datetime_t dt = { 0 };
	struct tm tm;

	rc = dc_parser_get_datetime(parser, &dt);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error parsing the datetime"));
		return rc;
	}

	// Our deviceid is the hash of the serial number
	dive->dcs[0].deviceid = 0;

	if (rc == DC_STATUS_SUCCESS) {
		tm.tm_year = dt.year;
		tm.tm_mon = dt.month - 1;
		tm.tm_mday = dt.day;
		tm.tm_hour = dt.hour;
		tm.tm_min = dt.minute;
		tm.tm_sec = dt.second;
		dive->when = dive->dcs[0].when = utc_mktime(&tm);

		if (dt.timezone != DC_TIMEZONE_NONE) {
			std::string timezone_offset = format_string_std("%+d", dt.timezone);
			add_extra_data(&dive->dcs[0], STRING_KEY_TIMEZONE_OFFSET, timezone_offset);
		}
	}

	// Parse the divetime.
	std::string date_string = get_dive_date_c_string(dive->when);
	dev_info(translate("gettextFromC", "Dive %d: %s"), import_dive_number, date_string.c_str());

	unsigned int divetime = 0;
	rc = dc_parser_get_field(parser, DC_FIELD_DIVETIME, 0, &divetime);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error parsing the divetime"));
		return rc;
	}
	if (rc == DC_STATUS_SUCCESS)
		dive->dcs[0].duration.seconds = divetime;

	// Parse the maxdepth.
	double maxdepth = 0.0;
	rc = dc_parser_get_field(parser, DC_FIELD_MAXDEPTH, 0, &maxdepth);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error parsing the maxdepth"));
		return rc;
	}
	if (rc == DC_STATUS_SUCCESS)
		dive->dcs[0].maxdepth.mm = lrint(maxdepth * 1000);

	// Parse temperatures
	double temperature;
	dc_field_type_t temp_fields[] = {DC_FIELD_TEMPERATURE_SURFACE,
					 DC_FIELD_TEMPERATURE_MAXIMUM,
					 DC_FIELD_TEMPERATURE_MINIMUM};
	for (int i = 0; i < 3; i++) {
		rc = dc_parser_get_field(parser, temp_fields[i], 0, &temperature);
		if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
			download_error(translate("gettextFromC", "Error parsing temperature"));
			return rc;
		}
		if (rc == DC_STATUS_SUCCESS)
			switch(i) {
			case 0:
				dive->dcs[0].airtemp.mkelvin = C_to_mkelvin(temperature);
				break;
			case 1: // we don't distinguish min and max water temp here, so take min if given, max otherwise
			case 2:
				dive->dcs[0].watertemp.mkelvin = C_to_mkelvin(temperature);
				break;
			}
	}

	// Parse the gas mixes.
	unsigned int ngases = 0;
	rc = dc_parser_get_field(parser, DC_FIELD_GASMIX_COUNT, 0, &ngases);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error parsing the gas mix count"));
		return rc;
	}

	// Check if the libdivecomputer version already supports salinity & atmospheric
	dc_salinity_t salinity = {
		.type = DC_WATER_SALT,
		.density = SEAWATER_SALINITY / 10.0
	};
	rc = dc_parser_get_field(parser, DC_FIELD_SALINITY, 0, &salinity);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error obtaining water salinity"));
		return rc;
	}
	if (rc == DC_STATUS_SUCCESS) {
		dive->dcs[0].salinity = lrint(salinity.density * 10.0);
		if (dive->dcs[0].salinity == 0) {
			// sometimes libdivecomputer gives us density values, sometimes just
			// a water type and a density of zero; let's make this work as best as we can
			switch (salinity.type) {
			case DC_WATER_FRESH:
				dive->dcs[0].salinity = FRESHWATER_SALINITY;
				break;
			default:
				dive->dcs[0].salinity = SEAWATER_SALINITY;
				break;
			}
		}
	}

	double surface_pressure = 0;
	rc = dc_parser_get_field(parser, DC_FIELD_ATMOSPHERIC, 0, &surface_pressure);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error obtaining surface pressure"));
		return rc;
	}
	if (rc == DC_STATUS_SUCCESS)
		dive->dcs[0].surface_pressure.mbar = lrint(surface_pressure * 1000.0);

	// AI-generated (Claude)
	// Collect DC_FIELD_LOCATION as a fallback for when no per-sample GPS fixes are available.
	// The per-sample fixes are populated by parse_samples() which runs after libdc_header_parser();
	// dive-site assignment and "Start location" extra-data are therefore finalised in dive_cb()
	// after parse_samples() returns.  Store the field result in a file-scope static so dive_cb()
	// can access it alongside got_first_location / got_last_location.
	rc = dc_parser_get_field(parser, DC_FIELD_LOCATION, 0, &field_location);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error obtaining location"));
		return rc;
	}
	bool got_location = false;
	if (rc == DC_STATUS_SUCCESS) {
		got_field_location = true;

		// Assign the dive site from the field-level fix now so that parse_string_field()
		// below (which checks got_location to avoid overwriting) behaves correctly.
		// dive_cb() will override this with per-sample fixes if available.
		location_t location;
		location.lat.udeg = lrint(field_location.latitude * 1000000);
		location.lon.udeg = lrint(field_location.longitude * 1000000);

		char location_string[64];
		snprintf(location_string, sizeof(location_string), "%.6f, %.6f",
			 location.lat.udeg / 1000000.0, location.lon.udeg / 1000000.0);

		unregister_dive_from_dive_site(dive);
		devdata->log->sites.create(location_string, location)->add_dive(dive);

		// "Start location" extra-data is added later in dive_cb() once we know
		// whether per-sample fixes override this.
		got_location = true;
	}

	// The dive parsing may give us more device information
	int idx;
	for (idx = 0; idx < 100; idx++) {
		dc_field_string_t str = { NULL };
		rc = dc_parser_get_field(parser, DC_FIELD_STRING, idx, &str);
		if (rc != DC_STATUS_SUCCESS)
			break;
		if (!str.desc || !str.value)
			break;
		parse_string_field(devdata, dive, &str, got_location);
		free((void *)str.value); // libdc gives us copies of the value-string.
	}

	dc_divemode_t divemode;
	rc = dc_parser_get_field(parser, DC_FIELD_DIVEMODE, 0, &divemode);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error obtaining dive mode"));
		return rc;
	}
	if (rc == DC_STATUS_SUCCESS)
		switch(divemode) {
		case DC_DIVEMODE_FREEDIVE:
			dive->dcs[0].divemode = FREEDIVE;
			break;
		case DC_DIVEMODE_GAUGE:
		case DC_DIVEMODE_OC: /* Open circuit */
			dive->dcs[0].divemode = OC;
			break;
		case DC_DIVEMODE_CCR:  /* Closed circuit rebreather*/
			dive->dcs[0].divemode = CCR;
			break;
		case DC_DIVEMODE_SCR:  /* Semi-closed circuit rebreather */
			dive->dcs[0].divemode = PSCR;
			break;
		}

	rc = parse_gasmixes(devdata, dive, parser, ngases);
	if (rc != DC_STATUS_SUCCESS && rc != DC_STATUS_UNSUPPORTED) {
		download_error(translate("gettextFromC", "Error parsing the gas mix"));
		return rc;
	}

	return DC_STATUS_SUCCESS;
}

// AI-generated (Claude)
/**
 * @brief libdc_fixup_cylinder_pressures adjusts the start and end pressures from
 * libdivecomputer of the cylinders that have pressure samples
 * A stage cylinder whose valve stays closed until the gas switch first reads the
 * pressure left in its regulator, which can be far below the cylinder pressure.
 * So if, deeper than the surface threshold, the second highest pressure sample of
 * a cylinder is more than 10 bar above its first one, that becomes the start
 * pressure. The second highest sample, so that a single bad reading doesn't count.
 * The pressure graph still starts at the first sample, but the gas use and SAC rate
 * of the cylinder are worked out from this start pressure.
 * If clear_backend_pressures is set, the end pressure, and any start pressure that
 * isn't adjusted, are cleared. libdivecomputer gives the first and last pressure
 * samples, but Subsurface then uses the first and last samples deeper than the
 * surface threshold, which gives more accurate SAC calculations by excluding
 * breathing at the surface before and after the dive.
 * The importers of other logbook software that call libdc_buffer_parser() fill in
 * cylinder pressures from their own data where libdivecomputer gave none, so they
 * don't clear them. Then the end pressure stays the one from libdivecomputer, and
 * a start pressure from libdivecomputer is only raised, never lowered, as it may
 * come from the dive computer's own record rather than from the samples.
 * As elsewhere in the importer, the sensor index of a pressure sample is taken
 * to be the cylinder index.
 * @param dive The dive, with its cylinders and the samples of its first dive computer.
 * @param clear_backend_pressures Whether to clear the start and end pressures of a
 * cylinder with pressure samples, when its start pressure isn't adjusted.
 */
void libdc_fixup_cylinder_pressures(struct dive *dive, bool clear_backend_pressures)
{
	static constexpr int closed_valve_margin = 10000; // mbar
	const auto &samples = dive->dcs[0].samples;

	for (size_t i = 0; i < dive->cylinders.size(); i++) {
		cylinder_t &cyl = dive->cylinders[i];
		bool has_pressure_samples = false;
		int first_pressure = 0, highest_pressure = 0, second_highest_pressure = 0;
		for (const struct sample &s: samples) {
			for (int j = 0; j < MAX_SENSORS; j++) {
				if (s.sensor[j] != (int)i || s.pressure[j].mbar <= 0)
					continue;
				has_pressure_samples = true;
				if (s.depth.mm < SURFACE_THRESHOLD)
					continue;
				int pressure = s.pressure[j].mbar;
				if (!first_pressure)
					first_pressure = pressure;
				if (pressure > highest_pressure) {
					second_highest_pressure = highest_pressure;
					highest_pressure = pressure;
				} else if (pressure > second_highest_pressure) {
					second_highest_pressure = pressure;
				}
			}
		}
		if (!has_pressure_samples)
			continue;
		if (first_pressure && second_highest_pressure > first_pressure + closed_valve_margin) {
			if (clear_backend_pressures || cyl.start.mbar < second_highest_pressure)
				cyl.start = pressure_t { .mbar = second_highest_pressure };
			if (clear_backend_pressures)
				cyl.end = 0_bar;
		} else if (clear_backend_pressures) {
			cyl.start = 0_bar;
			cyl.end = 0_bar;
		}
	}
}

/**
 * @brief dive_cb adds a dive downloaded from a dive computer to the dive log
 * This is the callback of libdivecomputer's dc_device_foreach().
 * @return true if we want dc_device_foreach() to continue, false otherwise.
 */
static int dive_cb(const unsigned char *data, unsigned int size,
		   const unsigned char *fingerprint, unsigned int fsize,
		   void *userdata)
{
	dc_status_t rc;
	dc_parser_t *parser = NULL;
	device_data_t *devdata = (device_data_t *)userdata;

	/* reset static data, that is only valid per dive */
	stoptime = stopdepth = po2 = cns = heartbeat = 0;
	ndl = bearing = -1;
	in_deco = false;
	current_gas_index = -1;
	gas_cylinder.clear();
#ifdef DC_SAMPLE_LOCATION
	got_first_location = false;
	got_last_location = false;
	memset(&first_location, 0, sizeof(first_location));
	memset(&last_location, 0, sizeof(last_location));
#endif
	got_field_location = false;
	memset(&field_location, 0, sizeof(field_location));

	import_dive_number++;

	rc = dc_parser_new(&parser, devdata->device, data, size);
	if (rc != DC_STATUS_SUCCESS) {
		download_error(translate("gettextFromC", "Unable to create parser for %s %s: %d"), devdata->vendor.c_str(), devdata->product.c_str(), errmsg(rc));
		return true;
	}

	auto dive = std::make_unique<struct dive>();
	// AI-generated (Claude): declared here so that the goto below does not skip them
	bool fingerprinted_this_dive = false;
	const struct divecomputer *existing = nullptr;

	// Fill in basic fields
	dive->dcs[0].model = devdata->model;
	dive->dcs[0].diveid = calculate_diveid(fingerprint, fsize);

	// Parse the dive's header data
	rc = libdc_header_parser (parser, devdata, dive.get());
	if (rc != DC_STATUS_SUCCESS) {
		download_error(translate("getextFromC", "Error parsing the header: %s"), errmsg(rc));
		goto error_exit;
	}

	// Initialize the sample data.
	rc = parse_samples(devdata, &dive->dcs[0], parser);
	if (rc != DC_STATUS_SUCCESS) {
		download_error(translate("gettextFromC", "Error parsing the samples: %s"), errmsg(rc));
		goto error_exit;
	}

	// Finalise GPS location data now that per-sample fixes from parse_samples() are available.
	// Per-sample fixes (DC_SAMPLE_LOCATION) take priority over DC_FIELD_LOCATION for the dive site
	// and "Start location". "End location" is always from the last per-sample fix.
#ifdef DC_SAMPLE_LOCATION
	if (got_first_location) {
		location_t entry_location;
		entry_location.lat.udeg = lrint(first_location.latitude * 1000000);
		entry_location.lon.udeg = lrint(first_location.longitude * 1000000);

		char start_string[64];
		snprintf(start_string, sizeof(start_string), "%.6f, %.6f",
			 entry_location.lat.udeg / 1000000.0, entry_location.lon.udeg / 1000000.0);

		// Per-sample entry fix overrides any DC_FIELD_LOCATION dive-site assignment.
		unregister_dive_from_dive_site(dive.get());
		devdata->log->sites.create(start_string, entry_location)->add_dive(dive.get());

		add_extra_data(&dive->dcs[0], "Start location", start_string);
	} else
#endif
	if (got_field_location) {
		// No per-sample fix available: emit "Start location" from the field-level fix.
		location_t location;
		location.lat.udeg = lrint(field_location.latitude * 1000000);
		location.lon.udeg = lrint(field_location.longitude * 1000000);

		char start_string[64];
		snprintf(start_string, sizeof(start_string), "%.6f, %.6f",
			 location.lat.udeg / 1000000.0, location.lon.udeg / 1000000.0);

		add_extra_data(&dive->dcs[0], "Start location", start_string);
	}
#ifdef DC_SAMPLE_LOCATION
	if (got_last_location) {
		location_t exit_location;
		exit_location.lat.udeg = lrint(last_location.latitude * 1000000);
		exit_location.lon.udeg = lrint(last_location.longitude * 1000000);
		char end_string[64];
		snprintf(end_string, sizeof(end_string), "%.6f, %.6f",
			 exit_location.lat.udeg / 1000000.0, exit_location.lon.udeg / 1000000.0);
		add_extra_data(&dive->dcs[0], "End location", end_string);
	}
#endif

	dc_parser_destroy(parser);

	/*
	 * If the dive parser didn't give us serial/firmware as string fields,
	 * fall back to the numeric devinfo values from DC_EVENT_DEVINFO.
	 * These are available for virtually all dive computers.
	 *
	 * AI-generated (Claude): store them as extra data rather than setting the
	 * fields directly. The serial and firmware fields are only saved through
	 * the extra data, and the git loader derives the deviceid from the saved
	 * serial. Without this, the deviceid was lost on reload and the saved
	 * fingerprint never matched a dive, so every download was a full one.
	 */
	if (dive->dcs[0].serial.empty() && devdata->devinfo.serial)
		add_extra_data(&dive->dcs[0], STRING_KEY_SERIAL_NUMBER, std::to_string(devdata->devinfo.serial));
	if (dive->dcs[0].fw_version.empty() && devdata->devinfo.firmware)
		add_extra_data(&dive->dcs[0], STRING_KEY_FIRMWARE_VERSION, std::to_string(devdata->devinfo.firmware));

	/*
	 * Save off fingerprint data.
	 *
	 * NOTE! We do this after parsing the dive fully, so that
	 * we have the final deviceid here.
	 */
	if (fingerprint && fsize && !devdata->fingerprint) {
		devdata->fingerprint = (unsigned char *)calloc(fsize, 1);
		if (devdata->fingerprint) {
			devdata->fsize = fsize;
			devdata->fdeviceid = dive->dcs[0].deviceid;
			devdata->fdiveid = dive->dcs[0].diveid;
			memcpy(devdata->fingerprint, fingerprint, fsize);
			fingerprinted_this_dive = true;
		}
	}

	/* If we already saw this dive, abort. */
	if (!devdata->force_download)
		existing = find_dive(dive->dcs[0]);
	if (existing) {
		/*
		 * AI-generated (Claude): the dive is not imported, so the
		 * fingerprint has to refer to the copy that is already in the
		 * log. Its deviceid can differ from the one just computed, for
		 * example for dives that were downloaded before the serial
		 * number was recorded. Otherwise the fingerprint is rejected on
		 * the next download and everything is downloaded again.
		 */
		if (fingerprinted_this_dive && existing->diveid) {
			devdata->fdeviceid = existing->deviceid;
			devdata->fdiveid = existing->diveid;
		}
		std::string date_string = get_dive_date_c_string(dive->when);
		dev_info(translate("gettextFromC", "Already downloaded dive at %s"), date_string.c_str());
		return false;
	}

	/* Various libdivecomputer interface fixups */
	if (dive->dcs[0].airtemp.mkelvin == 0 && first_temp_is_air && !dive->dcs[0].samples.empty()) {
		dive->dcs[0].airtemp = dive->dcs[0].samples[0].temperature;
		dive->dcs[0].samples[0].temperature = 0_K;
	}

	/* special case for bug in Tecdiving DiveComputer.eu
	 * often the first sample has a water temperature of 0C, followed by the correct
	 * temperature in the next sample */
	if (dive->dcs[0].model == "Tecdiving DiveComputer.eu" && !dive->dcs[0].samples.empty() &&
	    dive->dcs[0].samples[0].temperature.mkelvin == ZERO_C_IN_MKELVIN &&
	    dive->dcs[0].samples[1].temperature.mkelvin > dive->dcs[0].samples[0].temperature.mkelvin)
		dive->dcs[0].samples[0].temperature.mkelvin = dive->dcs[0].samples[1].temperature.mkelvin;

	libdc_fixup_cylinder_pressures(dive.get(), true);

	devdata->log->dives.record_dive(std::move(dive));
	return true;

error_exit:
	dc_parser_destroy(parser);
	return true;
}

#ifndef O_BINARY
  #define O_BINARY 0
#endif
static void do_save_fingerprint(device_data_t *devdata, const char *tmp, const char *final)
{
	int fd, written = -1;

	fd = subsurface_open(tmp, O_WRONLY | O_BINARY | O_CREAT | O_TRUNC, 0666);
	if (fd < 0)
		return;

	if (verbose)
		dev_info("Saving fingerprint for %08x:%08x to '%s'",
			 devdata->fdeviceid, devdata->fdiveid, final);

	/* The fingerprint itself.. */
	written = write(fd, devdata->fingerprint, devdata->fsize);

	/* ..followed by the device ID and dive ID of the fingerprinted dive */
	if (write(fd, &devdata->fdeviceid, 4) != 4 || write(fd, &devdata->fdiveid, 4) != 4)
		written = -1;

	/* I'd like to do fsync() here too, but does Windows support it? */
	if (close(fd) < 0)
		written = -1;

	if (written == (int)devdata->fsize) {
		if (!subsurface_rename(tmp, final))
			return;
	}
	unlink(tmp);
}

static std::string fingerprint_file(device_data_t *devdata)
{
	uint32_t model, serial;

	// Model hash and libdivecomputer 32-bit 'serial number' for the file name
	model = calculate_string_hash(devdata->model.c_str());
	serial = devdata->devinfo.serial;

	return format_string_std("%s/fingerprints/%04x.%u",
		system_default_directory().c_str(),
		model, serial);
}

/*
 * Save the fingerprint after a successful download
 *
 * NOTE! At this point, we have the final device ID for the divecomputer
 * we downloaded from. But that 'deviceid' is actually not useful, because
 * at the point where we want to _load_ this, we only have the libdivecomputer
 * DC_EVENT_DEVINFO state (devdata->devinfo).
 *
 * Now, we do have the devdata->devinfo at save time, but at load time we
 * need to verify not only that it's the proper fingerprint file: we also
 * need to check that we actually have the particular dive that was
 * associated with that fingerprint state.
 *
 * That means that the fingerprint save file needs to include not only the
 * fingerprint data itself, but also enough data to look up a dive unambiguously
 * when loading the fingerprint. And the fingerprint data needs to be looked
 * up using the DC_EVENT_DEVINFO data.
 *
 * End result:
 *
 *   - fingerprint filename depends on the model name and 'devinfo.serial'
 *     so that we can look it up at DC_EVENT_DEVINFO time before the full
 *     info has been parsed.
 *
 *   - the fingerprint file contains the 'diveid' of the fingerprinted dive,
 *     which is just a hash of the fingerprint itself.
 *
 *   - we also save the final 'deviceid' in the fingerprint file, so that
 *     looking up the dive associated with the fingerprint is possible.
 */
static void save_fingerprint(device_data_t *devdata)
{
	// Don't try to save nonexistent fingerprint data
	if (!devdata->fingerprint || !devdata->fdiveid)
		return;

	// Make sure the fingerprints directory exists
	std::string dir = system_default_directory() + "/fingerprints";
	subsurface_mkdir(dir.c_str());

	std::string final = fingerprint_file(devdata);
	std::string tmp = final + ".tmp";

	do_save_fingerprint(devdata, tmp.c_str(), final.c_str());
}

/*
 * The fingerprint cache files contain the actual libdivecomputer
 * fingerprint, followed by 8 bytes of (deviceid,diveid) data.
 *
 * Before we use the fingerprint data, verify that we actually
 * do have that fingerprinted dive.
 */
static void verify_fingerprint(dc_device_t *device, device_data_t *devdata, const unsigned char *buffer, size_t size)
{
	uint32_t diveid, deviceid;

	if (size <= 8)
		return;
	size -= 8;

	/* Get the dive ID from the end of the fingerprint cache file.. */
	memcpy(&deviceid, buffer + size, 4);
	memcpy(&diveid, buffer + size + 4, 4);

	if (verbose)
		dev_info(" ... fingerprinted dive %08x:%08x", deviceid, diveid);
	/* Only use it if we *have* that dive! */
	if (!divelog.dives.has_dive(deviceid, diveid)) {
		if (verbose)
			dev_info(" ... dive not found");
		return;
	}
	dc_device_set_fingerprint(device, buffer, size);
	if (verbose)
		dev_info(" ... fingerprint of size %zu", size);
}

/*
 * Look up the fingerprint from the fingerprint caches, and
 * give it to libdivecomputer to avoid downloading already
 * downloaded dives.
 */
static void lookup_fingerprint(dc_device_t *device, device_data_t *devdata)
{
	if (devdata->force_download)
		return;

	/* first try our in memory data - raw_data is owned by the table, the dc_device_set_fingerprint function copies the data */
	auto [fsize, raw_data] = get_fingerprint_data(fingerprints, calculate_string_hash(devdata->model.c_str()), devdata->devinfo.serial);
	if (fsize) {
		if (verbose)
			dev_info("... found fingerprint in dive table");
		dc_device_set_fingerprint(device, raw_data, fsize);
		return;
	}
	/* now check if we have a fingerprint on disk */
	std::string cachename = fingerprint_file(devdata);
	if (verbose)
		dev_info("Looking for fingerprint in '%s'", cachename.c_str());
	auto [mem, err] = readfile(cachename.c_str());
	if (err > 0) {
		if (verbose)
			dev_info(" ... got %zu bytes", mem.size());
		verify_fingerprint(device, devdata, (unsigned char *)mem.data(), mem.size());
	}
}

static void event_cb(dc_device_t *device, dc_event_type_t event, const void *data, void *userdata)
{
	static unsigned int last = 0;
	const dc_event_progress_t *progress = (dc_event_progress_t *)data;
	const dc_event_devinfo_t *devinfo = (dc_event_devinfo_t *)data;
	const dc_event_clock_t *clock = (dc_event_clock_t *)data;
	const dc_event_vendor_t *vendor = (dc_event_vendor_t *)data;
	device_data_t *devdata = (device_data_t *)userdata;

	switch (event) {
	case DC_EVENT_WAITING:
		dev_info(translate("gettextFromC", "Event: waiting for user action"));
		break;
	case DC_EVENT_PROGRESS:
		/* this seems really dumb... but having no idea what is happening on long
		 * downloads makes people think that the app is hung;
		 * since the progress is in bytes downloaded (usually), simply give updates in 10k increments
		 */
		if (progress->current < last)
			/* this is a new communication with the divecomputer */
			last = progress->current;
		if (progress->current > last + 10240) {
			last = progress->current;
			dev_info(translate("gettextFromC", "read %dkb"), progress->current / 1024);
		}
		if (progress->maximum)
			progress_bar_fraction = (double)progress->current / (double)progress->maximum;
		break;
	case DC_EVENT_DEVINFO:
		if (dc_descriptor_get_model(devdata->descriptor) != devinfo->model) {
			dc_descriptor_t *better_descriptor = get_descriptor(dc_descriptor_get_type(devdata->descriptor), devinfo->model);
			if (better_descriptor != NULL) {
				report_info("EVENT_DEVINFO gave us a different detected product (model %d instead of %d), which we are using now.",
					devinfo->model, dc_descriptor_get_model(devdata->descriptor));
				devdata->descriptor = better_descriptor;
				const char *product = dc_descriptor_get_product(better_descriptor);
				const char *vendor = dc_descriptor_get_vendor(better_descriptor);
				devdata->product = product ? product : "";
				devdata->vendor = vendor ? vendor : "";
				devdata->model = devdata->vendor + " " + devdata->product;
			} else {
				report_info("EVENT_DEVINFO gave us a different detected product (model %d instead of %d), but that one is unknown.",
					devinfo->model, dc_descriptor_get_model(devdata->descriptor));
			}
		}
		/* Hardware-id sub-model refinement (best-effort, generic).
		 * If the device reported a hardware identifier, ask libdc whether it maps
		 * to a more specific descriptor than the coarse model alone provides.
		 * Falls back silently to the coarse model when hw_id is 0 or unknown. */
		if (devinfo->hw_id != 0) {
			dc_descriptor_t *refined = dc_descriptor_find_by_hw_id(
				dc_descriptor_get_type(devdata->descriptor),
				devinfo->hw_id);
			if (refined != NULL) {
				const char *rv = dc_descriptor_get_vendor(refined);
				const char *rp = dc_descriptor_get_product(refined);
				const char *refined_vendor  = rv ? rv : "";
				const char *refined_product = rp ? rp : "";
				report_info("Hardware id 0x%04x refines product to %s %s",
					devinfo->hw_id,
					refined_vendor,
					refined_product);
				devdata->descriptor = refined;
				devdata->vendor  = refined_vendor;
				devdata->product = refined_product;
				devdata->model   = devdata->vendor + " " + devdata->product;
				/* dc_descriptor_find_by_hw_id() returns a pointer into a
				 * static table; dc_descriptor_free() is a no-op on it. */
			}
		}
		/* Product-name sub-model refinement (Mares Icon HD family).
		 * For device families that share a coarse model number across multiple
		 * marketed products, the device version packet may supply a product-name
		 * string that uniquely identifies the marketed variant. Ask libdc to map
		 * that string to the best-matching descriptor. Falls back silently to the
		 * current descriptor when product_name is empty or unrecognised. */
		if (devinfo->product_name[0] != '\0') {
			dc_descriptor_t *refined = dc_descriptor_find_by_product_name(
				dc_descriptor_get_type(devdata->descriptor),
				devinfo->model,
				devinfo->product_name);
			if (refined != NULL) {
				const char *rv = dc_descriptor_get_vendor(refined);
				const char *rp = dc_descriptor_get_product(refined);
				const char *refined_vendor  = rv ? rv : "";
				const char *refined_product = rp ? rp : "";
				report_info("Product name \"%s\" refines product to %s %s",
					devinfo->product_name,
					refined_vendor,
					refined_product);
				devdata->descriptor = refined;
				devdata->vendor  = refined_vendor;
				devdata->product = refined_product;
				devdata->model   = devdata->vendor + " " + devdata->product;
				/* dc_descriptor_find_by_product_name() returns a pointer into a
				 * static table; dc_descriptor_free() is a no-op on it. */
			}
		}
		dev_info(translate("gettextFromC", "model=%s firmware=%u serial=%u"),
			 devdata->product.c_str(), devinfo->firmware, devinfo->serial);
		if (devdata->libdc_logfile) {
			fprintf(devdata->libdc_logfile, "Event: model=%u (0x%08x), firmware=%u (0x%08x), serial=%u (0x%08x)\n",
				devinfo->model, devinfo->model,
				devinfo->firmware, devinfo->firmware,
				devinfo->serial, devinfo->serial);
		}

		devdata->devinfo = *devinfo;
		lookup_fingerprint(device, devdata);

		break;
	case DC_EVENT_CLOCK:
		dev_info(translate("gettextFromC", "Event: systime=%" PRId64 ", devtime=%u\n"),
			 (uint64_t)clock->systime, clock->devtime);
		if (devdata->libdc_logfile) {
			fprintf(devdata->libdc_logfile, "Event: systime=%" PRId64 ", devtime=%u\n",
				(uint64_t)clock->systime, clock->devtime);
		}
		break;
	case DC_EVENT_VENDOR:
		if (devdata->libdc_logfile) {
			fprintf(devdata->libdc_logfile, "Event: vendor=");
			for (unsigned int i = 0; i < vendor->size; ++i)
				fprintf(devdata->libdc_logfile, "%02X", vendor->data[i]);
			fprintf(devdata->libdc_logfile, "\n");
		}
		break;
	default:
		break;
	}
}

int import_thread_cancelled;

static int cancel_cb(void *)
{
	return import_thread_cancelled;
}

static std::string do_device_import(device_data_t *data)
{
	dc_status_t rc;
	dc_device_t *device = data->device;

	data->model = data->vendor + " " + data->product;

	// Register the event handler.
	int events = DC_EVENT_WAITING | DC_EVENT_PROGRESS | DC_EVENT_DEVINFO | DC_EVENT_CLOCK | DC_EVENT_VENDOR;
	rc = dc_device_set_events(device, events, event_cb, data);
	if (rc != DC_STATUS_SUCCESS) {
		dev_info("Import error: %s", errmsg(rc));

		return translate("gettextFromC", "Error registering the event handler.");
	}

	// Register the cancellation handler.
	rc = dc_device_set_cancel(device, cancel_cb, data);
	if (rc != DC_STATUS_SUCCESS) {
		dev_info("Import error: %s", errmsg(rc));

		return translate("gettextFromC", "Error registering the cancellation handler.");
	}

	if (data->libdc_dump) {
		dc_buffer_t *buffer = dc_buffer_new(0);

		rc = dc_device_dump(device, buffer);
		if (rc == DC_STATUS_SUCCESS && !dumpfile_name.empty()) {
			FILE *fp = subsurface_fopen(dumpfile_name.c_str(), "wb");
			if (fp != NULL) {
				fwrite(dc_buffer_get_data(buffer), 1, dc_buffer_get_size(buffer), fp);
				fclose(fp);
			}
		}

		dc_buffer_free(buffer);

		if (rc != DC_STATUS_SUCCESS) {
			progress_bar_fraction = 0.0;

			if (rc == DC_STATUS_UNSUPPORTED)
				return translate("gettextFromC", "Dumping not supported on this device");

			dev_info("Import error: %s", errmsg(rc));

			return translate("gettextFromC", "Dive data dumping error");
		}
	} else {
		rc = dc_device_foreach(device, dive_cb, data);

		if (rc != DC_STATUS_SUCCESS) {
			progress_bar_fraction = 0.0;

			dev_info("Import error: %s", errmsg(rc));

			return translate("gettextFromC", "Dive data import error");
		}
	}

	/* All good */
	return std::string();
}

void logfunc(dc_context_t *, dc_loglevel_t loglevel, const char *file, unsigned int line, const char *function, const char *msg, void *userdata)
{
	const char *loglevels[] = { "NONE", "ERROR", "WARNING", "INFO", "DEBUG", "ALL" };

	static const auto start(std::chrono::steady_clock::now());
	auto now(std::chrono::steady_clock::now());
	double elapsed_seconds = std::chrono::duration<double>(now - start).count();

	FILE *fp = (FILE *)userdata;

	if (loglevel == DC_LOGLEVEL_ERROR || loglevel == DC_LOGLEVEL_WARNING) {
		fprintf(fp, "[%.6f] %s: %s [in %s:%d (%s)]\n",
			elapsed_seconds,
			loglevels[loglevel], msg, file, line, function);
	} else {
		fprintf(fp, "[%6f] %s: %s\n", elapsed_seconds, loglevels[loglevel], msg);
	}
}

/*
 * Get the transports supported by us (as opposed to
 * the list of transports supported by a particular
 * dive computer).
 *
 * This could have various platform rules too..
 */
unsigned int get_supported_transports(device_data_t *data)
{
#if defined(Q_OS_IOS)
	// BLE only - don't bother with being clever.
	return DC_TRANSPORT_BLE;
#endif
	// start out with the list of transports that libdivecomputer claims to support
	// dc_context_get_transports ignores its context argument...
	unsigned int supported = dc_context_get_transports(NULL);

	// then add the ones that we have our own implementations for
#if defined(BT_SUPPORT)
	supported |= DC_TRANSPORT_BLUETOOTH;
#endif
#if defined(BLE_SUPPORT)
	supported |= DC_TRANSPORT_BLE;
#endif
#if defined(Q_OS_ANDROID)
	// we cannot support transports that need libusb, hid, filesystem access, or IRDA on Android
	supported &= ~(DC_TRANSPORT_USB | DC_TRANSPORT_USBHID | DC_TRANSPORT_IRDA | DC_TRANSPORT_USBSTORAGE);
#endif
	if (data) {
		/*
		 * If we have device data available, we can refine this:
		 * We don't support BT or BLE unless bluetooth_mode was set,
		 * and if it was we won't try any of the other transports.
		 */
		if (data->bluetooth_mode) {
			supported &= (DC_TRANSPORT_BLUETOOTH | DC_TRANSPORT_BLE);
			QString devname = QString::fromStdString(data->devname);
			if (isBluetoothLowEnergyAddress(devname))
				supported &= DC_TRANSPORT_BLE;
			else if (isBluetoothClassicAddress(devname))
				supported &= DC_TRANSPORT_BLUETOOTH;
		} else {
			supported &= ~(DC_TRANSPORT_BLUETOOTH | DC_TRANSPORT_BLE);
		}
	}
	return supported;
}

static dc_status_t usbhid_device_open(dc_iostream_t **iostream, dc_context_t *context, device_data_t *data)
{
	dc_status_t rc;
	dc_iterator_t *iterator = NULL;
	dc_usbhid_device_t *device = NULL;

	// Discover the usbhid device.
	dc_usbhid_iterator_new (&iterator, context, data->descriptor);
	while (dc_iterator_next (iterator, &device) == DC_STATUS_SUCCESS)
		break;
	dc_iterator_free (iterator);

	if (!device) {
		ERROR("didn't find HID device");
		return DC_STATUS_NODEVICE;
	}
	dev_info("Opening USB HID device for %04x:%04x",
		dc_usbhid_device_get_vid(device),
		dc_usbhid_device_get_pid(device));
	rc = dc_usbhid_open(iostream, context, device);
	dc_usbhid_device_free(device);
	return rc;
}

static dc_status_t usb_device_open(dc_iostream_t **iostream, dc_context_t *context, device_data_t *data)
{
	dc_status_t rc;
	dc_iterator_t *iterator = NULL;
	dc_usb_device_t *device = NULL;

	// Discover the usb device.
	dc_usb_iterator_new (&iterator, context, data->descriptor);
	while (dc_iterator_next (iterator, &device) == DC_STATUS_SUCCESS)
		break;
	dc_iterator_free (iterator);

	if (!device)
		return DC_STATUS_NODEVICE;

	dev_info("Opening USB device for %04x:%04x",
		dc_usb_device_get_vid(device),
		dc_usb_device_get_pid(device));
	rc = dc_usb_open(iostream, context, device);
	dc_usb_device_free(device);
	return rc;
}

static dc_status_t irda_device_open(dc_iostream_t **iostream, dc_context_t *context, device_data_t *data)
{
	unsigned int address = 0;
	dc_iterator_t *iterator = NULL;
	dc_irda_device_t *device = NULL;

	// Try to find the IRDA address
	dc_irda_iterator_new (&iterator, context, data->descriptor);
	while (dc_iterator_next (iterator, &device) == DC_STATUS_SUCCESS) {
		address = dc_irda_device_get_address (device);
		dc_irda_device_free (device);
		break;
	}
	dc_iterator_free (iterator);

	// If that fails, use the device name. This will
	// use address 0 if it's not a number.
	if (!address)
		std::from_chars(data->devname.c_str(), data->devname.c_str() + data->devname.size(), address);

	dev_info("Opening IRDA address %u", address);
	return dc_irda_open(&data->iostream, context, address, 1);
}

#if defined(BT_SUPPORT) && defined(_WIN32)
static dc_status_t bluetooth_device_open(dc_context_t *context, device_data_t *data, const char *devname)
{
	dc_bluetooth_address_t address = dc_bluetooth_str2addr(devname);
	dc_iterator_t *iterator = NULL;
	dc_bluetooth_device_t *device = NULL;

	// Try to find the rfcomm device address
	if (!address) {
		dc_bluetooth_iterator_new (&iterator, context, data->descriptor);
		while (dc_iterator_next (iterator, &device) == DC_STATUS_SUCCESS) {
			address = dc_bluetooth_device_get_address (device);
			dc_bluetooth_device_free (device);
			break;
		}
		dc_iterator_free (iterator);
	}

	if (!address) {
		dev_info("No rfcomm device found");
		return DC_STATUS_NODEVICE;
	}

	dev_info("Opening rfcomm address %llu", address);
	return dc_bluetooth_open(&data->iostream, context, address, 0);
}
#endif

dc_status_t divecomputer_device_open(device_data_t *data)
{
	dc_status_t rc = DC_STATUS_UNSUPPORTED;
	dc_context_t *context = data->context;
	unsigned int transports, supported;

	transports = dc_descriptor_get_transports(data->descriptor);
	supported = get_supported_transports(data);

	transports &= supported;
	if (!transports) {
		dev_info("Dive computer transport not supported");
		return DC_STATUS_UNSUPPORTED;
	}

#ifdef BT_SUPPORT
	if (transports & DC_TRANSPORT_BLUETOOTH) {
		std::string address = bluetoothAddressWithoutPrefix(QString::fromStdString(data->devname)).toStdString();
		dev_info("Opening rfcomm stream %s", address.c_str());
#if !defined(_WIN32)
		// Use the Qt RFCOMM implementation on platforms where libdivecomputer's
		// native Bluetooth implementation is not part of the bundled build.
		rc = rfcomm_stream_open(&data->iostream, context, address.c_str());
#else
		rc = bluetooth_device_open(context, data, address.c_str());
#endif
		if (rc == DC_STATUS_SUCCESS)
			return rc;
	}
#endif

#ifdef BLE_SUPPORT
	if (transports & DC_TRANSPORT_BLE) {
		dev_info("Connecting to BLE device %s", data->devname.c_str());
		rc = ble_packet_open(&data->iostream, context, data->devname.c_str(), data);
		if (rc == DC_STATUS_SUCCESS)
			return rc;
	}
#endif

	if (transports & DC_TRANSPORT_USBHID) {
		dev_info("Connecting to USB HID device");
		rc = usbhid_device_open(&data->iostream, context, data);
		if (rc == DC_STATUS_SUCCESS)
			return rc;
	}

	if (transports & DC_TRANSPORT_USB) {
		dev_info("Connecting to native USB device");
		rc = usb_device_open(&data->iostream, context, data);
		if (rc == DC_STATUS_SUCCESS)
			return rc;
	}

	if (transports & DC_TRANSPORT_SERIAL) {
		dev_info("Opening serial device %s", data->devname.c_str());
#ifdef SERIAL_FTDI
		if (!strcasecmp(data->devname.c_str(), "ftdi"))
			return ftdi_open(&data->iostream, context);
#endif
#ifdef __ANDROID__
		if (data->androidUsbDeviceDescriptor)
			return serial_usb_android_open(&data->iostream, context, data->androidUsbDeviceDescriptor);
#endif
		rc = dc_serial_open(&data->iostream, context, data->devname.c_str());
		if (rc == DC_STATUS_SUCCESS)
			return rc;

	}

	if (transports & DC_TRANSPORT_IRDA) {
		dev_info("Connecting to IRDA device");
		rc = irda_device_open(&data->iostream, context, data);
		if (rc == DC_STATUS_SUCCESS)
			return rc;
	}

	if (transports & DC_TRANSPORT_USBSTORAGE) {
		dev_info("Opening USB storage at %s", data->devname.c_str());
		rc = dc_usb_storage_open(&data->iostream, context, data->devname.c_str());
		if (rc == DC_STATUS_SUCCESS)
			return rc;
	}

	return rc;
}

dc_status_t divecomputer_sync_time(const device_data_t &data)
{
	if (!data.sync_time)
		return DC_STATUS_SUCCESS;

	dc_datetime_t now;
	dc_datetime_localtime(&now, dc_datetime_now());

	return dc_device_timesync(data.device, &now);
}

dc_loglevel_t get_libdivecomputer_loglevel()
{
	switch (verbose) {
	case 0:
		return DC_LOGLEVEL_ERROR;
	case 1:
		return DC_LOGLEVEL_WARNING;
	case 2:
		return DC_LOGLEVEL_INFO;
	case 3:
	default:
		return DC_LOGLEVEL_DEBUG;
	}
}

std::string do_libdivecomputer_import(device_data_t *data)
{
	dc_status_t rc;
	FILE *fp = NULL;

	import_dive_number = 0;
	first_temp_is_air = 0;
	data->device = NULL;
	data->context = NULL;
	data->iostream = NULL;
	data->fingerprint = NULL;
	data->fsize = 0;

	if (data->libdc_log && !logfile_name.empty())
		fp = subsurface_fopen(logfile_name.c_str(), "w");

	data->libdc_logfile = fp;

	rc = dc_context_new(&data->context);
	if (rc != DC_STATUS_SUCCESS)
		return translate("gettextFromC", "Unable to create libdivecomputer context");

	if (fp) {
		dc_context_set_loglevel(data->context, DC_LOGLEVEL_ALL);
		dc_context_set_logfunc(data->context, logfunc, fp);
		fprintf(data->libdc_logfile, "Subsurface: v%s, ", subsurface_git_version());
		fprintf(data->libdc_logfile, "built with libdivecomputer v%s\n", dc_version(NULL));
	} else {
		dc_context_set_loglevel(data->context, get_libdivecomputer_loglevel());
	}

	std::string err = translate("gettextFromC", "Unable to open %s %s (%s)");

	rc = divecomputer_device_open(data);

	if (rc != DC_STATUS_SUCCESS) {
		dev_info("Import error: %s", errmsg(rc));
	} else {
		dev_info("Connecting ...");
		rc = dc_device_open(&data->device, data->context, data->descriptor, data->iostream);
		if (rc != DC_STATUS_SUCCESS) {
			INFO("dc_device_open error value of %d", rc);
			if (subsurface_access(data->devname.c_str(), R_OK | W_OK) != 0)
#if defined(SUBSURFACE_MOBILE)
				err = translate("gettextFromC", "Error opening the device %s %s (%s).\nIn most cases, in order to debug this issue, it is useful to send the developers the log files. You can copy them to the clipboard in the About dialog.");
#else
				err = translate("gettextFromC", "Error opening the device %s %s (%s).\nIn most cases, in order to debug this issue, a libdivecomputer logfile will be useful.\nYou can create this logfile by selecting the corresponding checkbox in the download dialog.");
#endif
		} else {
			dev_info("Starting import ...");
			err = do_device_import(data);
			/* TODO: Show the logfile to the user on error. */
			dev_info("Import complete");

			if (err.empty() && data->sync_time) {
				dev_info("Syncing dive computer time ...");
				rc = divecomputer_sync_time(*data);

				switch (rc) {
				case DC_STATUS_SUCCESS:
					dev_info("Time sync complete");

					break;
				case DC_STATUS_UNSUPPORTED:
					dev_info("Time sync not supported by dive computer");

					break;
				default:
					dev_info("Time sync failed");

					break;
				}
			}

			dc_device_close(data->device);
			data->device = NULL;
			if (data->log->dives.empty())
				dev_info(translate("gettextFromC", "No new dives downloaded from dive computer"));
		}
		dc_iostream_close(data->iostream);
		data->iostream = NULL;
	}

	dc_context_free(data->context);
	data->context = NULL;

	if (fp) {
		fclose(fp);
	}

	/*
	 * Note that we save the fingerprint unconditionally.
	 * This is ok because we only have fingerprint data if
	 * we got a dive header, and because we will use the
	 * dive id to verify that we actually have the dive
	 * it refers to before we use the fingerprint data.
	 *
	 * For now we save the fingerprint both to the local file system
	 * and to the global fingerprint table (to be then saved out with
	 * the dive log data).
	 */
	save_fingerprint(data);
	if (data->fingerprint && data->fdiveid)
		create_fingerprint_node(fingerprints, calculate_string_hash(data->model.c_str()), data->devinfo.serial,
					data->fingerprint, data->fsize, data->fdeviceid, data->fdiveid);
	free(data->fingerprint);
	data->fingerprint = NULL;

	return err;
}

/*
 * Fills a device_data_t structure with known dc data and a descriptor.
 */
int prepare_device_descriptor(int data_model, dc_family_t dc_fam, device_data_t &dev_data)
{
	dc_descriptor_t *data_descriptor = get_descriptor(dc_fam, data_model);
	if (!data_descriptor)
		return 0;

	if (dev_data.descriptor)
		dc_descriptor_free(dev_data.descriptor);
	dev_data.device = NULL;
	dev_data.context = NULL;
	dev_data.descriptor = data_descriptor;
	const char *vendor = dc_descriptor_get_vendor(data_descriptor);
	const char *model = dc_descriptor_get_product(data_descriptor);
	dev_data.vendor = vendor ? vendor : "";
	dev_data.model = model ? model : "";

	return 1;
}

/**
 * @brief libdc_buffer_parser parses a dive from a buffer instead of a downloaded dive
 * Parse data buffers instead of dc devices downloaded data.
 * Intended to be used to parse profile data from binary files during import tasks.
 * Actually included Uwatec families because of works on datatrak and smartrak logs
 * and OSTC families for OSTCTools logs import, and Shearwater families for the
 * logs stored in Shearwater Cloud databases.
 * For others, simply include them in the switch  (check parameters).
 * Note that dc_descriptor_t in data  *must* have been filled using dc_descriptor_iterator()
 * calls.
 */
dc_status_t libdc_buffer_parser(struct dive *dive, device_data_t *data, const unsigned char *buffer, int size)
{
	dc_status_t rc;
	dc_parser_t *parser = NULL;

	/* reset static data used by sample_cb and libdc_header_parser */
	stoptime = stopdepth = po2 = cns = heartbeat = 0;
	ndl = bearing = -1;
	in_deco = false;
	current_gas_index = -1;
	gas_cylinder.clear();
#ifdef DC_SAMPLE_LOCATION
	got_first_location = false;
	got_last_location = false;
	memset(&first_location, 0, sizeof(first_location));
	memset(&last_location, 0, sizeof(last_location));
#endif
	got_field_location = false;
	memset(&field_location, 0, sizeof(field_location));

	switch (dc_descriptor_get_type(data->descriptor)) {
	case DC_FAMILY_UWATEC_ALADIN:
	case DC_FAMILY_UWATEC_MEMOMOUSE:
	case DC_FAMILY_UWATEC_SMART:
	case DC_FAMILY_UWATEC_MERIDIAN:
	case DC_FAMILY_HW_OSTC:
	case DC_FAMILY_HW_FROG:
	case DC_FAMILY_HW_OSTC3:
	case DC_FAMILY_DIVESOFT_FREEDOM:
	case DC_FAMILY_GARMIN:
	case DC_FAMILY_SHEARWATER_PREDATOR:
	case DC_FAMILY_SHEARWATER_PETREL:
		rc = dc_parser_new2(&parser, data->context, data->descriptor, buffer, size);
		break;
	default:
		report_error("Device type not handled!");
		return DC_STATUS_UNSUPPORTED;
	}
	if  (rc != DC_STATUS_SUCCESS) {
		report_error("Error creating parser.");
		dc_parser_destroy (parser);
		return rc;
	}
	// Do not parse Aladin/Memomouse headers as they are fakes
	// Do not return on error, we can still parse the samples
	if (dc_descriptor_get_type(data->descriptor) != DC_FAMILY_UWATEC_ALADIN && dc_descriptor_get_type(data->descriptor) != DC_FAMILY_UWATEC_MEMOMOUSE) {
		rc = libdc_header_parser (parser, data, dive);
		if (rc != DC_STATUS_SUCCESS) {
			report_error("Error parsing the dive header data. Dive # %d: %s", dive->number, errmsg(rc));
			// AI-generated (Claude)
			// A Bluetooth download drops a Shearwater dive whose header fails
			// to parse, so do the same for a Shearwater log read from a file
			if (dc_descriptor_get_type(data->descriptor) == DC_FAMILY_SHEARWATER_PREDATOR ||
			    dc_descriptor_get_type(data->descriptor) == DC_FAMILY_SHEARWATER_PETREL) {
				dc_parser_destroy(parser);
				return rc;
			}
		}
	}
	rc = dc_parser_samples_foreach (parser, sample_cb, &dive->dcs[0]);
	if (rc != DC_STATUS_SUCCESS) {
		report_error("Error parsing the sample data. Dive # %d: %s", dive->number, errmsg(rc));
		dc_parser_destroy (parser);
		return rc;
	}
	dc_parser_destroy(parser);

	// AI-generated (Claude)
	libdc_fixup_cylinder_pressures(dive, false);

	// Finalise GPS location data now that per-sample fixes are available.
	// Per-sample fixes (DC_SAMPLE_LOCATION) take priority over DC_FIELD_LOCATION
	// for the dive site and "Start location" extra-data.
#ifdef DC_SAMPLE_LOCATION
	if (got_first_location) {
		location_t entry_location;
		entry_location.lat.udeg = lrint(first_location.latitude * 1000000);
		entry_location.lon.udeg = lrint(first_location.longitude * 1000000);

		char start_string[64];
		snprintf(start_string, sizeof(start_string), "%.6f, %.6f",
			 entry_location.lat.udeg / 1000000.0, entry_location.lon.udeg / 1000000.0);

		// Per-sample entry fix overrides any DC_FIELD_LOCATION dive-site assignment.
		unregister_dive_from_dive_site(dive);
		data->log->sites.create(start_string, entry_location)->add_dive(dive);

		add_extra_data(&dive->dcs[0], "Start location", start_string);
	} else
#endif
	if (got_field_location) {
		// No per-sample fix available: emit "Start location" from the field-level fix.
		location_t location;
		location.lat.udeg = lrint(field_location.latitude * 1000000);
		location.lon.udeg = lrint(field_location.longitude * 1000000);

		char start_string[64];
		snprintf(start_string, sizeof(start_string), "%.6f, %.6f",
			 location.lat.udeg / 1000000.0, location.lon.udeg / 1000000.0);

		add_extra_data(&dive->dcs[0], "Start location", start_string);
	}
#ifdef DC_SAMPLE_LOCATION
	if (got_last_location) {
		location_t exit_location;
		exit_location.lat.udeg = lrint(last_location.latitude * 1000000);
		exit_location.lon.udeg = lrint(last_location.longitude * 1000000);
		char end_string[64];
		snprintf(end_string, sizeof(end_string), "%.6f, %.6f",
			 exit_location.lat.udeg / 1000000.0, exit_location.lon.udeg / 1000000.0);
		add_extra_data(&dive->dcs[0], "End location", end_string);
	}
#endif

	return DC_STATUS_SUCCESS;
}

/*
 * Returns a dc_descriptor_t structure based on dc model's number and family.
 *
 * That dc_descriptor_t needs to be freed with dc_descriptor_free by the reciver.
 */
dc_descriptor_t *get_descriptor(dc_family_t type, unsigned int model)
{
	dc_descriptor_t *descriptor = NULL, *needle = NULL;
	dc_iterator_t *iterator = NULL;
	dc_status_t rc;

	rc = dc_descriptor_iterator(&iterator);
	if (rc != DC_STATUS_SUCCESS) {
		report_info("Error creating the device descriptor iterator: %s", errmsg(rc));
		return NULL;
	}
	while ((dc_iterator_next(iterator, &descriptor)) == DC_STATUS_SUCCESS) {
		unsigned int desc_model = dc_descriptor_get_model(descriptor);
		dc_family_t desc_type = dc_descriptor_get_type(descriptor);
		if (model == desc_model && type == desc_type) {
			needle = descriptor;
			break;
		}
		dc_descriptor_free(descriptor);
	}
	dc_iterator_free(iterator);
	return needle;
}
