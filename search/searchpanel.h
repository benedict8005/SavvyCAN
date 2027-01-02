#ifndef SEARCHPANEL_H
#define SEARCHPANEL_H

#include <QVector>
#include <QWidget>
#include "can_structs.h"
#include "framesearch.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class SearchJob;

// The part of the window where the user searches the frame list: an id, a bus and a data
// pattern, a Find button and buttons to step to the previous and next match. The search
// runs on a worker thread through SearchJob, so the window stays responsive on millions
// of frames, and frameChosen() tells the window which frame to show.
//
// The panel works on the frame list it is given, by position, so the window hands it the
// list its rows are drawn from. For live traffic, extendFrames() passes the longer list
// and only the new frames are searched.
class SearchPanel : public QWidget
{
    Q_OBJECT
public:
    explicit SearchPanel(QWidget *parent = nullptr);

    // Replaces the frame list. Matches of an earlier search are dropped, because
    // positions in the old list mean nothing in the new one.
    void setFrames(const QVector<CANFrame> &frames);

    // The same list with frames added at its end, as when traffic is captured. The
    // current search, if any, carries on over the new frames and keeps its matches.
    // A list shorter than the one searched is taken as a new list, as setFrames().
    void extendFrames(const QVector<CANFrame> &frames);

    // The frame the user is on, such as the selected row. Next and previous step from
    // here to the nearest match after or before it.
    void setCurrentFrame(int index);

    // Reads the fields and starts a search. Returns false, and shows why in the status
    // line, when the id or pattern cannot be read. While a search runs, asks it to stop.
    bool find();

    // Steps to the next or previous match and emits frameChosen(). Returns false when
    // there is none in that direction; the current frame is kept.
    bool findNext();
    bool findPrevious();

    bool isSearching() const;
    const QVector<int> &matches() const { return hits; }
    int currentFrame() const { return current; }
    QString statusText() const;

signals:
    // The window should show and select the frame at this position of the list.
    void frameChosen(int index);

    // A search, or the part of it over new frames, has finished or been stopped.
    void searchFinished();

private:
    bool readQuery(FrameSearch::Query *query, QString *error) const;
    void onJobFinished();
    bool step(bool forward);
    void updateStatus();
    void showMessage(const QString &text);

    QLineEdit *idEdit;
    QSpinBox *busBox;
    QLineEdit *patternEdit;
    QPushButton *findButton;
    QPushButton *prevButton;
    QPushButton *nextButton;
    QLabel *statusLabel;

    SearchJob *job;
    QVector<CANFrame> frameList;
    QVector<int> hits;
    int current = -1;
    bool searched = false;      // the matches belong to the current list
    bool resumePending = false; // frames were added while the search ran
    bool discardRun = false;    // the running search was over a list since replaced
    bool autoChoose = false;    // go to the first match when the search ends
};

#endif // SEARCHPANEL_H
