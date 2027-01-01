#include "mainwindow.h"

#include "appicon.h"
#include "hostwizard.h"
#include "settingsdialog.h"
#include "core/hostprocess.h"
#include "core/settingsmanager.h"
#include "core/thememanager.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSize>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <shlobj.h>
#  include <objbase.h>
#endif

namespace {

#ifdef Q_OS_WIN
bool openFolderInExplorer(const QString &folderPath)
{
    const QString nativePath = QDir::toNativeSeparators(folderPath);
    const HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool didInitialize = SUCCEEDED(initResult);

    PIDLIST_ABSOLUTE pidl = nullptr;
    const HRESULT parseResult = SHParseDisplayName(
        reinterpret_cast<LPCWSTR>(nativePath.utf16()), nullptr, &pidl, 0, nullptr);
    bool opened = false;
    if (SUCCEEDED(parseResult) && pidl) {
        opened = SUCCEEDED(SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0));
        CoTaskMemFree(pidl);
    }

    if (didInitialize)
        CoUninitialize();
    return opened;
}
#endif

void showFolderContentsFallback(QWidget *parent, const QString &folderPath)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Содержимое папки"));
    dialog.resize(520, 360);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(10);

    auto *hint = new QLabel(QObject::tr("Не удалось открыть проводник. Вот содержимое папки хоста:"), &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *pathLabel = new QLabel(QDir::toNativeSeparators(folderPath), &dialog);
    pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pathLabel->setWordWrap(true);
    layout->addWidget(pathLabel);

    auto *list = new QListWidget(&dialog);
    const QFileInfoList entries = QDir(folderPath).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name);
    for (const QFileInfo &info : entries) {
        auto *item = new QListWidgetItem(info.fileName(), list);
        item->setIcon(QApplication::style()->standardIcon(
            info.isDir() ? QStyle::SP_DirIcon : QStyle::SP_FileIcon));
    }
    if (entries.isEmpty())
        list->addItem(QObject::tr("Папка пуста или недоступна"));
    layout->addWidget(list, 1);

    auto *closeButton = new QPushButton(QObject::tr("Закрыть"), &dialog);
    closeButton->setDefault(true);
    QObject::connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    auto *buttonRow = new QHBoxLayout;
    buttonRow->addStretch();
    buttonRow->addWidget(closeButton);
    layout->addLayout(buttonRow);

    dialog.exec();
}

QString stateKey(HostProcess::State state)
{
    switch (state) {
    case HostProcess::State::Stopped:
        return QStringLiteral("stopped");
    case HostProcess::State::Starting:
        return QStringLiteral("starting");
    case HostProcess::State::Running:
        return QStringLiteral("running");
    case HostProcess::State::Stopping:
        return QStringLiteral("stopping");
    case HostProcess::State::Error:
        return QStringLiteral("error");
    }
    return QStringLiteral("stopped");
}

void applyStateProperty(QLabel *label, const QString &state)
{
    label->setProperty("state", state);
    label->style()->unpolish(label);
    label->style()->polish(label);
    label->update();
}

QString commandLine(const HostConfig &config)
{
    QStringList parts;
    parts << config.command;
    parts << config.args;
    return parts.join(QLatin1Char(' '));
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("VoidHost"));
    resize(1200, 760);
    setMinimumSize(900, 560);

    m_hostManager = new HostManager(this);

    createCentralContent();
    createMenus();

    connect(m_hostManager, &HostManager::hostsChanged,
            this, &MainWindow::onHostsChanged);
    connect(m_hostManager, &HostManager::hostStateChanged,
            this, &MainWindow::onHostStateChanged);
    connect(m_hostManager, &HostManager::hostLogLine,
            this, &MainWindow::onHostLogLine);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged,
            this, &MainWindow::onThemeChanged);
    connect(&SettingsManager::instance(), &SettingsManager::settingChanged,
            this, [this](const QString &key, const QVariant &) {
                if (key == SettingsKeys::TrayShowIcon || key == SettingsKeys::TrayCloseToTray)
                    onTraySettingsChanged();
                else if (key == SettingsKeys::ShowLogs)
                    applyLogsVisibility();
            });

    updateWindowIcon();
    createTrayIcon();
    applyLogsVisibility();
    onHostsChanged();

    // Даём окну и списку хостов отрисоваться, затем поднимаем отмеченные хосты.
    QTimer::singleShot(0, this, &MainWindow::startAutoStartHosts);
}

