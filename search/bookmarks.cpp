#include "bookmarks.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

namespace Bookmarks
{

static const char formatName[] = "savvycan-bookmarks";
static const int formatVersion = 1;

static qint64 frameMicros(const CANFrame &frame)
{
    return qint64(frame.timeStamp().seconds()) * 1000000 + frame.timeStamp().microSeconds();
}

static QString typeName(QCanBusFrame::FrameType type)
{
    switch (type) {
    case QCanBusFrame::RemoteRequestFrame: return "remote";
    case QCanBusFrame::ErrorFrame: return "error";
    default: return "data";
    }
}

static bool typeFromName(const QString &name, QCanBusFrame::FrameType *type)
{
    if (name == "data") *type = QCanBusFrame::DataFrame;
    else if (name == "remote") *type = QCanBusFrame::RemoteRequestFrame;
    else if (name == "error") *type = QCanBusFrame::ErrorFrame;
    else return false;
    return true;
}

bool Bookmark::sameFrame(const CANFrame &frame) const
{
    return frameMicros(frame) == timeMicros
        && frame.frameId() == id
        && frame.bus == bus
        && frame.hasExtendedFrameFormat() == extended
        && frame.frameType() == type
        && frame.payload() == payload;
}

void BookmarkList::sort()
{
    std::stable_sort(marks.begin(), marks.end(), [](const Bookmark &a, const Bookmark &b) {
        if (a.found != b.found) return a.found;
        return a.index < b.index;
    });
}

int BookmarkList::find(int index) const
{
    for (int i = 0; i < marks.size(); i++) {
        if (marks.at(i).found && marks.at(i).index == index) return i;
    }
    return -1;
}

bool BookmarkList::add(const QVector<CANFrame> &frames, int index, const QString &note)
{
    if (index < 0 || index >= frames.size()) return false;
    const int existing = find(index);
    if (existing >= 0) {
        marks[existing].note = note;
        return true;
    }
    const CANFrame &frame = frames.at(index);
    Bookmark mark;
    mark.index = index;
    mark.timeMicros = frameMicros(frame);
    mark.id = frame.frameId();
    mark.bus = frame.bus;
    mark.extended = frame.hasExtendedFrameFormat();
    mark.type = frame.frameType();
    mark.payload = frame.payload();
    mark.note = note;
    marks.append(mark);
    sort();
    return true;
}

bool BookmarkList::remove(int index)
{
    const int i = find(index);
    if (i < 0) return false;
    marks.remove(i);
    return true;
}

bool BookmarkList::contains(int index) const
{
    return find(index) >= 0;
}

QString BookmarkList::note(int index) const
{
    const int i = find(index);
    return i < 0 ? QString() : marks.at(i).note;
}

bool BookmarkList::setNote(int index, const QString &note)
{
    const int i = find(index);
    if (i < 0) return false;
    marks[i].note = note;
    return true;
}

QVector<int> BookmarkList::indexes() const
{
    QVector<int> result;
    for (const Bookmark &mark : marks) {
        if (mark.found) result.append(mark.index);
    }
    return result;
}

int BookmarkList::next(int from, bool forward) const
{
    if (forward) {
        for (const Bookmark &mark : marks) {
            if (mark.found && mark.index > from) return mark.index;
        }
    } else {
        for (int i = marks.size() - 1; i >= 0; i--) {
            if (marks.at(i).found && marks.at(i).index < from) return marks.at(i).index;
        }
    }
    return -1;
}

int BookmarkList::resolve(const QVector<CANFrame> &frames)
{
    QSet<int> taken;
    QVector<int> lost;
    // Bookmarks whose frame is still at the same position keep it.
    for (int i = 0; i < marks.size(); i++) {
        Bookmark &mark = marks[i];
        const int at = mark.index;
        if (at >= 0 && at < frames.size() && !taken.contains(at) && mark.sameFrame(frames.at(at))) {
            mark.found = true;
            taken.insert(at);
        } else {
            lost.append(i);
        }
    }

    if (!lost.isEmpty()) {
        // One pass over the frames collects the candidates for every lost bookmark.
        QHash<qint64, QVector<int>> wanted; // frame time -> lost bookmarks with that time
        for (int i : lost) wanted[marks.at(i).timeMicros].append(i);
        QHash<int, QVector<int>> candidates; // bookmark -> matching frame indexes
        for (int f = 0; f < frames.size(); f++) {
            auto it = wanted.constFind(frameMicros(frames.at(f)));
            if (it == wanted.constEnd()) continue;
            for (int i : it.value()) {
                if (marks.at(i).sameFrame(frames.at(f))) candidates[i].append(f);
            }
        }
        for (int i : lost) {
            Bookmark &mark = marks[i];
            int best = -1;
            for (int f : candidates.value(i)) {
                if (taken.contains(f)) continue;
                if (best < 0 || qAbs(qint64(f) - mark.index) < qAbs(qint64(best) - mark.index)) best = f;
            }
            mark.found = best >= 0;
            if (best >= 0) {
                mark.index = best;
                taken.insert(best);
            }
        }
    }

    sort();
    return taken.size();
}

QJsonObject BookmarkList::toJson() const
{
    QJsonArray list;
    for (const Bookmark &mark : marks) {
        QJsonObject item;
        item["index"] = mark.index;
        item["found"] = mark.found;
        item["time_us"] = QString::number(mark.timeMicros);
        item["id"] = qint64(mark.id);
        item["bus"] = mark.bus;
        item["extended"] = mark.extended;
        item["type"] = typeName(mark.type);
        item["data"] = QString::fromLatin1(mark.payload.toHex().toUpper());
        if (!mark.note.isEmpty()) item["note"] = mark.note;
        list.append(item);
    }
    QJsonObject json;
    json["format"] = formatName;
    json["version"] = formatVersion;
    json["bookmarks"] = list;
    return json;
}

bool BookmarkList::fromJson(const QJsonObject &json, QString *error)
{
    auto fail = [error](const QString &text) {
        if (error) *error = text;
        return false;
    };
    if (json.value("format").toString() != formatName) return fail("not a bookmark file");
    const int version = json.value("version").toInt(0);
    if (version != formatVersion)
        return fail(QString("bookmark file version %1 is not supported").arg(version));

    const QJsonArray list = json.value("bookmarks").toArray();
    QVector<Bookmark> read;
    for (int n = 0; n < list.size(); n++) {
        const QJsonObject item = list.at(n).toObject();
        const QString where = QString("bookmark %1: ").arg(n + 1);
        Bookmark mark;
        bool ok = false;
        mark.index = item.value("index").toInt(-1);
        if (mark.index < 0) return fail(where + "no frame position");
        mark.found = item.value("found").toBool(true);
        mark.timeMicros = item.value("time_us").toString().toLongLong(&ok);
        if (!ok || mark.timeMicros < 0) return fail(where + "bad time");
        const qint64 id = item.value("id").toVariant().toLongLong(&ok);
        if (!ok || id < 0 || id > 0x1FFFFFFF) return fail(where + "bad id");
        mark.id = quint32(id);
        mark.bus = item.value("bus").toInt(-1);
        if (mark.bus < 0) return fail(where + "bad bus");
        mark.extended = item.value("extended").toBool(false);
        if (!typeFromName(item.value("type").toString(), &mark.type))
            return fail(where + "bad frame type");
        const QByteArray hex = item.value("data").toString().toLatin1();
        mark.payload = QByteArray::fromHex(hex);
        if (hex.size() % 2 != 0 || mark.payload.toHex().toUpper() != hex.toUpper())
            return fail(where + "bad data");
        mark.note = item.value("note").toString();
        read.append(mark);
    }
    marks = read;
    sort();
    if (error) error->clear();
    return true;
}

QByteArray fingerprint(const QString &logPath)
{
    static const qint64 chunk = 1024 * 1024;
    QFile file(logPath);
    if (!file.open(QIODevice::ReadOnly)) return QByteArray();
    const qint64 size = file.size();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArray::number(size) + '\n');
    hash.addData(file.read(chunk));
    if (size > chunk) {
        if (!file.seek(qMax(chunk, size - chunk))) return QByteArray();
        hash.addData(file.read(chunk));
    }
    return hash.result();
}

