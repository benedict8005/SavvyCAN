#ifndef TST_FRAMESEARCH_H
#define TST_FRAMESEARCH_H

#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "ingest/logreader.h"
#include "search/framesearch.h"

// Checks the frame search against classic/truth_queries.json and on hand-made frames.
class TestFrameSearch : public QObject
{
    Q_OBJECT

    static QString dataDir()
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + "/data/synthetic/classic/";
    }

    static QJsonObject queries()
    {
        QFile file(dataDir() + "truth_queries.json");
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    }

    static qint64 micros(const CANFrame &frame)
    {
        return frame.timeStamp().seconds() * 1000000 + frame.timeStamp().microSeconds();
    }

    static CANFrame frame(quint32 id, int bus, const QByteArray &data)
    {
        CANFrame f;
        f.setFrameId(id);
        f.bus = bus;
        f.setPayload(data);
        return f;
    }

private slots:
    void truthFileIsReadable()
    {
        QVERIFY(queries().contains("data_pattern"));
        QVERIFY(queries().contains("by_id"));
    }

    void dataPatternMatchesTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "sample.asc";
        QTest::newRow("blf") << "sample.blf";
        QTest::newRow("blf uncompressed") << "sample_uncompressed.blf";
    }

    void dataPatternMatchesTruth()
    {
        QFETCH(QString, file);
        const LogReader::Result log = LogReader::readFile(dataDir() + file);
        QVERIFY(log.recognised);
        QVERIFY(!log.frames.isEmpty());

        const QJsonObject all = queries();
        const QJsonObject truth = all.value("data_pattern").toObject();

        FrameSearch::Query query;
        QString error;
        QVERIFY2(query.pattern.parse(truth.value("pattern").toString(), &error), qPrintable(error));
        QCOMPARE(query.pattern.length(), 8);
        query.anyId = false;
        query.id = quint32(truth.value("id").toInt());
        query.bus = all.value("channel").toInt();

        const QVector<int> hits = FrameSearch::findAll(log.frames, query);
        const QJsonArray times = truth.value("matching_times").toArray();
        QCOMPARE(hits.size(), times.size());
        for (int i = 0; i < hits.size(); i++) {
            const CANFrame &hit = log.frames.at(hits.at(i));
            QCOMPARE(micros(hit), qRound64(times.at(i).toDouble() * 1e6));
            QCOMPARE(hit.frameId(), query.id);
            QCOMPARE(hit.bus, query.bus);
        }

        // The same pattern on any bus also finds the frames of channel 2, so the bus
        // filter is what narrows the result to the listed times.
        FrameSearch::Query anyBus = query;
        anyBus.bus = -1;
        QVERIFY(FrameSearch::findAll(log.frames, anyBus).size() > hits.size());
    }

    void idMatchesTruth()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "sample.asc");
        const QJsonObject all = queries();
        const QJsonObject truth = all.value("by_id").toObject();

        FrameSearch::Query query;
        query.anyId = false;
        query.id = quint32(truth.value("id").toInt());
        query.bus = all.value("channel").toInt();
        QCOMPARE(FrameSearch::findAll(log.frames, query).size(), truth.value("count").toInt());
    }

    void findNextSteps()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "sample.asc");
        const QJsonObject all = queries();
        const QJsonObject truth = all.value("data_pattern").toObject();

        FrameSearch::Query query;
        QVERIFY(query.pattern.parse(truth.value("pattern").toString()));
        query.anyId = false;
        query.id = quint32(truth.value("id").toInt());
        query.bus = all.value("channel").toInt();
        const QVector<int> hits = FrameSearch::findAll(log.frames, query);
        QVERIFY(hits.size() > 2);

        // Forward from before the first frame walks through every hit, then stops.
        int at = -1;
        for (int hit : hits) {
            at = FrameSearch::findNext(log.frames, query, at, true);
            QCOMPARE(at, hit);
        }
        QCOMPARE(FrameSearch::findNext(log.frames, query, at, true), -1);

        // Backward from past the last frame walks through them in reverse.
        at = log.frames.size();
        for (int i = hits.size() - 1; i >= 0; i--) {
            at = FrameSearch::findNext(log.frames, query, at, false);
            QCOMPARE(at, hits.at(i));
        }
        QCOMPARE(FrameSearch::findNext(log.frames, query, at, false), -1);

        // Starting on a hit finds the one after it, not the same frame.
        QCOMPARE(FrameSearch::findNext(log.frames, query, hits.at(0), true), hits.at(1));
        QCOMPARE(FrameSearch::findNext(log.frames, query, hits.at(1), false), hits.at(0));
    }

    void parsePattern_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("ok");
        QTest::addColumn<QString>("written");
        QTest::addColumn<QString>("error");
        QTest::newRow("bytes") << "0a 0F" << true << "0A 0F" << "";
        QTest::newRow("wildcards") << "?? A? ?5" << true << "?? A? ?5" << "";
        QTest::newRow("extra spaces") << "  01   02 " << true << "01 02" << "";
        QTest::newRow("empty") << "" << true << "" << "";
        QTest::newRow("not hex") << "01 G1" << false << "" << "byte 2: \"G1\" is not hex";
        QTest::newRow("one digit") << "01 2" << false << "" << "byte 2: \"2\" is not hex";
        QTest::newRow("three digits") << "123" << false << "" << "byte 1: \"123\" is not hex";
    }

    void parsePattern()
    {
        QFETCH(QString, text);
        QFETCH(bool, ok);
        QFETCH(QString, written);
        QFETCH(QString, error);

        FrameSearch::DataPattern pattern;
        QString message;
        QCOMPARE(pattern.parse(text, &message), ok);
        QCOMPARE(message, error);
        if (ok) QCOMPARE(pattern.toString(), written);
    }

    void failedParseKeepsPattern()
    {
        FrameSearch::DataPattern pattern;
        QVERIFY(pattern.parse("01 02"));
        QVERIFY(!pattern.parse("zz"));
        QCOMPARE(pattern.toString(), QString("01 02"));
    }

    void patternMatching()
    {
        FrameSearch::DataPattern pattern;
        QVERIFY(pattern.parse("A? ?5 ??"));
        QVERIFY(pattern.matches(QByteArray::fromHex("A01500")));
        QVERIFY(pattern.matches(QByteArray::fromHex("AFF5FF0102")));
        QVERIFY(!pattern.matches(QByteArray::fromHex("B01500")));
        QVERIFY(!pattern.matches(QByteArray::fromHex("A01400")));
        // Too short for the pattern, even though "??" would take any byte.
        QVERIFY(!pattern.matches(QByteArray::fromHex("A015")));

        FrameSearch::DataPattern empty;
        QVERIFY(empty.matches(frame(0x10, 0, QByteArray())));
    }

    void queryFilters()
    {
        QVector<CANFrame> frames;
        frames << frame(0x100, 0, QByteArray::fromHex("0102"))
               << frame(0x100, 1, QByteArray::fromHex("0102"))
               << frame(0x200, 1, QByteArray::fromHex("0102"))
               << frame(0x200, 1, QByteArray::fromHex("0103"));

        FrameSearch::Query everything;
        QCOMPARE(FrameSearch::findAll(frames, everything), QVector<int>({0, 1, 2, 3}));

        FrameSearch::Query byId;
        byId.anyId = false;
        byId.id = 0x200;
        QCOMPARE(FrameSearch::findAll(frames, byId), QVector<int>({2, 3}));

        FrameSearch::Query byBus;
        byBus.bus = 1;
        QCOMPARE(FrameSearch::findAll(frames, byBus), QVector<int>({1, 2, 3}));

        FrameSearch::Query byData;
        QVERIFY(byData.pattern.parse("01 02"));
        QCOMPARE(FrameSearch::findAll(frames, byData), QVector<int>({0, 1, 2}));

        FrameSearch::Query combined = byData;
        combined.anyId = false;
        combined.id = 0x100;
        combined.bus = 0;
        QCOMPARE(FrameSearch::findAll(frames, combined), QVector<int>({0}));

        QCOMPARE(FrameSearch::findNext(QVector<CANFrame>(), everything, -1, true), -1);
        QCOMPARE(FrameSearch::findNext(QVector<CANFrame>(), everything, 0, false), -1);
    }
};

#endif // TST_FRAMESEARCH_H