MainWindow::~MainWindow()
{
    if (m_hostManager) {
        QObject::disconnect(m_hostManager, nullptr, this, nullptr);
        m_hostManager->blockSignals(true);
    }
    SettingsManager::instance().disconnect(this);
    ThemeManager::instance().disconnect(this);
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

    m_mainSplitter = new QSplitter(Qt::Horizontal, central);
    m_mainSplitter->setHandleWidth(2);
    m_mainSplitter->setChildrenCollapsible(false);

    // ---- Left sidebar: host list ----
    auto *sidebar = new QFrame(m_mainSplitter);
    sidebar->setObjectName(QStringLiteral("HostSidebar"));
    sidebar->setMinimumWidth(230);
    sidebar->setMaximumWidth(360);

    auto *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(14, 16, 14, 16);
    sidebarLayout->setSpacing(10);

    auto *hostsLabel = new QLabel(tr("Хосты"), sidebar);
    hostsLabel->setObjectName(QStringLiteral("SectionLabel"));

    m_hostList = new QListWidget(sidebar);
    m_hostList->setObjectName(QStringLiteral("HostList"));
    m_hostList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_hostList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_hostList->setSpacing(2);

    m_addButton = new QPushButton(tr("Создать хост…"), sidebar);
    m_addButton->setObjectName(QStringLiteral("PrimaryButton"));

    m_addExistingButton = new QPushButton(tr("Добавить существующий…"), sidebar);
    m_addExistingButton->setObjectName(QStringLiteral("LinkButton"));

    sidebarLayout->addWidget(hostsLabel);
    sidebarLayout->addWidget(m_hostList, 1);
    sidebarLayout->addWidget(m_addButton);
    sidebarLayout->addWidget(m_addExistingButton);

    connect(m_hostList, &QListWidget::currentItemChanged,
            this, &MainWindow::onHostSelectionChanged);
    connect(m_addButton, &QPushButton::clicked, this, &MainWindow::createHost);
    connect(m_addExistingButton, &QPushButton::clicked, this, &MainWindow::addHost);

    // ---- Right side: details + logs ----
    m_rightSplitter = new QSplitter(Qt::Vertical, m_mainSplitter);
    m_rightSplitter->setHandleWidth(2);
    m_rightSplitter->setChildrenCollapsible(false);

    m_detailStack = new QStackedWidget(m_rightSplitter);

    auto *emptyPage = new QWidget(m_detailStack);
    auto *emptyLayout = new QVBoxLayout(emptyPage);
    emptyLayout->setContentsMargins(24, 24, 24, 24);
    emptyLayout->setSpacing(8);
    emptyLayout->addStretch();

    auto *emptyTitle = new QLabel(tr("Пока здесь пусто"), emptyPage);
    emptyTitle->setObjectName(QStringLiteral("EmptyStateTitle"));
    emptyTitle->setAlignment(Qt::AlignCenter);

    auto *emptyHint = new QLabel(tr("Нажмите «Создать хост…», чтобы добавить сервис за пару шагов. Если у вас уже есть host.json — используйте «Добавить существующий…»."),
                                 emptyPage);
    emptyHint->setObjectName(QStringLiteral("EmptyStateHint"));
    emptyHint->setAlignment(Qt::AlignCenter);
    emptyHint->setWordWrap(true);

    emptyLayout->addWidget(emptyTitle);
    emptyLayout->addWidget(emptyHint);
    emptyLayout->addStretch();
    m_detailStack->addWidget(emptyPage);

    auto *detailPage = new QFrame(m_detailStack);
    detailPage->setObjectName(QStringLiteral("DetailPanel"));

    auto *detailsLayout = new QVBoxLayout(detailPage);
    detailsLayout->setContentsMargins(24, 24, 24, 16);
    detailsLayout->setSpacing(12);

    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(12);

    m_detailName = new QLabel(detailPage);
    m_detailName->setObjectName(QStringLiteral("DetailName"));
    m_detailName->setWordWrap(true);
    m_detailState = new QLabel(detailPage);
    m_detailState->setObjectName(QStringLiteral("HostState"));
    m_detailState->setProperty("state", QStringLiteral("stopped"));
    m_detailState->setText(HostProcess::stateText(HostProcess::State::Stopped));

    titleRow->addWidget(m_detailName, 1);
    titleRow->addWidget(m_detailState, 0, Qt::AlignTop | Qt::AlignRight);
    detailsLayout->addLayout(titleRow);

    m_detailError = new QLabel(detailPage);
    m_detailError->setObjectName(QStringLiteral("ErrorText"));
    m_detailError->setWordWrap(true);
    m_detailError->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_detailError->hide();
    detailsLayout->addWidget(m_detailError);

    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(8);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto makeValueLabel = [detailPage]() {
        auto *label = new QLabel(detailPage);
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return label;
    };

    m_detailPath = makeValueLabel();
    m_detailCommand = makeValueLabel();
    m_detailPort = makeValueLabel();
    m_detailPid = makeValueLabel();

    form->addRow(tr("Папка:"), m_detailPath);
    form->addRow(tr("Команда:"), m_detailCommand);
    form->addRow(tr("Порт:"), m_detailPort);
    form->addRow(tr("PID:"), m_detailPid);
    detailsLayout->addLayout(form);

    auto *buttonsRow = new QHBoxLayout;
    buttonsRow->setSpacing(8);

    m_startButton = new QPushButton(tr("Запустить"), detailPage);
    m_startButton->setObjectName(QStringLiteral("PrimaryButton"));
    m_stopButton = new QPushButton(tr("Остановить"), detailPage);
    m_restartButton = new QPushButton(tr("Перезапустить"), detailPage);
    m_editButton = new QPushButton(tr("Редактировать"), detailPage);
    m_openFolderButton = new QPushButton(tr("Открыть папку"), detailPage);
    m_removeButton = new QPushButton(tr("Убрать хост"), detailPage);
    m_removeButton->setObjectName(QStringLiteral("DangerButton"));

    buttonsRow->addWidget(m_startButton);
    buttonsRow->addWidget(m_stopButton);
    buttonsRow->addWidget(m_restartButton);
    buttonsRow->addStretch();
    buttonsRow->addWidget(m_editButton);
    buttonsRow->addWidget(m_openFolderButton);
    buttonsRow->addWidget(m_removeButton);
    detailsLayout->addLayout(buttonsRow);
    detailsLayout->addStretch();

    connect(m_startButton, &QPushButton::clicked, this, &MainWindow::startSelectedHost);
    connect(m_stopButton, &QPushButton::clicked, this, &MainWindow::stopSelectedHost);
    connect(m_restartButton, &QPushButton::clicked, this, &MainWindow::restartSelectedHost);
    connect(m_editButton, &QPushButton::clicked, this, &MainWindow::editSelectedHost);
    connect(m_openFolderButton, &QPushButton::clicked, this, &MainWindow::openSelectedHostFolder);
    connect(m_removeButton, &QPushButton::clicked, this, &MainWindow::removeSelectedHost);

    m_detailStack->addWidget(detailPage);

    m_logPanel = new QFrame(m_rightSplitter);
    m_logPanel->setObjectName(QStringLiteral("LogPanel"));

    auto *logLayout = new QVBoxLayout(m_logPanel);
    logLayout->setContentsMargins(16, 10, 16, 12);
    logLayout->setSpacing(6);

    auto *logLabel = new QLabel(tr("Логи"), m_logPanel);
    logLabel->setObjectName(QStringLiteral("SectionLabel"));

    auto *logHeader = new QHBoxLayout;
    logHeader->setSpacing(8);
    logHeader->addWidget(logLabel);
    logHeader->addStretch();
    m_logFilterEdit = new QLineEdit(m_logPanel);
    m_logFilterEdit->setObjectName(QStringLiteral("LogFilter"));
    m_logFilterEdit->setPlaceholderText(tr("Поиск по логам…"));
    m_logFilterEdit->setClearButtonEnabled(true);
    m_logFilterEdit->setMaximumWidth(240);
    m_logFilterEdit->setToolTip(tr("Оставить строки, содержащие этот текст (без учёта регистра)"));
    connect(m_logFilterEdit, &QLineEdit::textChanged, this, [this](const QString &) { updateLogView(); });

    auto *logCopyButton = new QPushButton(tr("Копировать"), m_logPanel);
    logCopyButton->setObjectName(QStringLiteral("LogCopyButton"));
    logCopyButton->setAutoDefault(false);
    logCopyButton->setToolTip(tr("Скопировать видимые строки логов в буфер обмена"));
    connect(logCopyButton, &QPushButton::clicked, this, [this]() {
        m_logConsole->selectAll();
        m_logConsole->copy();
    });

    auto *logSaveButton = new QPushButton(tr("Сохранить…"), m_logPanel);
    logSaveButton->setObjectName(QStringLiteral("LogSaveButton"));
    logSaveButton->setAutoDefault(false);
    logSaveButton->setToolTip(tr("Сохранить все логи выбранного хоста в текстовый файл"));
    connect(logSaveButton, &QPushButton::clicked, this, &MainWindow::saveSelectedHostLogs);

    logHeader->addWidget(m_logFilterEdit);
    logHeader->addWidget(logCopyButton);
    logHeader->addWidget(logSaveButton);

    m_logConsole = new QPlainTextEdit(m_logPanel);
    m_logConsole->setObjectName(QStringLiteral("LogConsole"));
    m_logConsole->setReadOnly(true);
    m_logConsole->setMaximumBlockCount(5000);
    m_logConsole->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logConsole->setPlaceholderText(tr("Здесь будут логи выбранного хоста"));
    m_logConsole->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    logLayout->addLayout(logHeader);
    logLayout->addWidget(m_logConsole, 1);

    m_rightSplitter->addWidget(m_detailStack);
    m_rightSplitter->addWidget(m_logPanel);
    m_rightSplitter->setStretchFactor(0, 2);
    m_rightSplitter->setStretchFactor(1, 1);
    m_rightSplitter->setSizes({520, 240});

    m_mainSplitter->addWidget(sidebar);
    m_mainSplitter->addWidget(m_rightSplitter);
    m_mainSplitter->setStretchFactor(0, 0);
    m_mainSplitter->setStretchFactor(1, 1);
    m_mainSplitter->setSizes({260, 940});

    rootLayout->addWidget(m_mainSplitter, 1);
    setCentralWidget(central);
}

