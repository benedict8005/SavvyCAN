#ifndef TST_SEARCHPANEL_H
#define TST_SEARCHPANEL_H

#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include "ingest/logreader.h"
#include "search/searchpanel.h"

// Issue #3: the search panel of the main window. Typing an id, bus and data pattern and
// pressing Find must give the frames of the data_pattern query in
// classic/truth_queries.json, step through them with Next and Previous, and carry on
// over frames added as traffic comes in.
class TestSearchPanel : public QObject
{
    Q_OBJECT

    static QString dataDir()
    {
        return QFileInfo(QString::fromUtf8(__FILE__)).absolutePath() + "/data/synthetic/";
    }

    static qint64 micros(const CANFrame &frame)
    {
        return frame.timeStamp().seconds() * 1000000 + frame.timeStamp().microSeconds();
    }

    // Matching times of the data_pattern query, in microseconds.
    QVector<qint64> truthTimes() const
    {
        QVector<qint64> out;
        for (const QJsonValue &v : truth.value("matching_times").toArray())
            out.append(qRound64(v.toDouble() * 1000000.0));
        return out;
    }

    // Types the query into the panel's fields, as the user would.
    static void fill(SearchPanel &panel, const QString &id, int bus, const QString &pattern)
    {
        QLineEdit *idEdit = panel.findChild<QLineEdit *>("searchId");
        QLineEdit *patternEdit = panel.findChild<QLineEdit *>("searchPattern");
        QSpinBox *busBox = panel.findChild<QSpinBox *>("searchBus");
        QVERIFY(idEdit && patternEdit && busBox);
        idEdit->clear();
        QTest::keyClicks(idEdit, id);
        patternEdit->clear();
        QTest::keyClicks(patternEdit, pattern);
        busBox->setValue(bus);
    }

    static void click(SearchPanel &panel, const char *name)
    {
        QPushButton *button = panel.findChild<QPushButton *>(name);
        QVERIFY(button);
        QTest::mouseClick(button, Qt::LeftButton);
    }

    static bool waitDone(SearchPanel &panel, QSignalSpy &done, int expected)
    {
        if (done.count() < expected && !done.wait(30000)) return false;
        return done.count() == expected && !panel.isSearching();
    }

    QVector<CANFrame> frames;
    QJsonObject truth;
    QString pattern;
    int channel = 0;

private slots:
    void initTestCase()
    {
        QFile file(dataDir() + "classic/truth_queries.json");
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object();
        truth = all.value("data_pattern").toObject();
        pattern = truth.value("pattern").toString();
        channel = all.value("channel").toInt();
        QCOMPARE(truth.value("id").toInt(), 0x300);
        QCOMPARE(truthTimes().size(), 9);

        const LogReader::Result log = LogReader::readFile(dataDir() + "classic/sample.asc");
        QVERIFY(log.opened && log.recognised);
        frames = log.frames;
        QCOMPARE(frames.size(), 3200);
    }

