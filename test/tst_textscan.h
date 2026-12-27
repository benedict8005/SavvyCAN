#ifndef TST_TEXTSCAN_H
#define TST_TEXTSCAN_H

#include <QtTest>
#include "ingest/textscan.h"

// The text parsers read words through TextScan instead of QByteArray's trimmed(),
// simplified().split(' '), toInt() and toUInt(), so these helpers must give the same answers.
class TestTextScan : public QObject
{
    Q_OBJECT

    static QList<QByteArray> words(const QByteArray &text)
    {
        TextScan::Tokens tokens;
        TextScan::tokenize(text, &tokens);
        QList<QByteArray> out;
        for (const QByteArray &t : tokens) out.append(QByteArray(t.constData(), t.size()));
        return out;
    }

private slots:
    void splitsLikeSimplified_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::newRow("asc classic") << QByteArray("   0.003000 2  100   Rx   d 8 C0 2B 32 7E 00 00 00 00\r");
        QTest::newRow("asc fd tabs") << QByteArray("0.005000\tCANFD\t1 Rx 301  0 0 9 12 5A\t \t");
        QTest::newRow("trc row") << QByteArray("      1        0.000 DT  1     0100 Rx -  4    00 AA 55 00");
        QTest::newRow("one word") << QByteArray("word");
        QTest::newRow("form feed and vtab") << QByteArray("\va\fb\n");
    }
    void splitsLikeSimplified()
    {
        QFETCH(QByteArray, text);
        QCOMPARE(words(text), text.simplified().split(' '));
        const QByteArray trimmed = TextScan::trimmedView(text);
        QCOMPARE(QByteArray(trimmed.constData(), trimmed.size()), text.trimmed());
    }

    void blankTextHasNoWords()
    {
        QVERIFY(words("").isEmpty());
        QVERIFY(words(" \t\r\n").isEmpty());
        QVERIFY(TextScan::trimmedView(" \t ").isEmpty());
    }

    void wordsPointIntoTheLine()
    {
        const QByteArray line("  100 Rx");
        TextScan::Tokens tokens;
        TextScan::tokenize(line, &tokens);
        QCOMPARE(tokens.size(), 2);
        QCOMPARE(tokens[0].constData(), line.constData() + 2);
        QCOMPARE(tokens[1].constData(), line.constData() + 6);
    }

    void toIntMatchesQt_data()
    {
        QTest::addColumn<QByteArray>("word");
        for (const char *w : {"0", "7", "+3", "-1", "-0", "64", "0012", "2147483647", "2147483648",
                              "-2147483648", "-2147483649", "99999999999", "", "+", "-", "1a", "x",
                              "1.5", "--1"})
            QTest::newRow(*w ? w : "empty") << QByteArray(w);
    }
    void toIntMatchesQt()
    {
        QFETCH(QByteArray, word);
        bool qtOk = false;
        const int qtValue = word.toInt(&qtOk);
        bool ok = !qtOk;
        const int value = TextScan::toInt(word, &ok);
        QCOMPARE(ok, qtOk);
        QCOMPARE(value, qtValue);
    }

    void readUnsignedMatchesQt_data()
    {
        QTest::addColumn<QByteArray>("word");
        QTest::addColumn<int>("base");
        for (const char *w : {"0", "7FF", "7ff", "1FFFFFFF", "20000000", "FFFFFFFF", "100000000",
                              "18DA00F1", "C0", "G1", "", "12x"})
            QTest::newRow(qPrintable(QString("hex %1").arg(w))) << QByteArray(w) << 16;
        for (const char *w : {"0", "2047", "536870911", "4294967295", "4294967296", "1A", ""})
            QTest::newRow(qPrintable(QString("dec %1").arg(w))) << QByteArray(w) << 10;
    }
    void readUnsignedMatchesQt()
    {
        QFETCH(QByteArray, word);
        QFETCH(int, base);
        bool qtOk = false;
        const qulonglong qtValue = word.toULongLong(&qtOk, base);
        quint64 value = 12345;
        const bool ok = TextScan::readUnsigned(word, base, &value);
        QCOMPARE(ok, qtOk);
        if (ok) QCOMPARE(value, quint64(qtValue));
        else QCOMPARE(value, quint64(12345)); // left alone on failure
    }

    void readUnsignedRefusesSignsAndPrefixes()
    {
        quint64 value = 0;
        QVERIFY(!TextScan::readUnsigned("+1", 10, &value));
        QVERIFY(!TextScan::readUnsigned("-1", 16, &value));
        QVERIFY(!TextScan::readUnsigned("0x10", 16, &value));
        QVERIFY(!TextScan::readUnsigned("12345678901234567", 10, &value)); // over 16 digits
    }

    // Views into a line that is not followed by a zero byte read only their own bytes.
    void readsViewsWithoutReadingPastThem()
    {
        const QByteArray line("1234 -56");
        const QByteArray first = QByteArray::fromRawData(line.constData(), 2);  // "12"
        const QByteArray second = QByteArray::fromRawData(line.constData() + 5, 2); // "-5"
        bool ok = false;
        QCOMPARE(TextScan::toInt(first, &ok), 12);
        QVERIFY(ok);
        QCOMPARE(TextScan::toInt(second, &ok), -5);
        QVERIFY(ok);
        quint64 value = 0;
        QVERIFY(TextScan::readUnsigned(first, 16, &value));
        QCOMPARE(value, quint64(0x12));
    }
};

#endif // TST_TEXTSCAN_H