void MainWindow::createMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(tr("Файл"));

    QAction *createHostAction = fileMenu->addAction(tr("Создать хост…"));
    createHostAction->setShortcut(QKeySequence::New);
    connect(createHostAction, &QAction::triggered, this, &MainWindow::createHost);

    QAction *addHostAction = fileMenu->addAction(tr("Добавить существующий…"));
    addHostAction->setShortcut(QKeySequence::Open);
    connect(addHostAction, &QAction::triggered, this, &MainWindow::addHost);

    fileMenu->addSeparator();
    QAction *quitAction = fileMenu->addAction(tr("Выход"));
    QList<QKeySequence> quitShortcuts{QKeySequence(QStringLiteral("Ctrl+Q"))};
    const QKeySequence standardQuit(QKeySequence::Quit);
    if (!standardQuit.isEmpty() && !quitShortcuts.contains(standardQuit))
        quitShortcuts.append(standardQuit);
    quitAction->setShortcuts(quitShortcuts);
    quitAction->setMenuRole(QAction::QuitRole);
    connect(quitAction, &QAction::triggered, this, &MainWindow::quitApplication);

    QMenu *viewMenu = menuBar()->addMenu(tr("Вид"));
    m_showLogsAction = viewMenu->addAction(tr("Показывать логи"));
    m_showLogsAction->setCheckable(true);
    m_showLogsAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    connect(m_showLogsAction, &QAction::triggered, this, [](bool checked) {
        SettingsManager::instance().setValue(SettingsKeys::ShowLogs, checked);
    });

    QMenu *settingsMenu = menuBar()->addMenu(tr("Настройки"));
    QAction *appearanceAction = settingsMenu->addAction(tr("Оформление…"));
    // The comma key itself is layout-dependent; Ctrl+б covers the Russian layout.
    appearanceAction->setShortcuts({QKeySequence(QStringLiteral("Ctrl+,")),
                                    QKeySequence(QStringLiteral("Ctrl+б"))});
    appearanceAction->setMenuRole(QAction::PreferencesRole);
    connect(appearanceAction, &QAction::triggered, this, &MainWindow::openSettings);
}

