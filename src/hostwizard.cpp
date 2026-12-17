#include "hostwizard.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTcpServer>
#include <QVBoxLayout>
#include <QWidget>

namespace {

QWidget *makeRow(QWidget *field, QWidget *button, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    layout->addWidget(field, 1);
    layout->addWidget(button);
    return row;
}

int freePortSuggestion()
{
    for (int port = 8080; port < 8100; ++port) {
        QTcpServer probe;
        if (probe.listen(QHostAddress::LocalHost, static_cast<quint16>(port))) {
            probe.close();
            return port;
        }
    }
    return 8080;
}

QString findExecutable(const QStringList &names)
{
    for (const QString &name : names) {
        const QString path = QStandardPaths::findExecutable(name);
        if (!path.isEmpty())
            return QDir::cleanPath(path);
    }
    return {};
}

} // namespace

HostWizardDialog::HostWizardDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Новый хост"));
    setMinimumWidth(620);

    m_nameEdit = new QLineEdit(this);
    m_nameEdit->setObjectName(QStringLiteral("WizardName"));
    m_nameEdit->setPlaceholderText(tr("Например, Мой сервис"));

    m_programEdit = new QLineEdit(this);
    m_programEdit->setObjectName(QStringLiteral("WizardProgram"));
    m_programEdit->setPlaceholderText(tr("Путь к программе или скрипту"));
    m_programEdit->setToolTip(tr("Поддерживаются .exe, .py, .bat, .cmd и .ps1"));
    auto *programBrowse = new QPushButton(tr("Обзор…"), this);
    programBrowse->setAutoDefault(false);
    programBrowse->setDefault(false);
    connect(programBrowse, &QPushButton::clicked, this, &HostWizardDialog::browseProgram);
    connect(m_programEdit, &QLineEdit::textChanged, this, &HostWizardDialog::onProgramChanged);

    m_portCheck = new QCheckBox(tr("Программа открывает порт (веб-сервис)"), this);
    m_portCheck->setObjectName(QStringLiteral("WizardPortCheck"));
    m_portEdit = new QLineEdit(this);
    m_portEdit->setObjectName(QStringLiteral("WizardPort"));
    m_portEdit->setValidator(new QIntValidator(1, 65535, m_portEdit));
    m_portEdit->setText(QString::number(freePortSuggestion()));
    m_portEdit->setMinimumWidth(90);
    m_portEdit->setAlignment(Qt::AlignRight);
    m_portEdit->setEnabled(false);
    connect(m_portCheck, &QCheckBox::toggled, m_portEdit, &QWidget::setEnabled);

    auto *portRow = new QWidget(this);
    auto *portLayout = new QHBoxLayout(portRow);
    portLayout->setContentsMargins(0, 0, 0, 0);
    portLayout->setSpacing(8);
    portLayout->addWidget(m_portCheck);
    portLayout->addWidget(m_portEdit);
    portLayout->addStretch();

    m_startCheck = new QCheckBox(tr("Запустить после добавления"), this);
    m_startCheck->setObjectName(QStringLiteral("WizardStart"));
    m_startCheck->setChecked(true);

    m_advancedGroup = new QGroupBox(tr("Дополнительно"), this);
    m_advancedGroup->setObjectName(QStringLiteral("WizardAdvanced"));
    m_advancedGroup->setCheckable(true);
    m_advancedGroup->setChecked(false);

    auto *advancedForm = new QFormLayout(m_advancedGroup);
    advancedForm->setContentsMargins(12, 12, 12, 12);
    advancedForm->setVerticalSpacing(8);

    m_workingDirEdit = new QLineEdit(m_advancedGroup);
    m_workingDirEdit->setObjectName(QStringLiteral("WizardWorkingDir"));
    m_workingDirEdit->setPlaceholderText(tr("Папка программы"));
    auto *workDirectoriesButton = new QPushButton(tr("Обзор…"), m_advancedGroup);
    workDirectoriesButton->setAutoDefault(false);
    workDirectoriesButton->setDefault(false);
    connect(workDirectoriesButton, &QPushButton::clicked, this, &HostWizardDialog::browseWorkingDirectory);

    m_argsEdit = new QLineEdit(m_advancedGroup);
    m_argsEdit->setObjectName(QStringLiteral("WizardArgs"));
    m_argsEdit->setPlaceholderText(tr("Например: --port 8080"));

    m_envEdit = new QPlainTextEdit(m_advancedGroup);
    m_envEdit->setObjectName(QStringLiteral("WizardEnv"));
    m_envEdit->setPlaceholderText(tr("KEY=VALUE — по одной переменной на строку"));
    m_envEdit->setFixedHeight(72);

    advancedForm->addRow(tr("Рабочая папка:"),
                         makeRow(m_workingDirEdit, workDirectoriesButton, m_advancedGroup));
    advancedForm->addRow(tr("Аргументы запуска:"), m_argsEdit);
    advancedForm->addRow(tr("Переменные окружения:"), m_envEdit);

    auto *hint = new QLabel(tr("host.json будет создан в папке программы. Порт нужен только веб-сервису: VHost проверит, что он свободен, и покажет «Работает», когда сервис начнёт отвечать."), this);
    hint->setObjectName(QStringLiteral("HintText"));
    hint->setWordWrap(true);

    auto *form = new QFormLayout;
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    form->addRow(tr("Имя хоста:"), m_nameEdit);
    form->addRow(tr("Программа:"), makeRow(m_programEdit, programBrowse, this));
    form->addRow(tr("Порт:"), portRow);
    form->addRow(m_startCheck);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton *createButton = buttons->button(QDialogButtonBox::Ok);
    createButton->setText(tr("Создать"));
    createButton->setObjectName(QStringLiteral("PrimaryButton"));
    createButton->setDefault(true);
    createButton->setAutoDefault(true);
    QPushButton *cancelButton = buttons->button(QDialogButtonBox::Cancel);
    cancelButton->setText(tr("Отмена"));
    cancelButton->setAutoDefault(false);
    cancelButton->setDefault(false);
    connect(buttons, &QDialogButtonBox::accepted, this, &HostWizardDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &HostWizardDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(12);
    layout->addLayout(form);
    layout->addWidget(hint);
    layout->addWidget(m_advancedGroup);
    layout->addWidget(buttons);
}