    // Find gives the nine frames of the truth file and goes to the first one.
    void findsTruthFrames()
    {
        SearchPanel panel;
        panel.setFrames(frames);
        QSignalSpy done(&panel, &SearchPanel::searchFinished);
        QSignalSpy chosen(&panel, &SearchPanel::frameChosen);
        fill(panel, "300", channel, pattern);
        click(panel, "searchFind");
        QVERIFY(waitDone(panel, done, 1));

        QVector<qint64> times;
        for (int i : panel.matches()) {
            QCOMPARE(frames.at(i).frameId(), 0x300u);
            QCOMPARE(frames.at(i).bus, channel);
            times.append(micros(frames.at(i)));
        }
        QCOMPARE(times, truthTimes());
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.at(0).at(0).toInt(), panel.matches().first());
        QCOMPARE(panel.statusText(), QString("Match 1 of 9"));
    }

    // Next and Previous walk the matches in order and stop at the ends.
    void stepsThroughMatches()
    {
        SearchPanel panel;
        panel.setFrames(frames);
        QSignalSpy done(&panel, &SearchPanel::searchFinished);
        fill(panel, "0x300", channel, pattern);
        QVERIFY(panel.find());
        QVERIFY(waitDone(panel, done, 1));
        const QVector<int> hits = panel.matches();
        QCOMPARE(hits.size(), 9);

        QSignalSpy chosen(&panel, &SearchPanel::frameChosen);
        for (int k = 1; k < hits.size(); k++) {
            click(panel, "searchNext");
            QCOMPARE(panel.currentFrame(), hits.at(k));
            QCOMPARE(panel.statusText(), QString("Match %1 of 9").arg(k + 1));
        }
        QCOMPARE(chosen.count(), 8);
        QVERIFY(!panel.findNext());
        QCOMPARE(panel.currentFrame(), hits.last());
        QCOMPARE(panel.statusText(), QString("No more matches after this frame"));

        for (int k = hits.size() - 2; k >= 0; k--) {
            click(panel, "searchPrevious");
            QCOMPARE(panel.currentFrame(), hits.at(k));
        }
        QVERIFY(!panel.findPrevious());
        QCOMPARE(panel.currentFrame(), hits.first());
        QCOMPARE(chosen.count(), 16);

        // From a frame the user picked between matches, Next goes to the one after it.
        panel.setCurrentFrame(hits.at(4) - 1);
        QVERIFY(panel.findNext());
        QCOMPARE(panel.currentFrame(), hits.at(4));
        panel.setCurrentFrame(hits.at(4) + 1);
        QVERIFY(panel.findPrevious());
        QCOMPARE(panel.currentFrame(), hits.at(4));
    }

    // Find starts from the frame the user is on.
    void findStartsAtCurrentFrame()
    {
        SearchPanel panel;
        panel.setFrames(frames);
        QSignalSpy done(&panel, &SearchPanel::searchFinished);
        fill(panel, "300", channel, pattern);
        QVERIFY(panel.find());
        QVERIFY(waitDone(panel, done, 1));
        const QVector<int> hits = panel.matches();

        panel.setCurrentFrame(hits.at(6) - 1);
        QVERIFY(panel.find());
        QVERIFY(waitDone(panel, done, 2));
        QCOMPARE(panel.currentFrame(), hits.at(6));
        QCOMPARE(panel.statusText(), QString("Match 7 of 9"));

        // Past the last match it goes back to the first.
        panel.setCurrentFrame(hits.last() + 1);
        QVERIFY(panel.find());
        QVERIFY(waitDone(panel, done, 3));
        QCOMPARE(panel.currentFrame(), hits.first());
    }

    // The bus field narrows the search: on any bus the pattern also matches the five
    // 0x300 frames of channel 2 at 0.003 to 0.403 s, worked out from the ASC file.
    void busFieldNarrows()
    {
        SearchPanel panel;
        panel.setFrames(frames);
        QSignalSpy done(&panel, &SearchPanel::searchFinished);
        fill(panel, "300", -1, pattern);
        QVERIFY(panel.find());
        QVERIFY(waitDone(panel, done, 1));
        QCOMPARE(panel.matches().size(), 14);
        int other = 0;
        for (int i : panel.matches()) if (frames.at(i).bus == 2) other++;
        QCOMPARE(other, 5);

        // An empty id field searches every id; only 0x300 holds this pattern here.
        fill(panel, "", channel, pattern);
        QVERIFY(panel.find());
        QVERIFY(waitDone(panel, done, 2));
        QCOMPARE(panel.matches().size(), 9);
    }

    // Text that cannot be read is refused with the reason and starts no search.
    void refusesBadText()
    {
        SearchPanel panel;
        panel.setFrames(frames);
        QSignalSpy done(&panel, &SearchPanel::searchFinished);

        fill(panel, "300", channel, "0A G1");
        QVERIFY(!panel.find());
        QVERIFY(panel.statusText().startsWith("Data: byte 2"));
        QVERIFY(!panel.isSearching());

        fill(panel, "XYZ", channel, pattern);
        QVERIFY(!panel.find());
        QVERIFY(panel.statusText().startsWith("Id: \"XYZ\""));

        fill(panel, "20000000", channel, pattern);
        QVERIFY(!panel.find());
        QVERIFY(panel.statusText().startsWith("Id:"));

        QVERIFY(!panel.findNext());
        QCOMPARE(panel.statusText(), QString("Press Find first"));
        QTest::qWait(50);
        QCOMPARE(done.count(), 0);

        fill(panel, "301", channel, pattern);
        QVERIFY(panel.find());
        QVERIFY(waitDone(panel, done, 1));
        QVERIFY(panel.matches().isEmpty());
        QCOMPARE(panel.statusText(), QString("No matches"));
        QVERIFY(!panel.findNext());
    }

    // Frames captured after the search are searched too, and only those: the four
    // matches before 5.0 s first, then all nine once the rest of the capture comes in.
    void carriesOnOverNewFrames()
    {
        const qint64 cut = 5000000;
        int split = 0;
        while (split < frames.size() && micros(frames.at(split)) < cut) split++;

        SearchPanel panel;
        panel.setFrames(frames.mid(0, split));
        QSignalSpy done(&panel, &SearchPanel::searchFinished);
        QSignalSpy chosen(&panel, &SearchPanel::frameChosen);
        fill(panel, "300", channel, pattern);
        QVERIFY(panel.find());
        QVERIFY(waitDone(panel, done, 1));
        QCOMPARE(panel.matches().size(), 4);
        QCOMPARE(chosen.count(), 1);
        const int first = panel.currentFrame();

        panel.extendFrames(frames);
        QVERIFY(waitDone(panel, done, 2));
        QVector<qint64> times;
        for (int i : panel.matches()) times.append(micros(frames.at(i)));
        QCOMPARE(times, truthTimes());
        // The user stays where they were.
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(panel.currentFrame(), first);
        QCOMPARE(panel.statusText(), QString("Match 1 of 9"));

        // A new list drops the matches, since its positions are not those of the old one.
        panel.setFrames(frames.mid(split));
        QVERIFY(panel.matches().isEmpty());
        QCOMPARE(panel.statusText(), QString());
    }

    // Frames added while the search still runs are searched once it is done.
    void newFramesDuringSearch()
    {
        QVector<CANFrame> many;
        for (int c = 0; c < 200; c++) many += frames;   // 640 000 frames
        SearchPanel panel;
        panel.setFrames(many);
        QSignalSpy done(&panel, &SearchPanel::searchFinished);
        fill(panel, "300", channel, pattern);
        QVERIFY(panel.find());
        QVector<CANFrame> more = many + frames;
        panel.extendFrames(more);
        QVERIFY(waitDone(panel, done, 1));
        QCOMPARE(panel.matches().size(), 201 * 9);
    }
};

#endif // TST_SEARCHPANEL_H