void MainWindow::openSettings()
{
    SettingsDialog dialog(this);
    dialog.exec();
}

void MainWindow::createHost()
{
    HostWizardDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    const HostConfig config = dialog.config();
    const QString folder = QDir::cleanPath(config.folderPath);

    if (!dialog.openExisting()) {
        QString error;
        if (!config.save(&error)) {
            QMessageBox::warning(this, tr("Не удалось создать host.json"), error);
            return;
        }
    }

    if (!m_hostManager->entryForFolder(folder)) {
        QString error;
        if (!m_hostManager->addHost(folder, &error)) {
            QMessageBox::warning(this, tr("Не удалось добавить хост"), error);
            return;
        }
    }

    setSelectedFolder(folder);

    if (dialog.startAfterAdd()) {
        const HostManager::Entry *entry = m_hostManager->entryForFolder(folder);
        if (entry && entry->valid && entry->process)
            entry->process->start();
    }
}

void MainWindow::addHost()
{
    const QString folder = QFileDialog::getExistingDirectory(
        this, tr("Выберите папку хоста"), QString(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (folder.isEmpty())
        return;

    QString error;
    if (!m_hostManager->addHost(folder, &error)) {
        QMessageBox::warning(this, tr("Не удалось добавить хост"), error);
        return;
    }

    const QString normalized = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
    setSelectedFolder(normalized);
}

void MainWindow::removeSelectedHost()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (!entry)
        return;

    const QString folderPath = entry->folderPath;
    const QString displayName = entry->valid
        ? entry->config.name
        : QFileInfo(entry->folderPath).fileName();

    QString question = tr("Убрать хост «%1» из списка VoidHost? Файлы на диске не удаляются.").arg(displayName);
    if (entry->valid && entry->process && entry->process->isActive())
        question += tr("\nЗапущенный процесс будет остановлен.");

    QMessageBox box(QMessageBox::Question, tr("Убрать хост"), question, QMessageBox::NoButton, this);
    QPushButton *removeButton = box.addButton(tr("Убрать"), QMessageBox::DestructiveRole);
    box.addButton(tr("Отмена"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != removeButton)
        return;

    QString error;
    if (!m_hostManager->removeHost(folderPath, &error))
        QMessageBox::warning(this, tr("Не удалось убрать хост"), error);
}

void MainWindow::startSelectedHost()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (entry && entry->valid && entry->process)
        entry->process->start();
}

void MainWindow::startAutoStartHosts()
{
    if (m_autoStartHandled)
        return;
    m_autoStartHandled = true;

    const QList<HostManager::Entry> entries = m_hostManager->entries();
    for (const HostManager::Entry &entry : entries) {
        if (!entry.valid || !entry.process || !entry.config.autoStart)
            continue;
        if (entry.process->state() == HostProcess::State::Stopped)
            entry.process->start();
    }
}

void MainWindow::stopSelectedHost()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (entry && entry->valid && entry->process)
        entry->process->stop();
}