void HostWizardDialog::browseProgram()
{
    QString startDir = QDir::homePath();
    const QString current = m_programEdit->text().trimmed();
    if (!current.isEmpty()) {
        const QFileInfo info(current);
        if (info.absoluteDir().exists())
            startDir = info.absolutePath();
    }

#ifdef Q_OS_WIN
    const QString filter = tr("Программы и скрипты (*.exe *.com *.py *.bat *.cmd *.ps1);;Все файлы (*)");
#else
    const QString filter = tr("Все файлы (*)");
#endif
    const QString path = QFileDialog::getOpenFileName(this, tr("Выберите программу или скрипт"),
                                                      startDir, filter);
    if (!path.isEmpty())
        m_programEdit->setText(QDir::toNativeSeparators(path));
}

void HostWizardDialog::browseWorkingDirectory()
{
    QString startDir = QDir::homePath();
    const QString current = m_workingDirEdit->text().trimmed();
    if (!current.isEmpty()) {
        const QFileInfo info(current);
        if (info.absoluteDir().exists())
            startDir = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    } else if (!m_programEdit->text().trimmed().isEmpty()) {
        startDir = QFileInfo(m_programEdit->text().trimmed()).absolutePath();
    }

    const QString path = QFileDialog::getExistingDirectory(this, tr("Выберите рабочую папку"),
                                                           startDir);
    if (!path.isEmpty())
        m_workingDirEdit->setText(QDir::toNativeSeparators(path));
}

void HostWizardDialog::onProgramChanged()
{
    const QString path = m_programEdit->text().trimmed();
    if (path.isEmpty())
        return;

    const QFileInfo info(path);
    const QString baseName = info.completeBaseName();
    if (!baseName.isEmpty()
        && (m_nameEdit->text().trimmed().isEmpty() || m_nameEdit->text() == m_autoName)) {
        m_autoName = baseName;
        m_nameEdit->setText(baseName);
    }
}

