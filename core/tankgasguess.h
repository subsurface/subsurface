// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TANKGASGUESS_H
#define TANKGASGUESS_H

#include <vector>

// One sample of a dive, as far as guessing the gas mix of each tank goes.
struct tank_gas_sample {
	int gasmix = -1;		// index of the gas mix in use, -1 if not known
	std::vector<int> pressure;	// pressure of each tank in mbar, 0 for no reading
	int time = -1;			// seconds into the dive, -1 if not known
};

// The least a tank must lose on a gas mix to be linked to it, in mbar.
static constexpr int tank_gas_guess_minimum_use = 10000;

// What a tank loses on a gas mix early in the dive, before
// tank_gas_guess_early_seconds, only counts if it is at least
// tank_gas_guess_early_minimum_use, in mbar: a tank cools as it goes from the air
// into the water, which can look like breathing.
static constexpr int tank_gas_guess_early_seconds = 300;
static constexpr int tank_gas_guess_early_minimum_use = 20000;

std::vector<int> guess_tank_gasmixes(const std::vector<tank_gas_sample> &samples,
				     const std::vector<bool> &sidemount, unsigned int ngases);

#endif // TANKGASGUESS_H