void MainWindow::restartSelectedHost()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (entry && entry->valid && entry->process)
        entry->process->restart();
}

void MainWindow::editSelectedHost()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (!entry || !entry->valid || !entry->process || entry->process->isActive())
        return;

    const QString folder = entry->folderPath;
    HostWizardDialog dialog(entry->config, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    if (!m_hostManager->reloadHost(folder)) {
        QMessageBox::warning(this, tr("Не удалось перечитать хост"),
                             tr("Не удалось перечитать настройки хоста из host.json."));
        return;
    }
    setSelectedFolder(folder);
}

void MainWindow::openSelectedHostFolder()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (!entry)
        return;

#ifdef Q_OS_WIN
    if (openFolderInExplorer(entry->folderPath))
        return;
#endif

    if (QDesktopServices::openUrl(QUrl::fromLocalFile(entry->folderPath)))
        return;

    showFolderContentsFallback(this, entry->folderPath);
}

void MainWindow::onHostsChanged()
{
    m_entries = m_hostManager->entries();
    const QString previousFolder = m_selectedFolder;
    int selectedRow = -1;

    {
        const QSignalBlocker blocker(m_hostList);
        m_hostList->clear();

        for (int i = 0; i < m_entries.size(); ++i) {
            const HostManager::Entry &entry = m_entries.at(i);
            auto *item = new QListWidgetItem;
            item->setData(Qt::UserRole, entry.folderPath);
            item->setSizeHint(QSize(0, 54));
            updateHostItem(item, entry);
            m_hostList->addItem(item);

            if (entry.folderPath == previousFolder)
                selectedRow = i;
        }

        if (selectedRow < 0 && !m_entries.isEmpty())
            selectedRow = 0;

        if (selectedRow >= 0)
            m_hostList->setCurrentRow(selectedRow);
    }

    if (selectedRow >= 0)
        m_selectedFolder = m_entries.at(selectedRow).folderPath;
    else
        m_selectedFolder.clear();

    updateSelectedHostView();
    updateTrayTooltip();
}

void MainWindow::onHostStateChanged(const QString &folderPath, HostProcess::State state)
{
    Q_UNUSED(state);
    const HostManager::Entry *entry = entryForFolder(folderPath);
    QListWidgetItem *item = itemForFolder(folderPath);
    if (entry && item)
        updateHostItem(item, *entry);

    if (folderPath == m_selectedFolder)
        updateSelectedHostView();

    updateTrayTooltip();
}

