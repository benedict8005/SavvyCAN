#ifndef FRAMEFILEIO_H
#define FRAMEFILEIO_H

//Class full of static methods that load and save canbus frames to/from various file formats

#include "config.h"
#include <Qt>
#include <QApplication>
#include <QObject>
#include <QVector>
#include <QFile>
#include <QString>
#include <QStringList>
#include <QFileDialog>
#include "can_structs.h"
#include "utility.h"

class FrameFileIO: public QObject
{
    Q_OBJECT

public:
    FrameFileIO();

    //these present a GUI to the user and allow them to pick the file to load/save
    //The QString returns the filename that was selected and so is really a sort of return value
    //The QVector is used as either the target for loading or the source for saving.
    //These routines call the below loading/saving functions so no need to use them directly if you don't want.
    static bool loadFrameFile(QString &, QVector<CANFrame>*);
    //The file types offered in the open dialog. Entry 0 is "Autodetect File Type".
    static QStringList loadFileFilters();
    //Shows the open dialog and remembers its directory. Returns false when cancelled, otherwise
    //sets path and the index into loadFileFilters() of the file type the user picked.
    static bool pickLoadFile(QString &path, int &filterIndex);
    //Loads path with the loader for loadFileFilters()[filterIndex]; 0 is autoDetectLoadFile().
    //Returns false for an index that names no file type.
    static bool loadWithFilter(int filterIndex, const QString &path, QVector<CANFrame>*);

    //Looks at the content of a file (never its extension) and returns "Found format: Vector ASC" and the like,
    //or an empty string when the content is not one of the formats LogFormat knows.
    static QString detectedFormatMessage(const QString &filename);
    //The message for the file most recently picked in loadFrameFile(), empty if none or not recognised.
    static QString lastFormatMessage();
    //The bad lines found by the most recent autoDetectLoadFile(), as one line of text
    //("4 problems: line 11: bad hex ID; ..."). Empty when there were none or the file was
    //read by one of the older loaders, which do not report lines.
    static QString lastLoadProblems();
    //"Not in time order: 2 frames are earlier than the frame before them (lines 21, 31)" when the
    //most recent autoDetectLoadFile() found frames whose time goes back. The frames are kept.
    //Empty when the file is in order or its format does not check this.
    static QString lastLoadOrderNotice();
    //Shows lastLoadProblems() in a warning box. Does nothing when it is empty.
    static void showLoadProblems(QWidget *parent);
    static bool saveFrameFile(QString &, const QVector<CANFrame>*);

    //These do the actual loading and saving and can be used directly if you'd prefer
    static bool autoDetectLoadFile(QString, QVector<CANFrame>*);
    static bool loadCRTDFile(QString, QVector<CANFrame>*);
    static bool loadNativeCSVFile(QString, QVector<CANFrame>*);
    static bool loadGenericCSVFile(QString, QVector<CANFrame>*);
    static bool loadLogFile(QString, QVector<CANFrame>*);
    static bool loadMicrochipFile(QString, QVector<CANFrame>*);
    static bool loadTraceFile(QString, QVector<CANFrame>*);
    static bool loadIXXATFile(QString, QVector<CANFrame>*);
    static bool loadCANDOFile(QString, QVector<CANFrame>*);
    static bool loadVehicleSpyFile(QString, QVector<CANFrame>*);
    static bool loadCanDumpFile(QString, QVector<CANFrame>*);
    static bool loadLawicelFile(QString, QVector<CANFrame>*);
    static bool loadPCANFile(QString, QVector<CANFrame>*);
    static bool loadKvaserFile(QString, QVector<CANFrame>*, bool);
    static bool loadCanalyzerASC(QString, QVector<CANFrame>*);
    static bool loadCanalyzerBLF(QString, QVector<CANFrame>*);
    static bool loadCARBUSAnalyzerFile(QString filename, QVector<CANFrame>* frames);
    static bool loadCANHackerFile(QString filename, QVector<CANFrame>* frames);
    static bool loadCabanaFile(QString filename, QVector<CANFrame>* frames);
    static bool loadCANOpenFile(QString filename, QVector<CANFrame>* frames);
    static bool loadTeslaAPFile(QString filename, QVector<CANFrame>* frames);
    static bool loadCLX000File(QString filename, QVector<CANFrame>* frames);
    static bool loadCANServerFile(QString filename, QVector<CANFrame>* frames);
    static bool loadWiresharkFile(QString filename, QVector<CANFrame>* frames);
    static bool loadWiresharkSocketCANFile(QString filename, QVector<CANFrame>* frames);

    //functions that pre-scan a file to try to figure out if they could read it. Used to automatically determine
    //file type and load it.
    static bool isCRTDFile(QString);
    static bool isNativeCSVFile(QString);
    static bool isGenericCSVFile(QString);
    static bool isLogFile(QString);
    static bool isMicrochipFile(QString);
    static bool isTraceFile(QString);
    static bool isIXXATFile(QString);
    static bool isCANDOFile(QString);
    static bool isVehicleSpyFile(QString);
    static bool isCanDumpFile(QString);
    static bool isLawicelFile(QString);
    static bool isPCANFile(QString);
    static bool isKvaserFile(QString);
    static bool isCanalyzerASC(QString);
    static bool isCanalyzerBLF(QString);
    static bool isCARBUSAnalyzerFile(QString filename);
    static bool isCANHackerFile(QString filename);
    static bool isCabanaFile(QString filename);
    static bool isCANOpenFile(QString filename);
    static bool isTeslaAPFile(QString filename);
    static bool isCLX000File(QString filename);
    static bool isCANServerFile(QString filename);
    static bool isWiresharkFile(QString filename);
    static bool isWiresharkSocketCANFile(QString filename);

    static bool saveCRTDFile(QString, const QVector<CANFrame>*);
    static bool saveNativeCSVFile(QString, const QVector<CANFrame>*);
    static bool saveGenericCSVFile(QString, const QVector<CANFrame>*);
    static bool saveLogFile(QString, const QVector<CANFrame>*);
    static bool saveMicrochipFile(QString, const QVector<CANFrame>*);
    static bool saveTraceFile(QString, const QVector<CANFrame>*);
    static bool saveIXXATFile(QString, const QVector<CANFrame>*);
    static bool saveCANDOFile(QString, const QVector<CANFrame>*);
    static bool saveVehicleSpyFile(QString, const QVector<CANFrame>*);
    static bool saveCanDumpFile(QString filename, const QVector<CANFrame> * frames);
    static bool saveCabanaFile(QString filename, const QVector<CANFrame>* frames);
    static bool saveCanalyzerASC(QString filename, const QVector<CANFrame>* frames);
    static bool saveCARBUSAnalzyer(QString filename, const QVector<CANFrame>* frames);

    static bool openContinuousNative();
    static bool closeContinuousNative();
    static bool writeContinuousNative(const QVector<CANFrame>*, int);
    static bool flushContinuousNative();

private:
    static QFile continuousFile;
};

#endif // FRAMEFILEIO_H
