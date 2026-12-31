#ifndef TST_BOOKMARKS_H
#define TST_BOOKMARKS_H

#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include "ingest/logreader.h"
#include "search/bookmarks.h"
#include "search/framesearch.h"

// Checks that bookmarks on frames of the synthetic logs come back on the same frames
// when the log is read again, and the bookmark list on hand-made frames.
class TestBookmarks : public QObject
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

    static CANFrame frame(qint64 us, quint32 id, int bus, const QByteArray &data)
    {
        CANFrame f;
        f.setFrameId(id);
        f.bus = bus;
        f.setPayload(data);
        f.setTimeStamp(QCanBusFrame::TimeStamp(us / 1000000, us % 1000000));
        return f;
    }

    // The data_pattern query of truth_queries.json: id 0x300 on channel 1, which is bus
    // 1 in most logs. Pass the bus when a log numbers its buses otherwise.
    static FrameSearch::Query patternQuery(int bus = -2)
    {
        const QJsonObject all = queries();
        const QJsonObject truth = all.value("data_pattern").toObject();
        FrameSearch::Query query;
        query.pattern.parse(truth.value("pattern").toString());
        query.anyId = false;
        query.id = quint32(truth.value("id").toInt());
        query.bus = bus == -2 ? all.value("channel").toInt() : bus;
        return query;
    }

    static bool copyFile(const QString &from, const QString &to)
    {
        QFile::remove(to);
        return QFile::copy(from, to);
    }