void MainWindow::onHostLogLine(const QString &folderPath, const QString &line)
{
    if (folderPath != m_selectedFolder)
        return;

    const HostManager::Entry *entry = entryForFolder(folderPath);
    if (!entry || !entry->valid || !entry->process)
        return;
    const QList<HostLogEntry> entries = entry->process->logEntries();
    if (entries.isEmpty() || entries.last().text != line)
        return;
    const HostLogEntry &logEntry = entries.last();
    const QString filter = m_logFilterEdit->text().trimmed();
    if (!filter.isEmpty() && !logEntry.formattedText().contains(filter, Qt::CaseInsensitive))
        return;
    m_logConsole->appendPlainText(logEntry.formattedText());
    QScrollBar *scrollBar = m_logConsole->verticalScrollBar();
    scrollBar->setValue(scrollBar->maximum());
}

void MainWindow::onHostSelectionChanged()
{
    const QListWidgetItem *item = m_hostList->currentItem();
    m_selectedFolder = item ? item->data(Qt::UserRole).toString() : QString();
    updateSelectedHostView();
}

void MainWindow::onThemeChanged()
{
    // Status dots are pixmaps coloured from the current theme, so rebuild them.
    updateWindowIcon();
    onHostsChanged();
}

void MainWindow::updateHostItem(QListWidgetItem *item, const HostManager::Entry &entry) const
{
    if (!item)
        return;

    if (entry.valid && entry.process) {
        const HostProcess::State state = entry.process->state();
        item->setText(entry.config.name + QLatin1Char('\n') + HostProcess::stateText(state));
        item->setIcon(dotIcon(stateColor(state)));
    } else {
        const QString folderName = QFileInfo(entry.folderPath).fileName();
        const QString displayName = folderName.isEmpty() ? tr("Хост") : folderName;
        item->setText(displayName + QLatin1Char('\n') + tr("Ошибка конфигурации"));
        item->setIcon(dotIcon(ThemeManager::instance().color(QStringLiteral("danger"))));
    }
}

const HostManager::Entry *MainWindow::entryForFolder(const QString &folderPath) const
{
    for (const HostManager::Entry &entry : m_entries) {
        if (entry.folderPath == folderPath)
            return &entry;
    }
    return nullptr;
}

QListWidgetItem *MainWindow::itemForFolder(const QString &folderPath) const
{
    for (int i = 0; i < m_hostList->count(); ++i) {
        QListWidgetItem *item = m_hostList->item(i);
        if (item->data(Qt::UserRole).toString() == folderPath)
            return item;
    }
    return nullptr;
}

void MainWindow::setSelectedFolder(const QString &folderPath)
{
    QListWidgetItem *item = itemForFolder(folderPath);
    if (item)
        m_hostList->setCurrentItem(item);
}

void MainWindow::updateSelectedHostView()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (!entry) {
        m_detailStack->setCurrentIndex(0);
        m_logConsole->clear();
        return;
    }

    m_detailStack->setCurrentIndex(1);
    m_detailPath->setText(QDir::toNativeSeparators(entry->folderPath));
    m_openFolderButton->setEnabled(QDir(entry->folderPath).exists());

    if (!entry->valid) {
        const QString folderName = QFileInfo(entry->folderPath).fileName();
        m_detailName->setText(folderName.isEmpty() ? tr("Хост") : folderName);
        applyStateProperty(m_detailState, QStringLiteral("error"));
        m_detailState->setText(tr("Ошибка"));
        m_detailCommand->setText(QStringLiteral("—"));
        m_detailPort->setText(QStringLiteral("—"));
        m_detailPid->setText(QStringLiteral("—"));
        m_detailError->setText(entry->error);
        m_detailError->show();
        m_startButton->setEnabled(false);
        m_stopButton->setEnabled(false);
        m_restartButton->setEnabled(false);
        m_editButton->setEnabled(false);
        m_removeButton->setEnabled(true);
        m_logConsole->clear();
        return;
    }

    HostProcess *process = entry->process;
    if (!process) {
        return;
    }

    const HostProcess::State state = process->state();
    m_detailName->setText(entry->config.name);
    applyStateProperty(m_detailState, stateKey(state));
    m_detailState->setText(HostProcess::stateText(state));
    m_detailCommand->setText(commandLine(entry->config));
    m_detailCommand->setToolTip(QDir::toNativeSeparators(entry->config.resolvedProgram()));
    m_detailPort->setText(entry->config.port.has_value()
                              ? QString::number(*entry->config.port)
                              : QStringLiteral("—"));
    m_detailPid->setText(process->pid() > 0 ? QString::number(process->pid()) : QStringLiteral("—"));

    const QString error = process->lastError();
    m_detailError->setText(error);
    m_detailError->setVisible(!error.isEmpty());

    const bool active = process->isActive();
    m_startButton->setEnabled(!active);
    m_stopButton->setEnabled(active);
    m_restartButton->setEnabled(true);
    m_editButton->setEnabled(!active);
    m_editButton->setToolTip(active ? tr("Остановите хост, чтобы изменить настройки")
                                    : tr("Изменить настройки хоста"));
    m_removeButton->setEnabled(true);

    updateLogView();
}

