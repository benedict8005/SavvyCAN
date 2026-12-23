#ifndef TST_LOADFILTERS_H
#define TST_LOADFILTERS_H

#include <QtTest>
#include "framefileio.h"
#include "ingest/ascparser.h"
#include "ascrewrite.h"

// Issue #2: File > Open picks a file type from the dialog and the main window then loads the
// file itself, through FileLoadJob for "Autodetect" and through the matching older loader
// otherwise. FrameFileIO::loadWithFilter() is that mapping from dialog entry to loader.
class TestLoadFilters : public QObject
{
    Q_OBJECT

    static QString data(const QString &relative)
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + "/data/synthetic/" + relative;
    }

    static int filterIndex(const QString &prefix)
    {
        const QStringList filters = FrameFileIO::loadFileFilters();
        for (int i = 0; i < filters.size(); i++)
            if (filters[i].startsWith(prefix)) return i;
        return -1;
    }

    static void compareFrames(const QVector<CANFrame> &a, const QVector<CANFrame> &b)
    {
        QCOMPARE(a.size(), b.size());
        for (int i = 0; i < a.size(); i++)
        {
            QCOMPARE(a[i].frameId(), b[i].frameId());
            QCOMPARE(a[i].bus, b[i].bus);
            QCOMPARE(a[i].timeStamp().microSeconds(), b[i].timeStamp().microSeconds());
            QCOMPARE(a[i].payload(), b[i].payload());
        }
    }

