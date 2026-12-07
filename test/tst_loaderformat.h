#ifndef TST_LOADERFORMAT_H
#define TST_LOADERFORMAT_H

#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "framefileio.h"
#include "ingest/logformat.h"

// The file loader tells the user which format it found, from the content of the file.
class TestLoaderFormat : public QObject
{
    Q_OBJECT

    static QString data(const QString &relative)
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
            + "/data/synthetic/" + relative;
    }

private slots:
    void messageNamesTheFormat_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("message");
        QTest::newRow("asc") << "classic/sample.asc" << "Found format: Vector ASC";
        QTest::newRow("blf") << "classic/sample.blf" << "Found format: Vector BLF";
    }
    void messageNamesTheFormat()
    {
        QFETCH(QString, file);
        QFETCH(QString, message);
        QCOMPARE(FrameFileIO::detectedFormatMessage(data(file)), message);
    }

    void extensionIsIgnored()
    {
        // candump content stored under a .dat name
        QCOMPARE(FrameFileIO::detectedFormatMessage(data("malformed/wrong_extension.dat")),
                 QString("Found format: ") + LogFormat::name(LogFormat::Candump));
    }

    void badCandumpLinesAreReported()
    {
        QFile truthFile(data("malformed/truth.json"));
        QVERIFY(truthFile.open(QIODevice::ReadOnly));
        const QJsonObject truth = QJsonDocument::fromJson(truthFile.readAll()).object()
                                      .value("garbage.log").toObject();
        const QJsonArray lines = truth.value("bad_line_numbers").toArray();
        const QJsonArray reasons = truth.value("problems").toArray();
        QStringList expected;
        for (int i = 0; i < lines.size(); i++)
            expected << QString("line %1: %2").arg(lines[i].toInt()).arg(reasons[i].toString());

        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("malformed/garbage.log"), &frames));
        QCOMPARE(frames.size(), truth.value("valid_frames").toInt());
        QCOMPARE(FrameFileIO::lastLoadProblems(),
                 QString("%1 problems: ").arg(lines.size()) + expected.join("; "));
    }

    void badAscLinesAreReported()
    {
        QFile truthFile(data("malformed/truth.json"));
        QVERIFY(truthFile.open(QIODevice::ReadOnly));
        const QJsonObject truth = QJsonDocument::fromJson(truthFile.readAll()).object()
                                      .value("bad_lines.asc").toObject();
        const QJsonArray lines = truth.value("bad_line_numbers").toArray();
        const QJsonArray reasons = truth.value("problems").toArray();
        QStringList expected;
        for (int i = 0; i < lines.size(); i++)
            expected << QString("line %1: %2").arg(lines[i].toInt()).arg(reasons[i].toString());

        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("malformed/bad_lines.asc"), &frames));
        QCOMPARE(frames.size(), truth.value("valid_frames").toInt());
        QCOMPARE(FrameFileIO::lastLoadProblems(),
                 QString("%1 problems: ").arg(lines.size()) + expected.join("; "));
    }

    void badCsvLinesAreReported()
    {
        QFile truthFile(data("malformed/truth.json"));
        QVERIFY(truthFile.open(QIODevice::ReadOnly));
        const QJsonObject truth = QJsonDocument::fromJson(truthFile.readAll()).object()
                                      .value("missing_columns.csv").toObject();
        const QJsonArray lines = truth.value("bad_line_numbers").toArray();

        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("malformed/missing_columns.csv"), &frames));
        QCOMPARE(frames.size(), truth.value("valid_frames").toInt());
        const QString report = FrameFileIO::lastLoadProblems();
        QVERIFY2(report.startsWith(QString("%1 problems: ").arg(lines.size())), qPrintable(report));
        for (int i = 0; i < lines.size(); i++)
            QVERIFY2(report.contains(QString("line %1:").arg(lines[i].toInt())), qPrintable(report));
    }

    void badTrcRowsAreReported()
    {
        QFile good(data("classic/sample_channel1.trc"));
        QVERIFY(good.open(QIODevice::ReadOnly));
        QByteArray text = good.readAll();
        QVector<CANFrame> clean;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("classic/sample_channel1.trc"), &clean));
        QVERIFY(!clean.isEmpty());
        QVERIFY(FrameFileIO::lastLoadProblems().isEmpty());

        // damage the last row: it must be reported by number and dropped
        QList<QByteArray> rows = text.split('\n');
        while (rows.last().trimmed().isEmpty()) rows.removeLast();
        const int lastLine = rows.size();
        rows.last() = "garbage";
        QTemporaryFile file;
        QVERIFY(file.open());
        file.write(rows.join('\n') + "\n");
        file.close();
        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(file.fileName(), &frames));
        QCOMPARE(frames.size(), clean.size() - 1);
        const QString report = FrameFileIO::lastLoadProblems();
        QVERIFY2(report.startsWith("1 problem: line " + QString::number(lastLine) + ":"),
                 qPrintable(report));
    }

    void autodetectedCanFdAscKeepsItsFlags()
    {
        QFile truthFile(data("canfd/truth.json"));
        QVERIFY(truthFile.open(QIODevice::ReadOnly));
        const QJsonObject truth = QJsonDocument::fromJson(truthFile.readAll()).object();

        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("canfd/canfd.asc"), &frames));
        QCOMPARE(frames.size(), truth.value("frames").toInt());
        int fd = 0, brs = 0, esi = 0;
        for (const CANFrame &frame : frames)
        {
            if (frame.hasFlexibleDataRateFormat()) fd++;
            if (frame.hasBitrateSwitch()) brs++;
            if (frame.hasErrorStateIndicator()) esi++;
        }
        QCOMPARE(fd, truth.value("fd_frames").toInt());
        QCOMPARE(brs, truth.value("brs_frames").toInt());
        QCOMPARE(esi, truth.value("esi_frames").toInt());
        QVERIFY(FrameFileIO::lastLoadProblems().isEmpty());
    }

    void headerOnlyAscReportsNothing()
    {
        QVector<CANFrame> frames;
        FrameFileIO::autoDetectLoadFile(data("malformed/header_only.asc"), &frames);
        QVERIFY(frames.isEmpty());
        QVERIFY(FrameFileIO::lastLoadProblems().isEmpty());
    }

    void cleanLoadClearsEarlierProblems()
    {
        QVector<CANFrame> bad;
        FrameFileIO::autoDetectLoadFile(data("malformed/garbage.log"), &bad);
        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(data("malformed/wrong_extension.dat"), &frames));
        QCOMPARE(frames.size(), 100); // malformed/truth.json
        QVERIFY(FrameFileIO::lastLoadProblems().isEmpty());
    }

    void expandedCandumpStillLoads()
    {
        // the long "candump" screen format is only understood by the older loader
        QTemporaryFile file;
        QVERIFY(file.open());
        file.write("(1.500000) can1 7A8 [8] F4 DC D1 83 0E 02 00 00\n"
                   "(1.600000) can1 7A8 [2] 01 02\n");
        file.close();
        QVector<CANFrame> frames;
        QVERIFY(FrameFileIO::autoDetectLoadFile(file.fileName(), &frames));
        QCOMPARE(frames.size(), 2);
        QCOMPARE(frames[1].payload(), QByteArray::fromHex("0102"));
        QVERIFY(FrameFileIO::lastLoadProblems().isEmpty());
    }

    void unknownOrMissingGivesNoMessage()
    {
        QVERIFY(FrameFileIO::detectedFormatMessage(data("does/not/exist.log")).isEmpty());
        QTemporaryFile junk;
        QVERIFY(junk.open());
        junk.write("this is not a can log\n");
        junk.close();
        QVERIFY(FrameFileIO::detectedFormatMessage(junk.fileName()).isEmpty());
    }
};

#endif // TST_LOADERFORMAT_H