void MainWindow::updateLogView()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (!entry) {
        m_logConsole->clear();
        return;
    }

    if (entry->valid && entry->process) {
        const QString filter = m_logFilterEdit->text().trimmed();
        QStringList lines;
        for (const HostLogEntry &logEntry : entry->process->logEntries()) {
            if (filter.isEmpty() || logEntry.formattedText().contains(filter, Qt::CaseInsensitive))
                lines.append(logEntry.formattedText());
        }
        m_logConsole->setPlainText(lines.join(QLatin1Char('\n')));
        QScrollBar *scrollBar = m_logConsole->verticalScrollBar();
        scrollBar->setValue(scrollBar->maximum());
    } else {
        m_logConsole->clear();
    }
}

void MainWindow::saveSelectedHostLogs()
{
    const HostManager::Entry *entry = entryForFolder(m_selectedFolder);
    if (!entry || !entry->valid || !entry->process)
        return;

    const QString initial = QDir(QDir::homePath()).filePath(QStringLiteral("VoidHost-logs.txt"));
    const QString filePath = QFileDialog::getSaveFileName(
        this, tr("Сохранить логи"), initial, tr("Текстовые файлы (*.txt);;Все файлы (*)"));
    if (filePath.isEmpty())
        return;

    QString error;
    if (!entry->process->saveLogs(filePath, &error))
        QMessageBox::warning(this, tr("Не удалось сохранить логи"), error);
}

QIcon MainWindow::dotIcon(const QColor &color) const
{
    QPixmap pixmap(12, 12);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(QRectF(1.5, 1.5, 9.0, 9.0));
    return QIcon(pixmap);
}

QColor MainWindow::stateColor(HostProcess::State state) const
{
    switch (state) {
    case HostProcess::State::Running:
        return ThemeManager::instance().color(QStringLiteral("success"));
    case HostProcess::State::Starting:
    case HostProcess::State::Stopping:
        return ThemeManager::instance().color(QStringLiteral("warning"));
    case HostProcess::State::Error:
        return ThemeManager::instance().color(QStringLiteral("danger"));
    case HostProcess::State::Stopped:
        break;
    }
    return ThemeManager::instance().color(QStringLiteral("textMuted"));
}

void MainWindow::updateWindowIcon()
{
    const QIcon icon = makeVoidHostIcon(ThemeManager::instance().color(QStringLiteral("accent")),
                                        ThemeManager::instance().color(QStringLiteral("accentText")));
    setWindowIcon(icon);
    QApplication::setWindowIcon(icon);
    if (m_trayIcon)
        m_trayIcon->setIcon(icon);
}

void MainWindow::createTrayIcon()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    if (m_trayIcon) {
        updateTrayVisibility();
        return;
    }

    m_trayIcon = new QSystemTrayIcon(this);
    m_trayMenu = new QMenu(this);
    m_trayMenu->setObjectName(QStringLiteral("TrayMenu"));

    QAction *showAction = m_trayMenu->addAction(tr("Открыть VoidHost"));
    connect(showAction, &QAction::triggered, this, &MainWindow::showWindowFromTray);
    m_trayMenu->addSeparator();

    m_trayHostsMenu = m_trayMenu->addMenu(tr("Хосты"));
    m_trayHostsMenu->setObjectName(QStringLiteral("TrayHostsMenu"));
    connect(m_trayHostsMenu, &QMenu::aboutToShow, this, &MainWindow::onTrayMenuAboutToShow);
    m_trayMenu->addSeparator();

    QAction *quitAction = m_trayMenu->addAction(tr("Выход"));
    connect(quitAction, &QAction::triggered, this, &MainWindow::quitApplication);

    m_trayIcon->setContextMenu(m_trayMenu);
    connect(m_trayIcon, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                    showWindowFromTray();
            });

    m_trayIcon->setIcon(windowIcon());
    updateTrayTooltip();
    updateTrayVisibility();
}