private slots:
    void truthFileIsReadable()
    {
        QCOMPARE(queries().value("data_pattern").toObject().value("matching_times").toArray().size(), 9);
        QCOMPARE(queries().value("jump_to_time").toObject().value("first_frame_index_in_file").toInt(), 1600);
    }

    // Bookmarks on the nine data_pattern matches come back on the same frames, with
    // their notes, after the log is read again.
    void survivesReopening_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<int>("bus");
        QTest::newRow("asc") << "sample.asc" << 1;
        QTest::newRow("blf") << "sample.blf" << 1;
        QTest::newRow("blf uncompressed") << "sample_uncompressed.blf" << 1;
        // candump names channel 1 can0
        QTest::newRow("candump") << "sample_candump.log" << 0;
        QTest::newRow("trc") << "sample_channel1.trc" << 1;
    }

    void survivesReopening()
    {
        QFETCH(QString, file);
        QFETCH(int, bus);
        QTemporaryDir store;
        QVERIFY(store.isValid());
        const QString path = dataDir() + file;

        QVector<int> hits;
        {
            const LogReader::Result log = LogReader::readFile(path);
            QVERIFY(log.recognised);
            hits = FrameSearch::findAll(log.frames, patternQuery(bus));
            QCOMPARE(hits.size(), 9);
            Bookmarks::BookmarkList list;
            for (int i = 0; i < hits.size(); i++)
                QVERIFY(list.add(log.frames, hits.at(i), QString("match %1").arg(i + 1)));
            QCOMPARE(list.indexes(), hits);
            QString error;
            QVERIFY2(Bookmarks::save(store.path(), path, list, &error), qPrintable(error));
        }

        const LogReader::Result again = LogReader::readFile(path);
        Bookmarks::BookmarkList list;
        QString error;
        QVERIFY2(Bookmarks::load(store.path(), path, &list, &error), qPrintable(error));
        QCOMPARE(list.size(), 9);
        QCOMPARE(list.resolve(again.frames), 9);
        QCOMPARE(list.indexes(), hits);

        const QJsonArray times = queries().value("data_pattern").toObject().value("matching_times").toArray();
        for (int i = 0; i < hits.size(); i++) {
            const CANFrame &f = again.frames.at(list.indexes().at(i));
            QCOMPARE(f.frameId(), 0x300u);
            QCOMPARE(f.bus, bus);
            QCOMPARE(micros(f), qRound64(times.at(i).toDouble() * 1000000.0));
            QCOMPARE(list.note(hits.at(i)), QString("match %1").arg(i + 1));
        }
    }

    // A renamed copy of a log keeps its bookmarks; a changed copy has none.
    void followsContentNotName()
    {
        QTemporaryDir store;
        QTemporaryDir logs;
        QVERIFY(store.isValid() && logs.isValid());
        const QString original = dataDir() + "sample.asc";
        const QString renamed = logs.filePath("renamed.txt");
        const QString changed = logs.filePath("changed.asc");
        QVERIFY(copyFile(original, renamed));
        QVERIFY(copyFile(original, changed));
        {
            QFile f(changed);
            QVERIFY(f.open(QIODevice::Append));
            f.write("\n");
        }

        const LogReader::Result log = LogReader::readFile(original);
        Bookmarks::BookmarkList list;
        QVERIFY(list.add(log.frames, 1600, "jump"));
        QVERIFY(Bookmarks::save(store.path(), original, list));

        QVERIFY(Bookmarks::fingerprint(original) == Bookmarks::fingerprint(renamed));
        QVERIFY(Bookmarks::fingerprint(original) != Bookmarks::fingerprint(changed));

        Bookmarks::BookmarkList fromRenamed;
        QVERIFY(Bookmarks::load(store.path(), renamed, &fromRenamed));
        QCOMPARE(fromRenamed.resolve(LogReader::readFile(renamed).frames), 1);
        QCOMPARE(fromRenamed.indexes(), QVector<int>{1600});
        QCOMPARE(fromRenamed.note(1600), QString("jump"));

        Bookmarks::BookmarkList fromChanged;
        QVERIFY(fromChanged.add(log.frames, 5));
        QVERIFY(Bookmarks::load(store.path(), changed, &fromChanged));
        QVERIFY(fromChanged.isEmpty());
    }

    // Bookmarks made in the full capture move to the same frames in the TRC copy, which
    // holds channel 1 only: the jump_to_time frame goes from index 1600 to 800, and a
    // channel 2 frame is not found.
    void movesToSameFrameInOtherList()
    {
        const QJsonObject jump = queries().value("jump_to_time").toObject();
        const LogReader::Result full = LogReader::readFile(dataDir() + "sample.asc");
        const LogReader::Result channel1 = LogReader::readFile(dataDir() + "sample_channel1.trc");
        QVERIFY(full.recognised && channel1.recognised);

        const int inFile = jump.value("first_frame_index_in_file").toInt();
        const int inChannel1 = jump.value("first_frame_index_in_channel1").toInt();
        QCOMPARE(full.frames.at(inFile).bus, 1);

        int channel2 = -1;
        for (int i = inFile; i < full.frames.size() && channel2 < 0; i++)
            if (full.frames.at(i).bus == 2) channel2 = i;
        QVERIFY(channel2 > inFile);

        Bookmarks::BookmarkList list;
        const QVector<int> hits = FrameSearch::findAll(full.frames, patternQuery());
        for (int i : hits) QVERIFY(list.add(full.frames, i));
        QVERIFY(list.add(full.frames, inFile, "5 s"));
        QVERIFY(list.add(full.frames, channel2, "channel 2"));
        QCOMPARE(list.size(), 11);

        QCOMPARE(list.resolve(channel1.frames), 10);
        QVector<int> expected = FrameSearch::findAll(channel1.frames, patternQuery());
        expected.append(inChannel1);
        std::sort(expected.begin(), expected.end());
        QCOMPARE(list.indexes(), expected);
        QCOMPARE(list.note(inChannel1), QString("5 s"));
        QCOMPARE(micros(channel1.frames.at(inChannel1)), qint64(5000000));

        const Bookmarks::Bookmark &lost = list.items().last();
        QVERIFY(!lost.found);
        QCOMPARE(lost.index, channel2);
        QCOMPARE(lost.note, QString("channel 2"));

        // Back on the full capture, every bookmark is found where it was made.
        QCOMPARE(list.resolve(full.frames), 11);
        QVERIFY(list.contains(inFile));
        QVERIFY(list.contains(channel2));
        QCOMPARE(list.note(channel2), QString("channel 2"));
    }

    void shiftedAndRepeatedFrames()
    {
        const QByteArray a("\x01\x02", 2);
        const QByteArray b("\x03", 1);
        QVector<CANFrame> frames;
        frames << frame(1000, 0x10, 0, a) << frame(2000, 0x20, 0, b)
               << frame(2000, 0x20, 0, b) << frame(3000, 0x30, 1, a);

        Bookmarks::BookmarkList list;
        QVERIFY(list.add(frames, 1));
        QVERIFY(list.add(frames, 2));
        QVERIFY(list.add(frames, 3, "last"));
        QVERIFY(!list.add(frames, 4));
        QVERIFY(!list.add(frames, -1));
        QCOMPARE(list.size(), 3);

        // Two frames put in front: every bookmark moves by two.
        QVector<CANFrame> shifted;
        shifted << frame(500, 0x01, 0, b) << frame(600, 0x02, 0, b) << frames;
        QCOMPARE(list.resolve(shifted), 3);
        QCOMPARE(list.indexes(), (QVector<int>{3, 4, 5}));
        QCOMPARE(list.note(5), QString("last"));

        // One of the two repeated frames gone: only one bookmark can stay on it.
        QVector<CANFrame> fewer;
        fewer << frames.at(0) << frames.at(1) << frames.at(3);
        QCOMPARE(list.resolve(fewer), 2);
        QCOMPARE(list.indexes(), (QVector<int>{1, 2}));
        QVERIFY(!list.items().last().found);

        // Same time and id, but other data or bus or format: not the same frame.
        QVector<CANFrame> other = frames;
        other[3].setPayload(b);
        other[1].bus = 1;
        other[2].setExtendedFrameFormat(true);
        QCOMPARE(list.resolve(other), 0);
        QCOMPARE(list.resolve(frames), 3);
        QCOMPARE(list.indexes(), (QVector<int>{1, 2, 3}));
    }

    void addRemoveAndStep()
    {
        QVector<CANFrame> frames;
        for (int i = 0; i < 10; i++) frames << frame(i * 1000, 0x100 + i, 0, QByteArray(1, char(i)));

        Bookmarks::BookmarkList list;
        QCOMPARE(list.next(-1), -1);
        QVERIFY(list.add(frames, 7));
        QVERIFY(list.add(frames, 2, "first"));
        QVERIFY(list.add(frames, 5));
        QCOMPARE(list.indexes(), (QVector<int>{2, 5, 7}));
        QVERIFY(list.add(frames, 2, "again"));
        QCOMPARE(list.size(), 3);
        QCOMPARE(list.note(2), QString("again"));
        QVERIFY(list.setNote(5, "five"));
        QVERIFY(!list.setNote(6, "six"));

        QCOMPARE(list.next(-1), 2);
        QCOMPARE(list.next(2), 5);
        QCOMPARE(list.next(6), 7);
        QCOMPARE(list.next(7), -1);
        QCOMPARE(list.next(10, false), 7);
        QCOMPARE(list.next(5, false), 2);
        QCOMPARE(list.next(2, false), -1);

        QVERIFY(list.remove(5));
        QVERIFY(!list.remove(5));
        QVERIFY(!list.contains(5));
        QCOMPARE(list.next(2), 7);
    }

    void jsonRoundTrip()
    {
        QVector<CANFrame> frames;
        frames << frame(0, 0x7FF, 0, QByteArray());
        frames << frame(4294967296LL * 1000, 0x1FFFFFFF, 3, QByteArray(64, '\xA5'));
        frames.last().setExtendedFrameFormat(true);
        frames.last().setFlexibleDataRateFormat(true);
        frames << frame(12345678, 0x123, 1, QByteArray());
        frames.last().setFrameType(QCanBusFrame::RemoteRequestFrame);
        frames << frame(12345679, 0, 2, QByteArray("\x04\x00", 2));
        frames.last().setFrameType(QCanBusFrame::ErrorFrame);

        Bookmarks::BookmarkList list;
        for (int i = 0; i < frames.size(); i++)
            QVERIFY(list.add(frames, i, i == 1 ? QString::fromUtf8("Drehzahl \xC3\xBC 100 %") : QString()));

        Bookmarks::BookmarkList back;
        QString error;
        QVERIFY2(back.fromJson(list.toJson(), &error), qPrintable(error));
        QCOMPARE(back.size(), 4);
        QCOMPARE(back.resolve(frames), 4);
        QCOMPARE(back.note(1), QString::fromUtf8("Drehzahl \xC3\xBC 100 %"));
        for (int i = 0; i < 4; i++) {
            QVERIFY(back.items().at(i).sameFrame(frames.at(i)));
            QCOMPARE(back.items().at(i).type, frames.at(i).frameType());
        }

        // A bookmark not found keeps that state and its position through a save.
        QVERIFY(back.resolve(QVector<CANFrame>{frames.at(0)}) == 1);
        Bookmarks::BookmarkList kept;
        QVERIFY(kept.fromJson(back.toJson()));
        QCOMPARE(kept.indexes(), QVector<int>{0});
        QCOMPARE(kept.size(), 4);
        QCOMPARE(kept.resolve(frames), 4);
    }

    void badJsonIsRefused_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<QString>("message");
        QTest::newRow("format") << "format" << QJsonValue("other") << "not a bookmark file";
        QTest::newRow("version") << "version" << QJsonValue(2) << "bookmark file version 2 is not supported";
        QTest::newRow("index") << "index" << QJsonValue(-3) << "bookmark 2: no frame position";
        QTest::newRow("time") << "time_us" << QJsonValue("12x") << "bookmark 2: bad time";
        QTest::newRow("id") << "id" << QJsonValue(qint64(0x20000000)) << "bookmark 2: bad id";
        QTest::newRow("bus") << "bus" << QJsonValue("one") << "bookmark 2: bad bus";
        QTest::newRow("type") << "type" << QJsonValue("fd") << "bookmark 2: bad frame type";
        QTest::newRow("odd data") << "data" << QJsonValue("ABC") << "bookmark 2: bad data";
        QTest::newRow("data not hex") << "data" << QJsonValue("ZZ") << "bookmark 2: bad data";
    }

    void badJsonIsRefused()
    {
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QFETCH(QString, message);

        QVector<CANFrame> frames;
        frames << frame(1000, 0x10, 0, QByteArray(2, '\x11')) << frame(2000, 0x20, 0, QByteArray(2, '\x22'));
        Bookmarks::BookmarkList list;
        QVERIFY(list.add(frames, 0));
        QVERIFY(list.add(frames, 1));
        QJsonObject json = list.toJson();
        if (key == "format" || key == "version") {
            json[key] = value;
        } else {
            QJsonArray items = json.value("bookmarks").toArray();
            QJsonObject item = items.at(1).toObject();
            item[key] = value;
            items[1] = item;
            json["bookmarks"] = items;
        }

        Bookmarks::BookmarkList target;
        QVERIFY(target.add(frames, 1, "keep"));
        QString error;
        QVERIFY(!target.fromJson(json, &error));
        QCOMPARE(error, message);
        QCOMPARE(target.size(), 1);
        QCOMPARE(target.note(1), QString("keep"));
    }

    void storeFiles()
    {
        QTemporaryDir store;
        QVERIFY(store.isValid());
        const QString log = dataDir() + "sample_candump.log";
        const QString file = Bookmarks::storeFile(store.path(), Bookmarks::fingerprint(log));
        QVERIFY(file.startsWith(store.path()));
        QVERIFY(file.endsWith(".json"));

        // Nothing saved yet: an empty list.
        const LogReader::Result read = LogReader::readFile(log);
        Bookmarks::BookmarkList list;
        QVERIFY(list.add(read.frames, 3));
        QString error;
        QVERIFY(Bookmarks::load(store.path(), log, &list, &error));
        QVERIFY(list.isEmpty());

        // Saving into a folder that does not exist yet creates it.
        const QString nested = store.filePath("a/b");
        QVERIFY(list.add(read.frames, 3));
        QVERIFY(Bookmarks::save(nested, log, list, &error));
        QVERIFY(QFile::exists(Bookmarks::storeFile(nested, Bookmarks::fingerprint(log))));
        {
            QFile saved(Bookmarks::storeFile(nested, Bookmarks::fingerprint(log)));
            QVERIFY(saved.open(QIODevice::ReadOnly));
            const QJsonObject json = QJsonDocument::fromJson(saved.readAll()).object();
            QCOMPARE(json.value("log_name").toString(), QString("sample_candump.log"));
        }

        // A damaged store file is reported and the list is left as it was.
        {
            QFile damaged(Bookmarks::storeFile(nested, Bookmarks::fingerprint(log)));
            QVERIFY(damaged.open(QIODevice::WriteOnly));
            damaged.write("{ \"format\": ");
        }
        Bookmarks::BookmarkList other;
        QVERIFY(other.add(read.frames, 9, "keep"));
        QVERIFY(!Bookmarks::load(nested, log, &other, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(other.note(9), QString("keep"));

        // Saving an empty list removes the file.
        QVERIFY(Bookmarks::save(nested, log, Bookmarks::BookmarkList(), &error));
        QVERIFY(!QFile::exists(Bookmarks::storeFile(nested, Bookmarks::fingerprint(log))));

        // A log that cannot be read has no fingerprint.
        const QString missing = store.filePath("missing.asc");
        QVERIFY(Bookmarks::fingerprint(missing).isEmpty());
        QVERIFY(!Bookmarks::save(store.path(), missing, list, &error));
        QVERIFY(error.contains("missing.asc"));
        QVERIFY(!Bookmarks::load(store.path(), missing, &list, &error));
        QCOMPARE(list.size(), 1);
    }

    // Logs over two megabytes are told apart by their last megabyte too.
    void fingerprintOfLargeFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QByteArray body(3 * 1024 * 1024, 'x');
        auto write = [&dir](const QString &name, const QByteArray &bytes) {
            QFile f(dir.filePath(name));
            f.open(QIODevice::WriteOnly);
            f.write(bytes);
            return dir.filePath(name);
        };
        const QString a = write("a", body);
        body[body.size() - 10] = 'y';
        const QString b = write("b", body);
        body[body.size() - 10] = 'x';
        body[body.size() / 2] = 'y';
        const QString c = write("c", body);
        QCOMPARE(Bookmarks::fingerprint(a).size(), 32);
        QVERIFY(Bookmarks::fingerprint(a) != Bookmarks::fingerprint(b));
        // A change in the middle of a large file is not seen; only its ends are read.
        QVERIFY(Bookmarks::fingerprint(a) == Bookmarks::fingerprint(c));
    }
};

#endif // TST_BOOKMARKS_H
