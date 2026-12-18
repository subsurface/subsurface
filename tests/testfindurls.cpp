// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testfindurls.h"
#include "core/qthelper.h"

#include <QTest>

/**
 * @brief TestFindUrls::testFindUrls_data lists texts and the web addresses
 * that find_urls() should find in them, separated by "|"
 */
void TestFindUrls::testFindUrls_data()
{
	QTest::addColumn<QString>("text");
	QTest::addColumn<QString>("urls");

	QTest::newRow("empty") << "" << "";
	QTest::newRow("no address") << "Great dive, saw a turtle at 18m." << "";
	QTest::newRow("only an address") << "https://youtu.be/abc123" << "https://youtu.be/abc123";
	QTest::newRow("in a sentence")
		<< "Video: https://www.youtube.com/watch?v=abc&t=42s of the wreck"
		<< "https://www.youtube.com/watch?v=abc&t=42s";
	QTest::newRow("full stop after it") << "See https://vimeo.com/12345." << "https://vimeo.com/12345";
	QTest::newRow("other punctuation") << "(https://a.example/x), and http://b.example/y!" << "https://a.example/x|http://b.example/y";
	QTest::newRow("brackets in the address")
		<< "https://en.wikipedia.org/wiki/Thistlegorm_(ship) is the wreck"
		<< "https://en.wikipedia.org/wiki/Thistlegorm_(ship)";
	QTest::newRow("address in brackets")
		<< "the wreck (https://en.wikipedia.org/wiki/Thistlegorm_(ship))"
		<< "https://en.wikipedia.org/wiki/Thistlegorm_(ship)";
	QTest::newRow("several lines") << "dive 1 https://a.example\ndive 2 ftp://b.example/log" << "https://a.example|ftp://b.example/log";
	QTest::newRow("no scheme") << "www.example.com and example.com/page" << "";
	QTest::newRow("scheme only") << "type https:// and the rest" << "";
	QTest::newRow("non-breaking space") << QString("https://a.example") + QChar(0x00a0) + "notes" << "https://a.example";
	QTest::newRow("em space") << QString("https://a.example") + QChar(0x2003) + "notes" << "https://a.example";
	QTest::newRow("unmatched closing brackets") << "https://a.example/x]))" << "https://a.example/x";
	// "video" and "very good" in Chinese, as QChars so that the source stays ASCII
	QTest::newRow("after Chinese text") << QString(QChar(0x89c6)) + QChar(0x9891) + "https://a.example/x " + QChar(0x5f88) + QChar(0x597d)
					    << "https://a.example/x";
	QTest::newRow("in quotes") << "\"https://a.example/q\"" << "https://a.example/q";
}

/**
 * @brief TestFindUrls::testFindUrls checks that find_urls() finds the web
 * addresses in a text, and nothing else
 */
void TestFindUrls::testFindUrls()
{
	QFETCH(QString, text);
	QFETCH(QString, urls);

	QStringList found;
	for (auto [start, length]: find_urls(text))
		found << text.mid(start, length);
	QCOMPARE(found.join("|"), urls);
}

QTEST_GUILESS_MAIN(TestFindUrls)
