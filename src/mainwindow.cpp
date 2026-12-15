#include "mainwindow.h"

#include "settingsdialog.h"

#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("VoidHost"));
    resize(1100, 700);
    setMinimumSize(800, 500);

    createCentralContent();
    createMenus();
}

void MainWindow::createCentralContent()
{
    auto *central = new QWidget(this);
    auto *rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto *header = new QFrame(central);
    header->setObjectName(QStringLiteral("AppHeader"));
    header->setFixedHeight(56);

    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 0, 20, 0);
    headerLayout->setSpacing(12);

    auto *title = new QLabel(tr("VoidHost"), header);
    title->setObjectName(QStringLiteral("AppTitle"));
    auto *subtitle = new QLabel(tr("Локальный хостинг сервисов"), header);
    subtitle->setObjectName(QStringLiteral("AppSubtitle"));

    headerLayout->addWidget(title);
    headerLayout->addWidget(subtitle);
    headerLayout->addStretch();

    rootLayout->addWidget(header);

    auto *emptyState = new QWidget(central);
    auto *emptyLayout = new QVBoxLayout(emptyState);
    emptyLayout->setContentsMargins(24, 24, 24, 24);
    emptyLayout->setSpacing(8);
    emptyLayout->addStretch();

    auto *emptyTitle = new QLabel(tr("Пока здесь пусто"), emptyState);
    emptyTitle->setObjectName(QStringLiteral("EmptyStateTitle"));
    emptyTitle->setAlignment(Qt::AlignCenter);

    auto *emptyHint = new QLabel(tr("Здесь появится список хостов и управление ими."), emptyState);
    emptyHint->setObjectName(QStringLiteral("EmptyStateHint"));
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyHint->setWordWrap(true);

    emptyLayout->addWidget(emptyTitle);
    emptyLayout->addWidget(emptyHint);
    emptyLayout->addStretch();

    rootLayout->addWidget(emptyState, 1);
    setCentralWidget(central);
}

void MainWindow::createMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(tr("Файл"));
    QAction *quitAction = fileMenu->addAction(tr("Выход"));
    quitAction->setShortcut(QKeySequence::Quit);
    quitAction->setMenuRole(QAction::QuitRole);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    QMenu *settingsMenu = menuBar()->addMenu(tr("Настройки"));
    QAction *appearanceAction = settingsMenu->addAction(tr("Оформление…"));
    appearanceAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
    appearanceAction->setMenuRole(QAction::PreferencesRole);
    connect(appearanceAction, &QAction::triggered, this, &MainWindow::openSettings);
}

void MainWindow::openSettings()
{
    SettingsDialog dialog(this);
    dialog.exec();
}

