#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "core/hostmanager.h"

#include <QMainWindow>

class QColor;
class QIcon;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QPushButton;
class QSplitter;
class QStackedWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void openSettings();
    void addHost();
    void removeSelectedHost();
    void startSelectedHost();
    void stopSelectedHost();
    void restartSelectedHost();
    void openSelectedHostFolder();
    void onHostsChanged();
    void onHostStateChanged(const QString &folderPath, HostProcess::State state);
    void onHostLogLine(const QString &folderPath, const QString &line);
    void onHostSelectionChanged();
    void onThemeChanged();

private:
    void createCentralContent();
    void createMenus();

    void updateSelectedHostView();
    void updateLogView();
    void updateHostItem(QListWidgetItem *item, const HostManager::Entry &entry) const;
    const HostManager::Entry *entryForFolder(const QString &folderPath) const;
    QListWidgetItem *itemForFolder(const QString &folderPath) const;
    void setSelectedFolder(const QString &folderPath);
    QIcon dotIcon(const QColor &color) const;
    QColor stateColor(HostProcess::State state) const;

    HostManager *m_hostManager = nullptr;
    QList<HostManager::Entry> m_entries;
    QString m_selectedFolder;

    QListWidget *m_hostList = nullptr;
    QPushButton *m_addButton = nullptr;
    QStackedWidget *m_detailStack = nullptr;
    QLabel *m_detailName = nullptr;
    QLabel *m_detailState = nullptr;
    QLabel *m_detailError = nullptr;
    QLabel *m_detailPath = nullptr;
    QLabel *m_detailCommand = nullptr;
    QLabel *m_detailPort = nullptr;
    QLabel *m_detailPid = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QPushButton *m_restartButton = nullptr;
    QPushButton *m_removeButton = nullptr;
    QPushButton *m_openFolderButton = nullptr;
    QPlainTextEdit *m_logConsole = nullptr;
    QSplitter *m_mainSplitter = nullptr;
    QSplitter *m_rightSplitter = nullptr;
};

#endif // MAINWINDOW_H