private slots:
    void filterListIsUnchanged()
    {
        QStringList filters = FrameFileIO::loadFileFilters();
        QCOMPARE(filters.size(), 26);
        QVERIFY(filters.first().startsWith("Autodetect File Type"));
        QVERIFY(filters.last().startsWith("Wireshark SocketCAN"));
        QCOMPARE(filters.removeDuplicates(), 0);
    }

    void autodetectEntryMatchesAutoDetectLoad()
    {
        // classic/truth.json: total_frames 3200
        QVector<CANFrame> expected, frames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("classic/sample.asc"), &expected));
        QVERIFY(FrameFileIO::loadWithFilter(0, data("classic/sample.asc"), &frames));
        QCOMPARE(frames.size(), 3200);
        compareFrames(frames, expected);
    }

    void namedEntryUsesItsLoader_data()
    {
        QTest::addColumn<QString>("filter");
        QTest::addColumn<QString>("file");
        QTest::addColumn<int>("count");
        // classic/truth.json: total_frames 3200; the TRC holds channel 1 only (1600)
        QTest::newRow("asc") << "CANalyzer Ascii Log" << "classic/sample.asc" << 3200;
        QTest::newRow("blf") << "CANalyzer Binary Log" << "classic/sample.blf" << 3200;
        QTest::newRow("uncompressed blf") << "CANalyzer Binary Log" << "classic/sample_uncompressed.blf" << 3200;
    }
    void namedEntryUsesItsLoader()
    {
        QFETCH(QString, filter);
        QFETCH(QString, file);
        QFETCH(int, count);

        const int index = filterIndex(filter);
        QVERIFY(index > 0);

        QVector<CANFrame> expected, frames;
        if (filter.startsWith("CANalyzer Ascii"))
            QVERIFY(FrameFileIO::loadCanalyzerASC(data(file), &expected));
        else
            QVERIFY(FrameFileIO::loadCanalyzerBLF(data(file), &expected));
        QVERIFY(FrameFileIO::loadWithFilter(index, data(file), &frames));
        QCOMPARE(frames.size(), count);
        compareFrames(frames, expected);
    }

    // The older ASC loader must keep the time written in the file: " 1.003000" is 1003000 us,
    // not 1002999 as cutting off the fraction of 1.003 * 1000000 gives. AscParser reads the
    // same text to the nearest microsecond.
    void ascEntryKeepsTheTimesInTheFile_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("classic") << "classic/sample.asc";
        QTest::newRow("can fd") << "canfd/canfd.asc";
        QTest::newRow("extended ids") << "j1939/j1939_transport.asc";
    }
    void ascEntryKeepsTheTimesInTheFile()
    {
        QFETCH(QString, file);
        const AscParser::Result expected = AscParser::parseFile(data(file));
        QVERIFY(expected.errors.isEmpty());
        QVERIFY(!expected.frames.isEmpty());

        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::loadWithFilter(filterIndex("CANalyzer Ascii Log"), data(file), &frames));
        compareFrames(frames, expected.frames);
    }

    // The older candump loader, picked by hand as "Candump/Kayak", must keep the time written
    // in the file too: "(1.003000)" is 1003000 us, not 1002999. The expected times are read
    // from the text of each line with integer arithmetic, so no floating point is involved.
    void candumpEntryKeepsTheTimesInTheFile_data()
    {
        QTest::addColumn<QString>("file");
        QTest::newRow("classic") << "classic/sample_candump.log";
        QTest::newRow("can fd") << "canfd/canfd_candump.log";
        QTest::newRow("error frames") << "errors/errors_candump.log";
        QTest::newRow("faults") << "faults/faults_candump.log";
        QTest::newRow("iso-tp") << "isotp/isotp_uds_candump.log";
        QTest::newRow("j1939") << "j1939/j1939_transport_candump.log";
        QTest::newRow("jitter") << "jitter/jitter_candump.log";
        QTest::newRow("reverse") << "reverse/reverse_candump.log";
        QTest::newRow("out of order") << "malformed/out_of_order.log";
        QTest::newRow("wrong extension") << "malformed/wrong_extension.dat";
    }
    void candumpEntryKeepsTheTimesInTheFile()
    {
        QFETCH(QString, file);
        QFile in(data(file));
        QVERIFY(in.open(QIODevice::ReadOnly));
        QVector<qint64> expected;
        for (const QByteArray &raw : in.readAll().split('\n'))
        {
            const QByteArray line = raw.trimmed();
            if (line.isEmpty()) continue;
            QVERIFY(line.startsWith('('));
            const QByteArray stamp = line.mid(1, line.indexOf(')') - 1);
            const int dot = stamp.indexOf('.');
            QVERIFY(dot > 0);
            const QByteArray fraction = stamp.mid(dot + 1);
            QCOMPARE(fraction.size(), 6);
            expected.append(stamp.left(dot).toLongLong() * 1000000 + fraction.toLongLong());
        }
        QVERIFY(!expected.isEmpty());

        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::loadWithFilter(filterIndex("Candump/Kayak"), data(file), &frames));
        QCOMPARE(frames.size(), expected.size());
        for (int i = 0; i < frames.size(); i++)
            QCOMPARE(static_cast<qint64>(frames[i].timeStamp().microSeconds()), expected[i]);
    }

    // Picking "CANalyzer Ascii Log" by hand uses the older ASC loader, which must follow the
    // header line as autodetect does: "base dec" for ids and data bytes in decimal, and
    // "timestamps relative" for times that count from the timed line before.
    void ascEntryFollowsTheHeaderLine_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<bool>("decimal");
        QTest::addColumn<bool>("relative");
        // frame counts are compared with the hex, absolute file read by the same loader
        QTest::newRow("classic, decimal") << "classic/sample.asc" << true << false;
        QTest::newRow("can fd, decimal") << "canfd/canfd.asc" << true << false;
        QTest::newRow("extended ids, decimal") << "j1939/j1939_transport.asc" << true << false;
        QTest::newRow("classic, relative") << "classic/sample.asc" << false << true;
        QTest::newRow("can fd, relative") << "canfd/canfd.asc" << false << true;
        QTest::newRow("error frames, relative") << "errors/errors.asc" << false << true;
        QTest::newRow("classic, decimal and relative") << "classic/sample.asc" << true << true;
    }
    void ascEntryFollowsTheHeaderLine()
    {
        QFETCH(QString, file);
        QFETCH(bool, decimal);
        QFETCH(bool, relative);

        QFile original(data(file));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QByteArray text = original.readAll();
        QVERIFY(text.contains("base hex"));
        QVERIFY(text.contains("timestamps absolute"));
        if (decimal) text = TestAscRewrite::inDecimal(text);
        if (relative) text = TestAscRewrite::withRelativeTimes(text);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("rewritten.asc");
        QFile out(path);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(text);
        out.close();

        QVector<CANFrame> expected, frames;
        QVERIFY(FrameFileIO::loadCanalyzerASC(data(file), &expected));
        QVERIFY(!expected.isEmpty());
        QVERIFY(FrameFileIO::loadWithFilter(filterIndex("CANalyzer Ascii Log"), path, &frames));
        compareFrames(frames, expected);
        for (int i = 0; i < expected.size(); i++)
        {
            QCOMPARE(frames[i].hasExtendedFrameFormat(), expected[i].hasExtendedFrameFormat());
            QCOMPARE(frames[i].hasFlexibleDataRateFormat(), expected[i].hasFlexibleDataRateFormat());
        }
    }

    // The CAN FD sample picked by hand as "CANalyzer Ascii Log" must give every frame the payload
    // length, FD mark, bit rate switch and error state indicator in canfd/truth.json, as the
    // parser behind autodetect does, also when Vector tools write a symbolic name after the id.
    void ascEntryKeepsCanFdFlags_data()
    {
        QTest::addColumn<bool>("named");
        QTest::newRow("as written") << false;
        QTest::newRow("with symbolic names") << true;
    }
    void ascEntryKeepsCanFdFlags()
    {
        QFETCH(bool, named);
        QFile original(data("canfd/canfd.asc"));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QString text = QString::fromLatin1(original.readAll());
        if (named)
        {
            const QRegularExpression fdId("( CANFD +\\d+ +[RT]x +[0-9A-F]+x?)");
            QVERIFY(text.contains(fdId));
            text.replace(fdId, "\\1  EngineData_1");
        }

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("canfd.asc");
        QFile out(path);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(text.toLatin1());
        out.close();

        const AscParser::Result expected = AscParser::parseFile(path);
        QVERIFY(expected.errors.isEmpty());
        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::loadWithFilter(filterIndex("CANalyzer Ascii Log"), path, &frames));
        compareFrames(frames, expected.frames);

        QFile truthFile(data("canfd/truth.json"));
        QVERIFY(truthFile.open(QIODevice::ReadOnly));
        const QJsonObject truth = QJsonDocument::fromJson(truthFile.readAll()).object();
        const QJsonArray lengths = truth.value("payload_lengths").toArray();
        QCOMPARE(frames.size(), lengths.size());
        int fd = 0, brs = 0, esi = 0, ext = 0;
        for (int i = 0; i < frames.size(); i++)
        {
            const CANFrame &f = frames[i];
            QCOMPARE(f.payload().size(), lengths[i].toInt());
            QCOMPARE(f.frameType(), QCanBusFrame::DataFrame);
            QVERIFY2(f.hasFlexibleDataRateFormat() == expected.frames[i].hasFlexibleDataRateFormat(),
                     qPrintable(QString("fd of frame %1").arg(i)));
            QVERIFY2(f.hasBitrateSwitch() == expected.frames[i].hasBitrateSwitch(),
                     qPrintable(QString("brs of frame %1").arg(i)));
            QVERIFY2(f.hasErrorStateIndicator() == expected.frames[i].hasErrorStateIndicator(),
                     qPrintable(QString("esi of frame %1").arg(i)));
            QCOMPARE(f.hasExtendedFrameFormat(), expected.frames[i].hasExtendedFrameFormat());
            if (f.hasExtendedFrameFormat()) ext++;
            if (!f.hasFlexibleDataRateFormat()) continue;
            fd++;
            if (f.hasBitrateSwitch()) brs++;
            if (f.hasErrorStateIndicator()) esi++;
        }
        QCOMPARE(fd, truth.value("fd_frames").toInt());
        QCOMPARE(brs, truth.value("brs_frames").toInt());
        QCOMPARE(esi, truth.value("esi_frames").toInt());
        QCOMPARE(ext, truth.value("extended_id_frames").toInt());
    }

    // python-can writes a remote frame as "r <dlc>" with no data bytes. The older loader read
    // missing bytes for it and kept the remote type for every frame after it.
    void ascEntryReadsRemoteFrames()
    {
        QFile original(data("classic/sample.asc"));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QByteArray text = original.readAll();
        // the first VehicleSpeed (0x200) frame becomes a remote request for its 8 bytes
        const QByteArray line = " 0.000000 1  200             Rx   d 8 70 17 00 00 00 00 00 67";
        QCOMPARE(text.count(line), 1);
        text.replace(line, " 0.000000 1  200             Rx   r 8");

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath("remote.asc");
        QFile out(path);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(text);
        out.close();

        const AscParser::Result expected = AscParser::parseFile(path);
        QVERIFY(expected.errors.isEmpty());
        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::loadWithFilter(filterIndex("CANalyzer Ascii Log"), path, &frames));
        compareFrames(frames, expected.frames);

        // classic/truth.json: 3200 frames, of which only the one rewritten is remote
        QCOMPARE(frames.size(), 3200);
        QCOMPARE(frames[1].frameId(), 0x200u);
        QCOMPARE(frames[1].frameType(), QCanBusFrame::RemoteRequestFrame);
        QVERIFY(frames[1].payload().isEmpty());
        for (int i = 0; i < frames.size(); i++)
        {
            if (i == 1) continue;
            QVERIFY2(frames[i].frameType() == QCanBusFrame::DataFrame,
                     qPrintable(QString("type of frame %1").arg(i)));
            QCOMPARE(frames[i].payload().size(), 8);
        }
    }

    void unknownEntryLoadsNothing()
    {
        QVector<CANFrame> frames;
        QVERIFY(!FrameFileIO::loadWithFilter(-1, data("classic/sample.asc"), &frames));
        QVERIFY(!FrameFileIO::loadWithFilter(FrameFileIO::loadFileFilters().size(),
                                             data("classic/sample.asc"), &frames));
        QVERIFY(frames.isEmpty());
    }

    void namedEntryClearsEarlierProblems()
    {
        // garbage.log has bad lines (malformed/truth.json), so autodetect reports them ...
        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::loadWithFilter(0, data("malformed/garbage.log"), &frames));
        QVERIFY(!FrameFileIO::lastLoadProblems().isEmpty());
        // ... and a later load with an older loader, which reports no lines, must not show them again.
        frames.clear();
        QVERIFY(FrameFileIO::loadWithFilter(filterIndex("CANalyzer Binary Log"),
                                            data("classic/sample.blf"), &frames));
        QVERIFY(FrameFileIO::lastLoadProblems().isEmpty());
    }
};

#endif // TST_LOADFILTERS_H
