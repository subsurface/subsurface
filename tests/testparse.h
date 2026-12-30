// SPDX-License-Identifier: GPL-2.0
#ifndef TESTPARSE_H
#define TESTPARSE_H

#include <sqlite3.h>

#include "testbase.h"

class TestParse : public TestBase {
	Q_OBJECT
private slots:
	void initTestCase();
	void init();
	void cleanup();

	int parseCSV(int, std::string, int);
	int parseDivingLog();
	int parseV2NoQuestion();
	int parseV3();
	void testParse();
	void exportSelectedTrip();
	void testParseTsv();
	void testParseCsv();
	void testParseTankSensors();

	void testParseDM4();
	void testParseDM5();
	void testParseShearwaterCloud();
	void testParseShearwaterCloudGpsError();
	void testParseShearwaterCloudGuessTankGas();
	void testParseShearwaterCloudNoTankGasGuess();
	void testParseHUDC();
	void testParseNewFormat();
	void testParseDLD();
	void testImportOSTCTools();
	void testParseMerge();
	void testParseMergeTankSensors();

	int parseCSVmanual(int, std::string);
	void exportSubsurfaceCSV();
	void exportCSVDiveDetails();
	void exportCSVDiveDetailsTankSensors();
	void exportCSVDiveSummaryTankSensors();
	int parseCSVprofile(int, std::string);
	void exportCSVDiveProfile();
	void exportUDDF();
	void exportUDDFEvents();
	void exportUDDFTankSensors();
	void exportCSVProfileBareSamples();
	void exportDiveSitesXML();
	void exportKML();
	void importUDDF();
	void importUddfGradientFactors();
	void importUddfGradientFactorFallback_data();
	void importUddfGradientFactorFallback();
	void importUDDFEvents();
	void exportDiveLogsDE();
	void exportDiveLogsDETankSensors();

	void parseDL7();

	void importApdInspirationUddf();
	void importUddfCcrNamespace32();
	void importUddfCcrNamespace31();
	void importUddfNonVersionNamespaceIsNotStripped();
	void importUddfZeroBeforePositive();

	void importDlfFreedomV1();
	void importDlfLibertyV1();
	void importDlfFreedomMixV2();
	void importDlfFreedomMix2V2();
	void importDlfFreedomMix2V2FactoryTest();

	void importSuuntoJsonNautic();
	void importSuuntoJsonNauticMultigas();
	void importSuuntoJsonEonCore();
	void importSuuntoJsonOcean();
	void importSuuntoJsonOceanNoFit();
	void importSuuntoJsonOceanWithFit();
#ifndef SUBSURFACE_MOBILE
	void importGarminFit();
	void importGarminFitSidemountPromotesSecondTank();
	void importGarminFitExcludedOverridesGasmix();
#endif

	void importSeacGaugeDiveIsOpenCircuit();

	void divemodeDiveLevelSetsOverall();
	void divemodeDiveLevelChildElement();
	void divemodeInvalidDiveLevelLeavesUnset();
	void divemodeMigrationLegacySingleDc();
	void divemodeMigrationTwoDcsWithoutDctype();
	void divemodeMigrationExplicitDcKeepsMode();
	void divemodeMigrationExplicitOcDcKept();
	void divemodeMigrationPo2EventKeepsCcr();
	void divemodeMigrationImplicitDc();
	void divemodeWriterOmitsMajority();
	void divemodeWriterOverrideWritesDctypeOnEveryDc();
	void divemodeOldVersionSimulation();
	void divemodeRoundTripOverride();

	void divemodeImportLibdivecomputerCcr();
	void divemodeImportUddfCcr();
	void divemodeImportLegacyDiveLevelFile();
	void divemodeImportMergeRecomputes();
	void exportCSVDiveSummaryDiveMode();
private:
	sqlite3 *_sqlite3_handle = NULL;
};

#endif
