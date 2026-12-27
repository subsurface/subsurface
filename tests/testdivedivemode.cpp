// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testdivedivemode.h"

#include "core/dive.h"
#include "core/divecomputer.h"

// Build a dive with one dive computer per entry; entries may be out of range.
static dive diveWithModes(std::initializer_list<int> modes)
{
	dive d;
	d.dcs.clear();
	for (int mode: modes) {
		d.dcs.emplace_back();
		d.dcs.back().divemode = static_cast<divemode_t>(mode);
	}
	return d;
}

static std::vector<divemode_t> dcModes(const dive &d)
{
	std::vector<divemode_t> res;
	for (const divecomputer &dc: d.dcs)
		res.push_back(dc.divemode);
	return res;
}

void TestDiveDivemode::test_default_unset()
{
	dive d;
	QCOMPARE(d.divemode, UNDEF_COMP_TYPE);
}

void TestDiveDivemode::test_copy_copies_divemode()
{
	dive d = diveWithModes({ OC });
	d.divemode = PSCR;
	dive copy(d);
	QCOMPARE(copy.divemode, PSCR);
	dive assigned;
	assigned = d;
	QCOMPARE(assigned.divemode, PSCR);
}

void TestDiveDivemode::test_majority_single_dc()
{
	QCOMPARE(diveWithModes({ CCR }).majority_dc_divemode(), CCR);
	QCOMPARE(diveWithModes({ OC }).majority_dc_divemode(), OC);
}

void TestDiveDivemode::test_majority_two_same()
{
	QCOMPARE(diveWithModes({ FREEDIVE, FREEDIVE }).majority_dc_divemode(), FREEDIVE);
}

void TestDiveDivemode::test_majority_tie_first_wins()
{
	QCOMPARE(diveWithModes({ CCR, OC }).majority_dc_divemode(), CCR);
	QCOMPARE(diveWithModes({ OC, CCR }).majority_dc_divemode(), OC);
	// Tie between two modes, with a third DC that does not take part in it
	QCOMPARE(diveWithModes({ PSCR, CCR, PSCR, CCR }).majority_dc_divemode(), PSCR);
}

void TestDiveDivemode::test_majority_minority_first_dc()
{
	QCOMPARE(diveWithModes({ OC, CCR, CCR }).majority_dc_divemode(), CCR);
}

void TestDiveDivemode::test_majority_out_of_range_ignored()
{
	// The invalid values must neither count nor win a tie by being first
	QCOMPARE(diveWithModes({ static_cast<int>(NUM_DIVEMODE), CCR }).majority_dc_divemode(), CCR);
	QCOMPARE(diveWithModes({ -1, static_cast<int>(UNDEF_COMP_TYPE), OC, CCR, CCR }).majority_dc_divemode(), CCR);
}

void TestDiveDivemode::test_majority_no_valid_mode()
{
	QCOMPARE(diveWithModes({ static_cast<int>(UNDEF_COMP_TYPE) }).majority_dc_divemode(), OC);
	QCOMPARE(diveWithModes({ 100, -5 }).majority_dc_divemode(), OC);
}

void TestDiveDivemode::test_get_divemode()
{
	dive d = diveWithModes({ OC, CCR, CCR });
	QCOMPARE(d.get_divemode(), CCR);	// unset: majority
	d.divemode = FREEDIVE;
	QCOMPARE(d.get_divemode(), FREEDIVE);	// set: wins over the majority
	QCOMPARE(d.majority_dc_divemode(), CCR);
}

// CCR dive computers are avoided here: fixup_dive() warns about a missing diluent cylinder.
void TestDiveDivemode::test_fixup_fills_unset()
{
	dive d = diveWithModes({ OC, FREEDIVE, FREEDIVE });
	std::vector<divemode_t> before = dcModes(d);
	QCOMPARE(d.divemode, UNDEF_COMP_TYPE);
	d.fixup_dive();
	QCOMPARE(d.divemode, FREEDIVE);
	QVERIFY(dcModes(d) == before);
}

void TestDiveDivemode::test_fixup_keeps_set_value()
{
	dive d = diveWithModes({ OC, FREEDIVE, FREEDIVE });
	std::vector<divemode_t> before = dcModes(d);
	d.divemode = CCR;
	d.fixup_dive();
	QCOMPARE(d.divemode, CCR);
	QVERIFY(dcModes(d) == before);
}

QTEST_GUILESS_MAIN(TestDiveDivemode)
