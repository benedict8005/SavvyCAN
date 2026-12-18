#ifndef TST_LOADFILTERS_H
#define TST_LOADFILTERS_H

#include <QtTest>
#include "framefileio.h"
#include "ingest/ascparser.h"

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
