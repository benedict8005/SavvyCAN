#ifndef BOOKMARKS_H
#define BOOKMARKS_H

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>
#include "can_structs.h"

// Bookmarks on frames of a log, kept so that they come back when the same log is opened
// again. Nothing here touches the user interface.
namespace Bookmarks
{
    // One bookmarked frame. The frame's time, id, bus, type and data are kept with its
    // position, so it can be found again even if the frames are read back in a
    // different order or with frames added or left out.
    struct Bookmark
    {
        int index = -1;        // position in the frame list
        bool found = true;     // false when resolve() could not find the frame again
        qint64 timeMicros = 0;
        quint32 id = 0;
        int bus = 0;
        bool extended = false;
        QCanBusFrame::FrameType type = QCanBusFrame::DataFrame;
        QByteArray payload;
        QString note;

        // True when the frame has the time, id, bus, id format, type and data kept here.
        bool sameFrame(const CANFrame &frame) const;
    };

    // The bookmarks of one log, in frame order. Bookmarks that were not found again
    // after reopening come after the others and keep the position they had.
    class BookmarkList
    {
    public:
        // Bookmarks the frame at index. A frame already bookmarked keeps its bookmark
        // and gets the new note. Returns false when index is outside the list.
        bool add(const QVector<CANFrame> &frames, int index, const QString &note = QString());

        // Removes the bookmark on the frame at index. Returns false when there is none.
        bool remove(int index);

        bool contains(int index) const;
        QString note(int index) const;
        bool setNote(int index, const QString &note);

        void clear() { marks.clear(); }
        bool isEmpty() const { return marks.isEmpty(); }
        int size() const { return marks.size(); }
        const QVector<Bookmark> &items() const { return marks; }

        // Indexes of the bookmarked frames that were found, in frame order.
        QVector<int> indexes() const;

        // Index of the next bookmarked frame after (forward) or before (backward) the
        // frame at index from, or -1 when there is none. Pass from = -1 to start before
        // the first frame.
        int next(int from, bool forward = true) const;

        // Finds every bookmark again in a list of frames read back from the log. A
        // bookmark keeps its position when the frame there is the same; otherwise it
        // moves to the same frame nearest to that position, and when there is none it
        // is marked as not found. Two bookmarks never end on the same frame. Returns the
        // number of bookmarks found.
        int resolve(const QVector<CANFrame> &frames);

        QJsonObject toJson() const;

        // Reads bookmarks written by toJson(). On failure keeps the current bookmarks,
        // returns false and, when error is given, says what is wrong.
        bool fromJson(const QJsonObject &json, QString *error = nullptr);

    private:
        void sort();
        int find(int index) const;

        QVector<Bookmark> marks;
    };

    // Identifies a log by its content: its size and the first and last megabyte, so a
    // log keeps its bookmarks when it is renamed or moved, but not when it changes.
    // Returns an empty array when the file cannot be read.
    QByteArray fingerprint(const QString &logPath);

    // Where bookmarks are kept by default: a "bookmarks" folder in the application's
    // data folder.
    QString defaultStoreDir();

    // The file in storeDir that holds the bookmarks of the log with this fingerprint.
    QString storeFile(const QString &storeDir, const QByteArray &fingerprint);

    // Saves the bookmarks of the log at logPath into storeDir. An empty list removes the
    // saved file. On failure returns false and, when error is given, says why.
    bool save(const QString &storeDir, const QString &logPath, const BookmarkList &list,
              QString *error = nullptr);

    // Loads the bookmarks saved for the log at logPath. A log with no saved bookmarks
    // gives an empty list. The bookmarks still need resolve() against the frames read
    // from the log. On failure leaves list as it was, returns false and, when error is
    // given, says why.
    bool load(const QString &storeDir, const QString &logPath, BookmarkList *list,
              QString *error = nullptr);
}

#endif // BOOKMARKS_H