void MainWindow::updateTrayVisibility()
{
    if (!m_trayIcon)
        return;

    if (SettingsManager::instance().boolValue(SettingsKeys::TrayShowIcon, true))
        m_trayIcon->show();
    else
        m_trayIcon->hide();
}

void MainWindow::onTraySettingsChanged()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    if (!m_trayIcon)
        createTrayIcon();
    else
        updateTrayVisibility();
}

void MainWindow::updateTrayTooltip()
{
    if (!m_trayIcon)
        return;

    int total = 0;
    int running = 0;
    const QList<HostManager::Entry> entries = m_hostManager->entries();
    for (const HostManager::Entry &entry : entries) {
        if (!entry.valid || !entry.process)
            continue;
        ++total;
        if (entry.process->isActive())
            ++running;
    }

    if (total == 0)
        m_trayIcon->setToolTip(tr("VoidHost — хостов нет"));
    else
        m_trayIcon->setToolTip(tr("VoidHost — запущено %1 из %2").arg(running).arg(total));
}

void MainWindow::onTrayMenuAboutToShow()
{
    if (!m_trayHostsMenu)
        return;

    m_trayHostsMenu->clear();
    const QList<HostManager::Entry> entries = m_hostManager->entries();
    if (entries.isEmpty()) {
        QAction *emptyAction = m_trayHostsMenu->addAction(tr("Хостов нет"));
        emptyAction->setEnabled(false);
        return;
    }

    for (const HostManager::Entry &entry : entries) {
        if (!entry.valid || !entry.process) {
            const QString folderName = QFileInfo(entry.folderPath).fileName();
            QAction *action = m_trayHostsMenu->addAction(
                tr("%1 — ошибка конфигурации").arg(folderName.isEmpty() ? tr("Хост") : folderName));
            action->setEnabled(false);
            continue;
        }

        const QString name = entry.config.name;
        const QString folderPath = entry.folderPath;
        const HostProcess::State state = entry.process->state();

        if (state == HostProcess::State::Starting || state == HostProcess::State::Stopping) {
            QAction *action = m_trayHostsMenu->addAction(
                tr("%1 — %2").arg(name, HostProcess::stateText(state).toLower()));
            action->setEnabled(false);
            continue;
        }

        const bool running = entry.process->isActive();
        QAction *action = m_trayHostsMenu->addAction(
            running ? tr("Остановить %1").arg(name) : tr("Запустить %1").arg(name));
        connect(action, &QAction::triggered, this, [this, folderPath, running]() {
            const HostManager::Entry *current = m_hostManager->entryForFolder(folderPath);
            if (!current || !current->valid || !current->process)
                return;
            if (running)
                current->process->stop();
            else
                current->process->start();
        });
    }
}

void MainWindow::showWindowFromTray()
{
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
}

void MainWindow::quitApplication()
{
    m_forceQuit = true;
    if (m_trayIcon)
        m_trayIcon->hide();
    close();
    QCoreApplication::quit();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    const bool trayVisible = m_trayIcon && m_trayIcon->isVisible();
    const bool closeToTray = SettingsManager::instance().boolValue(SettingsKeys::TrayCloseToTray, true);

    if (!m_forceQuit && trayVisible && closeToTray) {
        event->ignore();
        hide();
        if (!m_trayHintShown) {
            m_trayHintShown = true;
            m_trayIcon->showMessage(tr("VoidHost"),
                                    tr("Приложение свёрнуто в трей. Двойной клик по значку откроет окно."),
                                    QSystemTrayIcon::Information, 4000);
        }
        return;
    }

    QMainWindow::closeEvent(event);
}

void MainWindow::applyLogsVisibility()
{
    const bool show = SettingsManager::instance().boolValue(SettingsKeys::ShowLogs, false);

    if (m_showLogsAction) {
        const QSignalBlocker blocker(m_showLogsAction);
        m_showLogsAction->setChecked(show);
    }

    if (!m_logPanel)
        return;

    if (!show) {
        m_logPanel->hide();
        return;
    }

    if (!m_logPanel->isHidden())
        return;

    m_logPanel->show();

    if (m_rightSplitter) {
        const QList<int> sizes = m_rightSplitter->sizes();
        if (sizes.size() == 2 && sizes.at(1) < 120) {
            const int total = sizes.at(0) + sizes.at(1);
            if (total > 0)
                m_rightSplitter->setSizes({total * 2 / 3, total / 3});
        }
    }
}
