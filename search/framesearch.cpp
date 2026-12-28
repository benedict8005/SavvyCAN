#include "framesearch.h"

#include <QStringList>

namespace FrameSearch
{

static int nibbleValue(QChar c)
{
    if (c >= '0' && c <= '9') return c.unicode() - '0';
    if (c >= 'a' && c <= 'f') return c.unicode() - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c.unicode() - 'A' + 10;
    return -1;
}

bool DataPattern::parse(const QString &text, QString *error)
{
    QVector<quint8> newValues;
    QVector<quint8> newMasks;
    const QStringList words = text.simplified().split(' ', Qt::SkipEmptyParts);
    for (int i = 0; i < words.size(); i++) {
        const QString &word = words.at(i);
        bool ok = word.size() == 2;
        quint8 value = 0;
        quint8 mask = 0;
        for (int n = 0; ok && n < 2; n++) {
            const int shift = n == 0 ? 4 : 0;
            if (word.at(n) == '?') continue;
            const int v = nibbleValue(word.at(n));
            if (v < 0) {
                ok = false;
                break;
            }
            value |= quint8(v << shift);
            mask |= quint8(0x0F << shift);
        }
        if (!ok) {
            if (error) *error = QString("byte %1: \"%2\" is not hex").arg(i + 1).arg(word);
            return false;
        }
        newValues.append(value);
        newMasks.append(mask);
    }
    values = newValues;
    masks = newMasks;
    if (error) error->clear();
    return true;
}

bool DataPattern::matches(const QByteArray &payload) const
{
    if (payload.size() < values.size()) return false;
    for (int i = 0; i < values.size(); i++) {
        if ((quint8(payload.at(i)) & masks.at(i)) != values.at(i)) return false;
    }
    return true;
}

bool DataPattern::matches(const CANFrame &frame) const
{
    if (values.isEmpty()) return true;
    return matches(frame.payload());
}

QString DataPattern::toString() const
{
    static const char digits[] = "0123456789ABCDEF";
    QStringList words;
    for (int i = 0; i < values.size(); i++) {
        QString word;
        for (int shift = 4; shift >= 0; shift -= 4) {
            if (((masks.at(i) >> shift) & 0x0F) == 0) word += '?';
            else word += QChar(digits[(values.at(i) >> shift) & 0x0F]);
        }
        words.append(word);
    }
    return words.join(' ');
}

bool Query::matches(const CANFrame &frame) const
{
    if (bus >= 0 && frame.bus != bus) return false;
    if (!anyId && frame.frameId() != id) return false;
    return pattern.matches(frame);
}

QVector<int> findAll(const QVector<CANFrame> &frames, const Query &query)
{
    QVector<int> hits;
    for (int i = 0; i < frames.size(); i++) {
        if (query.matches(frames.at(i))) hits.append(i);
    }
    return hits;
}

int findNext(const QVector<CANFrame> &frames, const Query &query, int from, bool forward)
{
    if (forward) {
        for (int i = qMax(from + 1, 0); i < frames.size(); i++) {
            if (query.matches(frames.at(i))) return i;
        }
    } else {
        for (int i = qMin(from - 1, frames.size() - 1); i >= 0; i--) {
            if (query.matches(frames.at(i))) return i;
        }
    }
    return -1;
}

}
