// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TESTDIVEDIVEMODE_H
#define TESTDIVEDIVEMODE_H

#include "testbase.h"

class TestDiveDivemode : public TestBase {
	Q_OBJECT
private slots:
	void test_default_unset();
	void test_statistics_by_type_uses_overall_mode();
	void test_copy_copies_divemode();
	void test_majority_single_dc();
	void test_majority_two_same();
	void test_majority_tie_first_wins();
	void test_majority_minority_first_dc();
	void test_majority_out_of_range_ignored();
	void test_majority_no_valid_mode();
	void test_get_divemode();
	void test_fixup_fills_unset();
	void test_fixup_keeps_set_value();
};

#endif
