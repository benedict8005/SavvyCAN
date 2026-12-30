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

namespace {

// Reads a run of decimal digits as a whole number, refusing anything else or one too
// large to work with.
bool readWhole(const QString &digits, qint64 *value)
{
    if (digits.isEmpty() || digits.size() > 12) return false;
    qint64 v = 0;
    for (const QChar c : digits) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + (c.unicode() - '0');
    }
    *value = v;
    return true;
}

// Reads "12" or "12.345" into whole units of 10^-decimals, rounding the rest to nearest.
bool readDecimal(const QString &text, int decimals, qint64 *value)
{
    const int dot = text.indexOf('.');
    const QString whole = dot < 0 ? text : text.left(dot);
    const QString fraction = dot < 0 ? QString() : text.mid(dot + 1);
    if (dot >= 0 && fraction.isEmpty() && whole.isEmpty()) return false;
    qint64 w = 0;
    if (!whole.isEmpty() && !readWhole(whole, &w)) return false;
    if (whole.isEmpty() && fraction.isEmpty()) return false;
    for (const QChar c : fraction) {
        if (c < '0' || c > '9') return false;
    }
    qint64 scale = 1;
    for (int i = 0; i < decimals; i++) scale *= 10;
    qint64 part = 0;
    for (int i = 0; i < decimals; i++) {
        part = part * 10 + (i < fraction.size() ? fraction.at(i).unicode() - '0' : 0);
    }
    if (fraction.size() > decimals && fraction.at(decimals) >= '5') part++;
    *value = w * scale + part;
    return true;
}

}

bool parseTime(const QString &text, qint64 *micros, QString *error)
{
    auto fail = [error](const QString &why) {
        if (error) *error = why;
        return false;
    };

    QString body = text.trimmed();
    if (body.isEmpty()) return fail(QStringLiteral("no time given"));
    if (body.startsWith('-')) return fail(QStringLiteral("time cannot be negative"));

    int decimals = 6; // seconds, read to the microsecond
    const QString lower = body.toLower();
    if (lower.endsWith("ms")) { decimals = 3; body.chop(2); }
    else if (lower.endsWith("us") || lower.endsWith(QString::fromUtf8("\u00b5s"))) { decimals = 0; body.chop(2); }
    else if (lower.endsWith('s')) body.chop(1);
    body = body.trimmed();
    if (body.isEmpty()) return fail(QStringLiteral("no number before the unit"));

    const QStringList fields = body.split(':');
    if (fields.size() > 3) return fail(QStringLiteral("too many \":\" in \"%1\"").arg(text.trimmed()));
    if (fields.size() > 1 && decimals != 6)
        return fail(QStringLiteral("minutes and seconds take no unit other than s"));

    qint64 total = 0;
    for (int i = 0; i < fields.size() - 1; i++) {
        qint64 v = 0;
        if (!readWhole(fields.at(i), &v))
            return fail(QStringLiteral("\"%1\" is not a whole number").arg(fields.at(i)));
        if (i > 0 && v >= 60) return fail(QStringLiteral("minutes must be below 60"));
        total = total * 60 + v;
    }

    qint64 last = 0;
    if (!readDecimal(fields.last(), decimals, &last))
        return fail(QStringLiteral("\"%1\" is not a number")
                        .arg(fields.size() == 1 ? text.trimmed() : fields.last()));
    if (fields.size() > 1 && last >= 60000000)
        return fail(QStringLiteral("seconds must be below 60"));

    // Seconds are read to 6 decimals, milliseconds to 3 and microseconds to none, so
    // last is in microseconds whatever the unit.
    *micros = total * 60 * 1000000 + last;
    return true;
}

int indexAtTime(const QVector<CANFrame> &frames, qint64 timeMicros, int bus)
{
    for (int i = 0; i < frames.size(); i++) {
        const CANFrame &frame = frames.at(i);
        if (bus >= 0 && frame.bus != bus) continue;
        const qint64 t = qint64(frame.timeStamp().seconds()) * 1000000 + frame.timeStamp().microSeconds();
        if (t >= timeMicros) return i;
    }
    return -1;
}

}