bool HostWizardDialog::buildConfig(QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (error)
        error->clear();

    const QString name = m_nameEdit->text().trimmed();
    if (name.isEmpty())
        return fail(tr("Укажите имя хоста"));

    const QString programText = m_programEdit->text().trimmed();
    if (programText.isEmpty())
        return fail(tr("Укажите программу"));

    const QString program = QDir::cleanPath(QFileInfo(programText).absoluteFilePath());
    if (!QFileInfo(program).isFile())
        return fail(tr("Программа не найдена: %1").arg(program));

    HostConfig config;
    config.folderPath = QFileInfo(program).absolutePath();
    config.name = name;
    config.workingDirectory = QStringLiteral(".");

    const QFileInfo programInfo(program);
    const QString suffix = programInfo.suffix().toLower();
    if (suffix == QLatin1String("py")) {
        const QString python = findExecutable({QStringLiteral("python"),
                                                QStringLiteral("python3"),
                                                QStringLiteral("py")});
        if (python.isEmpty())
            return fail(tr("Для запуска .py нужен Python в PATH. Установите Python или выберите .exe."));
        config.command = python;
        config.args = {programInfo.fileName()};
    } else if (suffix == QLatin1String("ps1")) {
        const QString powershell = findExecutable({QStringLiteral("powershell.exe"),
                                                    QStringLiteral("pwsh.exe")});
        if (powershell.isEmpty())
            return fail(tr("Не найден PowerShell для запуска .ps1-скрипта."));
        config.command = powershell;
        config.args = {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"),
                       QStringLiteral("Bypass"), QStringLiteral("-File"), programInfo.fileName()};
    } else if (suffix == QLatin1String("bat") || suffix == QLatin1String("cmd")) {
        const QString commandPrompt = findExecutable({QStringLiteral("cmd.exe")});
        config.command = commandPrompt.isEmpty() ? QStringLiteral("cmd.exe") : commandPrompt;
        config.args = {QStringLiteral("/d"), QStringLiteral("/c"), programInfo.fileName()};
    } else {
        // The program sits in the host folder, so store only its file name.
        config.command = programInfo.fileName();
    }

    if (m_advancedGroup->isChecked()) {
        const QString workingDir = m_workingDirEdit->text().trimmed();
        if (!workingDir.isEmpty())
            config.workingDirectory = QDir::fromNativeSeparators(workingDir);
        if (!QDir(config.resolvedWorkingDirectory()).exists())
            return fail(tr("Рабочая папка не найдена: %1").arg(config.resolvedWorkingDirectory()));

        config.args += QProcess::splitCommand(m_argsEdit->text());

        const QStringList lines = m_envEdit->toPlainText().split(QLatin1Char('\n'));
        for (const QString &rawLine : lines) {
            const QString line = rawLine.trimmed();
            if (line.isEmpty())
                continue;
            const qsizetype equals = line.indexOf(QLatin1Char('='));
            if (equals <= 0)
                return fail(tr("Неверная строка окружения: «%1». Ожидается KEY=VALUE").arg(line));
            const QString key = line.left(equals).trimmed();
            if (key.isEmpty())
                return fail(tr("Пустое имя переменной окружения в строке: «%1»").arg(line));
            config.env.insert(key, line.mid(equals + 1));
        }
    }

    if (m_portCheck->isChecked()) {
        bool portOk = false;
        const int port = m_portEdit->text().trimmed().toInt(&portOk);
        if (!portOk || port < 1 || port > 65535)
            return fail(tr("Укажите корректный порт (1–65535)"));
        config.port = port;
    }

    m_config = config;
    return true;
}

void HostWizardDialog::accept()
{
    QString error;
    if (!buildConfig(&error)) {
        QMessageBox::warning(this, tr("Проверьте данные"), error);
        return;
    }

    m_openExisting = false;
    m_startAfterAdd = m_startCheck->isChecked();

    if (QFileInfo::exists(m_config.filePath())) {
        QMessageBox box(QMessageBox::Question, tr("Существующий хост"),
                        tr("В папке программы уже есть host.json. Добавить существующий хост в список?"),
                        QMessageBox::NoButton, this);
        QPushButton *addButton = box.addButton(tr("Добавить существующий"), QMessageBox::AcceptRole);
        box.addButton(tr("Отмена"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != addButton)
            return;
        m_openExisting = true;
    }

    QDialog::accept();
}