QString defaultStoreDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/bookmarks";
}

QString storeFile(const QString &storeDir, const QByteArray &fingerprint)
{
    return QDir(storeDir).filePath(QString::fromLatin1(fingerprint.toHex()) + ".json");
}

bool save(const QString &storeDir, const QString &logPath, const BookmarkList &list, QString *error)
{
    const QByteArray print = fingerprint(logPath);
    if (print.isEmpty()) {
        if (error) *error = QString("cannot read %1").arg(logPath);
        return false;
    }
    const QString path = storeFile(storeDir, print);
    if (list.isEmpty()) {
        if (QFile::exists(path) && !QFile::remove(path)) {
            if (error) *error = QString("cannot remove %1").arg(path);
            return false;
        }
        if (error) error->clear();
        return true;
    }
    if (!QDir().mkpath(storeDir)) {
        if (error) *error = QString("cannot create %1").arg(storeDir);
        return false;
    }
    QJsonObject json = list.toJson();
    json["log_name"] = QFileInfo(logPath).fileName();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)
        || out.write(QJsonDocument(json).toJson()) < 0
        || !out.commit()) {
        if (error) *error = QString("cannot write %1").arg(path);
        return false;
    }
    if (error) error->clear();
    return true;
}

bool load(const QString &storeDir, const QString &logPath, BookmarkList *list, QString *error)
{
    const QByteArray print = fingerprint(logPath);
    if (print.isEmpty()) {
        if (error) *error = QString("cannot read %1").arg(logPath);
        return false;
    }
    const QString path = storeFile(storeDir, print);
    if (!QFile::exists(path)) {
        list->clear();
        if (error) error->clear();
        return true;
    }
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error) *error = QString("cannot read %1").arg(path);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(in.readAll(), &parseError);
    if (!doc.isObject()) {
        if (error) *error = QString("%1: %2").arg(path, parseError.errorString());
        return false;
    }
    QString why;
    if (!list->fromJson(doc.object(), &why)) {
        if (error) *error = QString("%1: %2").arg(path, why);
        return false;
    }
    if (error) error->clear();
    return true;
}

}
