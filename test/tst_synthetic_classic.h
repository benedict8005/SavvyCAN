#ifndef TST_SYNTHETIC_CLASSIC_H
#define TST_SYNTHETIC_CLASSIC_H

#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include "framefileio.h"
#include "ingest/logreader.h"

// Reads the generated classic logs and compares what the readers return with
// the numbers in classic/truth.json: frames per channel, and the messages it lists with
// their channels, cycle times and the VehicleSpeed counter and checksum.
class TestSyntheticClassic : public QObject
{
    Q_OBJECT

    static QString dataDir()
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + "/data/synthetic/classic/";
    }

    static QJsonObject truth()
    {
        QFile file(dataDir() + "truth.json");
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    }

    static qint64 micros(const CANFrame &f)
    {
        return qint64(f.timeStamp().seconds()) * 1000000 + f.timeStamp().microSeconds();
    }

    static int byteXor(const QByteArray &d, int count)
    {
        int x = 0;
        for (int i = 0; i < count; i++) x ^= quint8(d[i]);
        return x;
    }

private slots:
    void truthFileIsReadable()
    {
        QVERIFY(truth().contains("frames_per_channel"));
    }

    void ascFrameCountPerChannel()
    {
        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::loadCanalyzerASC(dataDir() + "sample.asc", &frames));

        const QJsonObject expected = truth().value("frames_per_channel").toObject();
        QMap<int, int> perBus;
        int total = 0;
        for (const CANFrame &frame : frames) {
            perBus[frame.bus]++;
            total++;
        }
        int expectedTotal = 0;
        for (const QString &channel : expected.keys()) {
            // The ASC reader keeps the channel number from the file as the bus.
            int count = expected.value(channel).toInt();
            expectedTotal += count;
            QVERIFY2(perBus.value(channel.toInt()) == count,
                     qPrintable("channel " + channel));
        }
        QCOMPARE(total, expectedTotal);
    }

    // Every message in truth.json comes on its listed channels only, once per cycle_ms for
    // the whole duration_s, with exactly cycle_ms between frames. The TRC holds channel 1
    // only; candump numbers its channels from can0, so channel 1 is bus 0 there.
    void messagesKeepTheirChannelsAndCycles_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<int>("busOffset");
        QTest::addColumn<bool>("channel1Only");
        QTest::newRow("asc") << "sample.asc" << 0 << false;
        QTest::newRow("blf") << "sample.blf" << 0 << false;
        QTest::newRow("uncompressed blf") << "sample_uncompressed.blf" << 0 << false;
        QTest::newRow("candump") << "sample_candump.log" << -1 << false;
        QTest::newRow("trc") << "sample_channel1.trc" << 0 << true;
    }
    void messagesKeepTheirChannelsAndCycles()
    {
        QFETCH(QString, file);
        QFETCH(int, busOffset);
        QFETCH(bool, channel1Only);
        const QJsonObject t = truth();
        const LogReader::Result r = LogReader::readFile(dataDir() + file);
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));

        const qint64 duration = qint64(t.value("duration_s").toDouble() * 1000000);
        QVERIFY(duration > 0);
        QMap<QPair<int, uint>, QList<CANFrame>> byChannel;
        for (const CANFrame &f : r.frames)
        {
            QVERIFY(micros(f) >= 0 && micros(f) < duration);
            byChannel[qMakePair(f.bus - busOffset, f.frameId())].append(f);
        }

        int expectedTotal = 0;
        QSet<QPair<int, uint>> expectedKeys;
        for (const QJsonValue &v : t.value("messages").toArray())
        {
            const QJsonObject m = v.toObject();
            const uint id = uint(m.value("id").toInt());
            const qint64 cycle = m.value("cycle_ms").toInt() * 1000;
            QVERIFY(cycle > 0);
            for (const QJsonValue &c : m.value("channels").toArray())
            {
                const int channel = c.toInt();
                if (channel1Only && channel != 1) continue;
                const auto key = qMakePair(channel, id);
                expectedKeys.insert(key);
                const QList<CANFrame> &frames = byChannel.value(key);
                QVERIFY2(frames.size() == int(duration / cycle),
                         qPrintable(QString("%1 on channel %2: %3 frames")
                             .arg(m.value("name").toString()).arg(channel).arg(frames.size())));
                expectedTotal += frames.size();
                for (int i = 1; i < frames.size(); i++)
                    QVERIFY2(micros(frames[i]) - micros(frames[i - 1]) == cycle,
                             qPrintable(QString("%1 on channel %2, frame %3")
                                 .arg(m.value("name").toString()).arg(channel).arg(i)));
            }
        }
        QSet<QPair<int, uint>> foundKeys;
        for (auto it = byChannel.cbegin(); it != byChannel.cend(); ++it) foundKeys.insert(it.key());
        QVERIFY(foundKeys == expectedKeys);
        QCOMPARE(r.frames.size(), expectedTotal);
        if (channel1Only)
            QCOMPARE(r.frames.size(), t.value("frames_per_channel").toObject().value("1").toInt());
        else
            QCOMPARE(r.frames.size(), t.value("total_frames").toInt());
    }

    // VehicleSpeed: byte 7 is the XOR of bytes 0 to 6, and the counter in bits 48 to 51
    // (the low nibble of byte 6) goes up by one per frame on each channel, wrapping at 16.
    void vehicleSpeedCounterAndChecksum_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("asc") << "sample.asc";
        QTest::newRow("blf") << "sample.blf";
        QTest::newRow("uncompressed blf") << "sample_uncompressed.blf";
        QTest::newRow("candump") << "sample_candump.log";
        QTest::newRow("trc") << "sample_channel1.trc";
    }
    void vehicleSpeedCounterAndChecksum()
    {
        QFETCH(QString, file);
        const QJsonObject t = truth();
        const QString name = t.value("counter_and_checksum").toObject().value("message").toString();
        uint id = 0;
        for (const QJsonValue &v : t.value("messages").toArray())
            if (v.toObject().value("name").toString() == name) id = uint(v.toObject().value("id").toInt());
        QCOMPARE(id, 0x200u);

        const LogReader::Result r = LogReader::readFile(dataDir() + file);
        QVERIFY(r.opened && r.recognised);
        QMap<int, QList<QByteArray>> perBus;
        for (const CANFrame &f : r.frames)
            if (f.frameId() == id) perBus[f.bus].append(f.payload());
        QVERIFY(!perBus.isEmpty());
        for (auto it = perBus.cbegin(); it != perBus.cend(); ++it)
        {
            const QList<QByteArray> &list = it.value();
            for (int i = 0; i < list.size(); i++)
            {
                QCOMPARE(list[i].size(), 8);
                QVERIFY2(quint8(list[i][7]) == byteXor(list[i], 7),
                         qPrintable(QString("bus %1 frame %2 checksum").arg(it.key()).arg(i)));
                if (i > 0)
                    QVERIFY2((quint8(list[i][6]) & 0x0F) == ((quint8(list[i - 1][6]) & 0x0F) + 1) % 16,
                             qPrintable(QString("bus %1 frame %2 counter").arg(it.key()).arg(i)));
            }
        }
    }

    // The python-can CSV has no channel column, so only the totals per message can be
    // checked: cycles in duration_s times the number of channels, and every checksum.
    void csvHoldsEveryMessageOfEveryChannel()
    {
        const QJsonObject t = truth();
        const LogReader::Result r = LogReader::readFile(dataDir() + "sample.csv");
        QVERIFY(r.opened && r.recognised);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problemSummary()));
        QCOMPARE(r.frames.size(), t.value("total_frames").toInt());

        const qint64 duration = qint64(t.value("duration_s").toDouble() * 1000000);
        QMap<uint, int> perId;
        for (const CANFrame &f : r.frames)
        {
            perId[f.frameId()]++;
            if (f.frameId() == 0x200)
                QVERIFY(quint8(f.payload()[7]) == byteXor(f.payload(), 7));
        }
        QMap<uint, int> expected;
        for (const QJsonValue &v : t.value("messages").toArray())
        {
            const QJsonObject m = v.toObject();
            expected[uint(m.value("id").toInt())] =
                int(duration / (m.value("cycle_ms").toInt() * 1000)) * m.value("channels").toArray().size();
        }
        QCOMPARE(perId, expected);
    }
};

#endif
