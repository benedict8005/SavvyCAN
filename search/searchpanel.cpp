#include "searchpanel.h"
#include "searchjob.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <algorithm>

SearchPanel::SearchPanel(QWidget *parent) : QWidget(parent)
{
    idEdit = new QLineEdit(this);
    idEdit->setObjectName("searchId");
    idEdit->setPlaceholderText(tr("any id"));
    idEdit->setToolTip(tr("Frame id in hex, such as 300 or 0x18FEF100. Leave empty for any id."));

    busBox = new QSpinBox(this);
    busBox->setObjectName("searchBus");
    busBox->setRange(-1, 255);
    busBox->setValue(-1);
    busBox->setSpecialValueText(tr("any bus"));

    patternEdit = new QLineEdit(this);
    patternEdit->setObjectName("searchPattern");
    patternEdit->setPlaceholderText(tr("data, such as 0A 0F ?? ?? or A? 01"));
    patternEdit->setToolTip(tr("Bytes in hex from the start of the data. ?? matches any byte "
                               "and ? any nibble."));

    findButton = new QPushButton(tr("Find"), this);
    findButton->setObjectName("searchFind");
    prevButton = new QPushButton(tr("Previous"), this);
    prevButton->setObjectName("searchPrevious");
    nextButton = new QPushButton(tr("Next"), this);
    nextButton->setObjectName("searchNext");

    statusLabel = new QLabel(this);
    statusLabel->setObjectName("searchStatus");

    QHBoxLayout *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new QLabel(tr("Id"), this));
    layout->addWidget(idEdit);
    layout->addWidget(new QLabel(tr("Bus"), this));
    layout->addWidget(busBox);
    layout->addWidget(new QLabel(tr("Data"), this));
    layout->addWidget(patternEdit, 1);
    layout->addWidget(findButton);
    layout->addWidget(prevButton);
    layout->addWidget(nextButton);
    layout->addWidget(statusLabel, 1);

    job = new SearchJob(this);
    connect(job, &SearchJob::finished, this, &SearchPanel::onJobFinished);
    connect(findButton, &QPushButton::clicked, this, [this]() { find(); });
    connect(prevButton, &QPushButton::clicked, this, [this]() { findPrevious(); });
    connect(nextButton, &QPushButton::clicked, this, [this]() { findNext(); });
    connect(idEdit, &QLineEdit::returnPressed, this, [this]() { find(); });
    connect(patternEdit, &QLineEdit::returnPressed, this, [this]() { find(); });

    updateStatus();
}

void SearchPanel::setFrames(const QVector<CANFrame> &frames)
{
    frameList = frames;
    hits.clear();
    searched = false;
    resumePending = false;
    if (current >= frameList.size()) current = -1;
    if (job->isRunning()) {
        discardRun = true;
        job->cancel();
    }
    updateStatus();
}

void SearchPanel::extendFrames(const QVector<CANFrame> &frames)
{
    if (frames.size() < frameList.size()) {
        setFrames(frames);
        return;
    }
    frameList = frames;
    if (!searched || job->wasCancelled()) return;
    if (job->isRunning()) {
        resumePending = true;
        return;
    }
    if (job->resume(frameList)) updateStatus();
}

void SearchPanel::setCurrentFrame(int index)
{
    current = (index >= 0 && index < frameList.size()) ? index : -1;
    updateStatus();
}

bool SearchPanel::readQuery(FrameSearch::Query *query, QString *error) const
{
    QString idText = idEdit->text().trimmed();
    if (!idText.isEmpty()) {
        if (idText.startsWith("0x", Qt::CaseInsensitive)) idText = idText.mid(2);
        bool ok = false;
        const uint id = idText.toUInt(&ok, 16);
        if (!ok || id > 0x1FFFFFFF) {
            *error = tr("Id: \"%1\" is not a hex id up to 1FFFFFFF").arg(idEdit->text().trimmed());
            return false;
        }
        query->anyId = false;
        query->id = id;
    }
    query->bus = busBox->value();
    QString patternError;
    if (!query->pattern.parse(patternEdit->text(), &patternError)) {
        *error = tr("Data: %1").arg(patternError);
        return false;
    }
    return true;
}

bool SearchPanel::find()
{
    if (job->isRunning()) {
        job->cancel();
        return true;
    }
    FrameSearch::Query query;
    QString error;
    if (!readQuery(&query, &error)) {
        showMessage(error);
        return false;
    }
    hits.clear();
    searched = true;
    resumePending = false;
    discardRun = false;
    autoChoose = true;
    job->start(frameList, query);
    updateStatus();
    return true;
}

void SearchPanel::onJobFinished()
{
    if (discardRun) {
        discardRun = false;
        updateStatus();
        return;
    }
    hits = job->matches();
    if (resumePending && !job->wasCancelled()) {
        resumePending = false;
        job->resume(frameList);
        updateStatus();
        return;
    }
    resumePending = false;
    if (autoChoose && !hits.isEmpty()) {
        // The first match at or after the frame the user is on, else the first one.
        auto it = std::lower_bound(hits.cbegin(), hits.cend(), qMax(current, 0));
        current = (it != hits.cend()) ? *it : hits.first();
        emit frameChosen(current);
    }
    autoChoose = false;
    updateStatus();
    emit searchFinished();
}

bool SearchPanel::findNext()
{
    return step(true);
}

bool SearchPanel::findPrevious()
{
    return step(false);
}

bool SearchPanel::step(bool forward)
{
    if (job->isRunning()) return false;
    if (!searched) {
        showMessage(tr("Press Find first"));
        return false;
    }
    int target = -1;
    if (forward) {
        auto it = std::upper_bound(hits.cbegin(), hits.cend(), current);
        if (it != hits.cend()) target = *it;
    } else {
        auto it = std::lower_bound(hits.cbegin(), hits.cend(), current < 0 ? 0 : current);
        if (current >= 0 && it != hits.cbegin()) target = *(it - 1);
    }
    if (target < 0) {
        if (hits.isEmpty()) showMessage(tr("No matches"));
        else showMessage(forward ? tr("No more matches after this frame")
                                 : tr("No matches before this frame"));
        return false;
    }
    current = target;
    emit frameChosen(current);
    updateStatus();
    return true;
}

bool SearchPanel::isSearching() const
{
    return job->isRunning();
}

QString SearchPanel::statusText() const
{
    return statusLabel->text();
}

void SearchPanel::showMessage(const QString &text)
{
    statusLabel->setText(text);
}

void SearchPanel::updateStatus()
{
    const bool running = job->isRunning();
    findButton->setText(running ? tr("Stop") : tr("Find"));
    prevButton->setEnabled(!running && !hits.isEmpty());
    nextButton->setEnabled(!running && !hits.isEmpty());

    QString text;
    if (running) {
        text = tr("Searching...");
    } else if (searched) {
        const int at = hits.indexOf(current);
        if (hits.isEmpty()) text = tr("No matches");
        else if (at >= 0) text = tr("Match %1 of %2").arg(at + 1).arg(hits.size());
        else if (hits.size() == 1) text = tr("1 match");
        else text = tr("%1 matches").arg(hits.size());
        if (job->wasCancelled()) {
            text = tr("Stopped after %1 of %2 frames: %3")
                       .arg(job->searchedUpTo()).arg(frameList.size()).arg(text);
        }
    }
    statusLabel->setText(text);
}
