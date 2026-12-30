#ifndef TST_JUMPTOTIME_H
#define TST_JUMPTOTIME_H

#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include "ingest/logreader.h"
#include "search/framesearch.h"

// Checks jumping to a time against the jump_to_time query in classic/truth_queries.json,
// on hand-made frames, and the reading of typed times.
class TestJumpToTime : public QObject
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
        return qint64(frame.timeStamp().seconds()) * 1000000 + frame.timeStamp().microSeconds();
    }

    static CANFrame frameAt(qint64 us, int bus, quint32 id = 0x100)
    {
        CANFrame f;
        f.setFrameId(id);
        f.bus = bus;
        f.setPayload(QByteArray(8, '\0'));
        f.setTimeStamp(QCanBusFrame::TimeStamp(us / 1000000, us % 1000000));
        return f;
    }

    static qint64 truthTime()
    {
        qint64 us = -1;
        QString error;
        const double seconds = queries().value("jump_to_time").toObject().value("time").toDouble(-1);
        FrameSearch::parseTime(QString::number(seconds, 'f', 6), &us, &error);
        return us;
    }

private slots:
    void truthFileIsReadable()
    {
        const QJsonObject jump = queries().value("jump_to_time").toObject();
        QVERIFY(jump.contains("time"));
        QVERIFY(jump.contains("first_frame_index_in_file"));
        QVERIFY(jump.contains("first_frame_index_in_channel1"));
        QCOMPARE(truthTime(), qint64(5000000));
    }

    // The whole capture holds every channel, so the first frame at the time is at the
    // index the truth file gives for the file.
    void wholeFileMatchesTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "sample.asc";
        QTest::newRow("blf") << "sample.blf";
        QTest::newRow("blf uncompressed") << "sample_uncompressed.blf";
        QTest::newRow("candump") << "sample_candump.log";
    }

    void wholeFileMatchesTruth()
    {
        QFETCH(QString, file);
        const LogReader::Result log = LogReader::readFile(dataDir() + file);
        QVERIFY(log.recognised);
        QCOMPARE(log.frames.size(), 3200);

        const QJsonObject jump = queries().value("jump_to_time").toObject();
        const qint64 t = truthTime();
        const int index = FrameSearch::indexAtTime(log.frames, t);
        QCOMPARE(index, jump.value("first_frame_index_in_file").toInt());
        QCOMPARE(log.frames.at(index).frameId(), quint32(jump.value("frame_id").toInt()));
        QCOMPARE(micros(log.frames.at(index)), t);
        QVERIFY(micros(log.frames.at(index - 1)) < t);
    }

    // On one channel the first frame at the time comes after as many frames of that
    // channel as the truth file gives for channel 1.
    void channelMatchesTruth_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "sample.asc";
        QTest::newRow("blf") << "sample.blf";
        QTest::newRow("blf uncompressed") << "sample_uncompressed.blf";
    }

    void channelMatchesTruth()
    {
        QFETCH(QString, file);
        const LogReader::Result log = LogReader::readFile(dataDir() + file);
        QVERIFY(log.recognised);

        const QJsonObject all = queries();
        const QJsonObject jump = all.value("jump_to_time").toObject();
        const int channel = all.value("channel").toInt();
        const qint64 t = truthTime();
        const int index = FrameSearch::indexAtTime(log.frames, t, channel);
        QVERIFY(index >= 0);
        QCOMPARE(log.frames.at(index).bus, channel);
        QCOMPARE(log.frames.at(index).frameId(), quint32(jump.value("frame_id").toInt()));
        QCOMPARE(micros(log.frames.at(index)), t);

        int before = 0;
        for (int i = 0; i < index; i++) {
            if (log.frames.at(i).bus == channel) before++;
        }
        QCOMPARE(before, jump.value("first_frame_index_in_channel1").toInt());
    }

    // The TRC copy holds channel 1 only, so its index is the channel 1 one.
    void channelOnlyFileMatchesTruth()
    {
        const LogReader::Result log = LogReader::readFile(dataDir() + "sample_channel1.trc");
        QVERIFY(log.recognised);
        const QJsonObject jump = queries().value("jump_to_time").toObject();
        const int index = FrameSearch::indexAtTime(log.frames, truthTime());
        QCOMPARE(index, jump.value("first_frame_index_in_channel1").toInt());
        QCOMPARE(log.frames.at(index).frameId(), quint32(jump.value("frame_id").toInt()));
    }

    void edgesOfTheList()
    {
        QVector<CANFrame> frames;
        frames << frameAt(1000, 0) << frameAt(2000, 1) << frameAt(3000, 0) << frameAt(3000, 1);

        QCOMPARE(FrameSearch::indexAtTime(frames, 0), 0);
        QCOMPARE(FrameSearch::indexAtTime(frames, 1000), 0);
        QCOMPARE(FrameSearch::indexAtTime(frames, 1001), 1);
        QCOMPARE(FrameSearch::indexAtTime(frames, 3000), 2);
        QCOMPARE(FrameSearch::indexAtTime(frames, 3001), -1);
        QCOMPARE(FrameSearch::indexAtTime(frames, 1500, 0), 2);
        QCOMPARE(FrameSearch::indexAtTime(frames, 2500, 1), 3);
        QCOMPARE(FrameSearch::indexAtTime(frames, 0, 2), -1);
        QCOMPARE(FrameSearch::indexAtTime(QVector<CANFrame>(), 0), -1);
    }

    // Times above a whole second keep their seconds part.
    void timesOverOneSecond()
    {
        QVector<CANFrame> frames;
        frames << frameAt(999999, 0) << frameAt(1000000, 0) << frameAt(61500000, 0);
        QCOMPARE(FrameSearch::indexAtTime(frames, 1000000), 1);
        QCOMPARE(FrameSearch::indexAtTime(frames, 1000001), 2);
    }

    // A log that is not in time order: the first frame in list order at or after the
    // time is taken, even when a later one is closer to it.
    void listNotInTimeOrder()
    {
        QVector<CANFrame> frames;
        frames << frameAt(1000, 0) << frameAt(5000, 0) << frameAt(3000, 0) << frameAt(4000, 0);
        QCOMPARE(FrameSearch::indexAtTime(frames, 3000), 1);
        QCOMPARE(FrameSearch::indexAtTime(frames, 6000), -1);
    }

    void parseTime_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<qint64>("expected");
        QTest::newRow("whole seconds") << "5" << qint64(5000000);
        QTest::newRow("decimal seconds") << "5.25" << qint64(5250000);
        QTest::newRow("leading dot") << ".5" << qint64(500000);
        QTest::newRow("trailing dot") << "5." << qint64(5000000);
        QTest::newRow("unit s") << "5.25 s" << qint64(5250000);
        QTest::newRow("unit s no space") << "5.25s" << qint64(5250000);
        QTest::newRow("spaces") << "  2.5  " << qint64(2500000);
        QTest::newRow("micro digits") << "1.003000" << qint64(1003000);
        QTest::newRow("rounded up") << "0.0000005" << qint64(1);
        QTest::newRow("rounded down") << "0.0000004" << qint64(0);
        QTest::newRow("ms") << "250 ms" << qint64(250000);
        QTest::newRow("ms upper") << "250MS" << qint64(250000);
        QTest::newRow("ms fraction") << "1.5ms" << qint64(1500);
        QTest::newRow("ms rounded") << "0.0005 ms" << qint64(1);
        QTest::newRow("us") << "1500 us" << qint64(1500);
        QTest::newRow("micro sign") << QString::fromUtf8("1500 \u00b5s") << qint64(1500);
        QTest::newRow("us rounded") << "2.5 us" << qint64(3);
        QTest::newRow("minutes") << "1:05.5" << qint64(65500000);
        QTest::newRow("minutes with unit") << "1:05.5 s" << qint64(65500000);
        QTest::newRow("hours") << "1:02:03" << qint64(3723000000LL);
        QTest::newRow("many minutes") << "90:00" << qint64(5400000000LL);
        QTest::newRow("zero") << "0" << qint64(0);
    }

    void parseTime()
    {
        QFETCH(QString, text);
        QFETCH(qint64, expected);
        qint64 us = -1;
        QString error;
        QVERIFY2(FrameSearch::parseTime(text, &us, &error), qPrintable(error));
        QCOMPARE(us, expected);
    }

    void parseTimeErrors_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("error");
        QTest::newRow("empty") << "  " << "no time given";
        QTest::newRow("negative") << "-1" << "time cannot be negative";
        QTest::newRow("unit only") << "ms" << "no number before the unit";
        QTest::newRow("word") << "soon" << "\"soon\" is not a number";
        QTest::newRow("dot only") << "." << "\".\" is not a number";
        QTest::newRow("two dots") << "1.2.3" << "\"1.2.3\" is not a number";
        QTest::newRow("comma") << "1,5" << "\"1,5\" is not a number";
        QTest::newRow("exponent") << "1e3" << "\"1e3\" is not a number";
        QTest::newRow("seconds over 59") << "1:60" << "seconds must be below 60";
        QTest::newRow("minutes over 59") << "1:60:00" << "minutes must be below 60";
        QTest::newRow("fractional minutes") << "1.5:00" << "\"1.5\" is not a whole number";
        QTest::newRow("empty minutes") << ":05" << "\"\" is not a whole number";
        QTest::newRow("too many colons") << "1:2:3:4" << "too many \":\" in \"1:2:3:4\"";
        QTest::newRow("minutes in ms") << "1:05 ms" << "minutes and seconds take no unit other than s";
        QTest::newRow("too long") << "1234567890123" << "\"1234567890123\" is not a number";
    }

    void parseTimeErrors()
    {
        QFETCH(QString, text);
        QFETCH(QString, error);
        qint64 us = 42;
        QString message;
        QVERIFY(!FrameSearch::parseTime(text, &us, &message));
        QCOMPARE(message, error);
        QCOMPARE(us, qint64(42));
    }
};

#endif // TST_JUMPTOTIME_H
