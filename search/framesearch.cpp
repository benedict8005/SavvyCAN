#include "framesearch.h"

#include <QStringList>
#include <QtMath>
#include "dbc/dbc_classes.h"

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

bool SignalCondition::parse(const QString &text, QString *error)
{
    static const struct { const char *text; Operator op; } operators[] = {
        { "<=", LessOrEqual }, { ">=", GreaterOrEqual }, { "==", Equal }, { "!=", NotEqual },
        { "<", Less }, { ">", Greater }, { "=", Equal },
    };
    const QString trimmed = text.trimmed();
    for (const auto &entry : operators) {
        const QString symbol = QString::fromLatin1(entry.text);
        if (!trimmed.startsWith(symbol)) continue;
        const QString rest = trimmed.mid(symbol.size()).trimmed();
        if (rest.isEmpty()) {
            if (error) *error = QString("no number after \"%1\"").arg(symbol);
            return false;
        }
        bool ok = false;
        const double parsed = rest.toDouble(&ok);
        if (!ok || !qIsFinite(parsed)) {
            if (error) *error = QString("\"%1\" is not a number").arg(rest);
            return false;
        }
        oper = entry.op;
        number = parsed;
        if (error) error->clear();
        return true;
    }
    if (error) *error = QString("start with one of <, <=, ==, !=, >= or >");
    return false;
}

bool SignalCondition::holds(double value) const
{
    const bool equal = qAbs(value - number) <= 1e-9 * qMax(1.0, qMax(qAbs(value), qAbs(number)));
    switch (oper) {
    case Less: return value < number && !equal;
    case LessOrEqual: return value < number || equal;
    case Equal: return equal;
    case NotEqual: return !equal;
    case GreaterOrEqual: return value > number || equal;
    case Greater: return value > number && !equal;
    }
    return false;
}

QString SignalCondition::toString() const
{
    static const char *const symbols[] = { "<", "<=", "==", "!=", ">=", ">" };
    return QString("%1 %2").arg(QString::fromLatin1(symbols[oper])).arg(number, 0, 'g', 15);
}

int bytesNeeded(const DBC_SIGNAL &signal)
{
    int size = signal.signalSize;
    if (signal.valType == SP_FLOAT) size = 32;
    else if (signal.valType == DP_FLOAT) size = 64;
    if (signal.valType == STRING) return (signal.startBit + size - 1) / 8 + 1;
    int bit = signal.startBit;
    int highest = bit;
    for (int i = 1; i < size; i++) {
        if (signal.intelByteOrder) bit++;
        else if (bit % 8 == 0) bit += 15;
        else bit--;
        highest = qMax(highest, bit);
    }
    return highest / 8 + 1;
}

bool Query::matches(const CANFrame &frame) const
{
    if (bus >= 0 && frame.bus != bus) return false;
    if (!anyId && frame.frameId() != id) return false;
    if (!pattern.matches(frame)) return false;
    if (!signal) return true;

    const DBC_MESSAGE *message = signal->parentMessage;
    if (!message || frame.frameId() != message->ID) return false;
    if (frame.payload().size() < bytesNeeded(*signal)) return false;
    if (!signal->isSignalInMessage(frame)) return false;
    double value = 0.0;
    if (!signal->processAsDouble(frame, value)) return false;
    return condition.holds(value);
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
