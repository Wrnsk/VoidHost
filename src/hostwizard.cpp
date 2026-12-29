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
#include <QSpinBox>
#include <QTcpServer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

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

QString quoteArgument(const QString &argument)
{
    if (argument.isEmpty())
        return QStringLiteral("\"\"");

    bool needsQuotes = false;
    for (const QChar character : argument) {
        if (character.isSpace() || character == QLatin1Char('"')) {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes)
        return argument;

    // QProcess::splitCommand follows its own rules (not Windows or POSIX
    // shell quoting): wrap tokens with spaces in double quotes, and encode a
    // literal double quote as three consecutive double quotes.
    QString escaped = argument;
    escaped.replace(QLatin1Char('"'), QStringLiteral("\"\"\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString joinArguments(const QStringList &arguments)
{
    QStringList parts;
    parts.reserve(arguments.size());
    for (const QString &argument : arguments)
        parts.append(quoteArgument(argument));
    return parts.join(QLatin1Char(' '));
}

QString environmentText(const QHash<QString, QString> &environment)
{
    QStringList keys = environment.keys();
    std::sort(keys.begin(), keys.end());
    QStringList lines;
    for (const QString &key : keys)
        lines.append(key + QLatin1Char('=') + environment.value(key));
    return lines.join(QLatin1Char('\n'));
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
    const QString portTooltip = tr("VHost не передаёт порт программе. Укажите тот же порт в её настройках или аргументах (например, --port 8080). Перед запуском VHost проверит, что порт свободен, а после запуска будет подключаться к 127.0.0.1:<порт>, пока сервис не начнёт отвечать.");
    m_portCheck->setToolTip(portTooltip);
    m_portEdit->setToolTip(portTooltip);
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

    m_autoStartCheck = new QCheckBox(tr("Запускать при старте VoidHost"), this);
    m_autoStartCheck->setObjectName(QStringLiteral("WizardAutoStart"));
    m_autoStartCheck->setToolTip(tr("Запускать этот хост автоматически при каждом открытии VoidHost."));

    m_advancedGroup = new QGroupBox(tr("Дополнительно"), this);
    m_advancedGroup->setObjectName(QStringLiteral("WizardAdvanced"));

    auto *advancedForm = new QFormLayout(m_advancedGroup);
    advancedForm->setContentsMargins(12, 12, 12, 12);
    advancedForm->setVerticalSpacing(8);

    m_workingDirEdit = new QLineEdit(m_advancedGroup);
    m_workingDirEdit->setObjectName(QStringLiteral("WizardWorkingDir"));
    m_workingDirEdit->setPlaceholderText(tr("Папка программы (по умолчанию)"));
    m_workingDirEdit->setToolTip(tr("Относительный путь считается от папки host.json. Оставьте поле пустым, чтобы использовать саму папку хоста (в host.json это «.»)."));
    auto *workDirectoriesButton = new QPushButton(tr("Обзор…"), m_advancedGroup);
    workDirectoriesButton->setAutoDefault(false);
    workDirectoriesButton->setDefault(false);
    connect(workDirectoriesButton, &QPushButton::clicked, this, &HostWizardDialog::browseWorkingDirectory);

    m_argsEdit = new QLineEdit(m_advancedGroup);
    m_argsEdit->setObjectName(QStringLiteral("WizardArgs"));
    m_argsEdit->setPlaceholderText(tr("Например: --port 8080"));

    m_healthUrlEdit = new QLineEdit(m_advancedGroup);
    m_healthUrlEdit->setObjectName(QStringLiteral("WizardHealthUrl"));
    m_healthUrlEdit->setPlaceholderText(tr("Например, http://127.0.0.1:8080/health"));
    m_healthUrlEdit->setToolTip(tr("Если указан, VHost отправляет HTTP GET и ставит «Работает» при коде 200–399. Проверка по порту тогда не используется (порт остаётся для проверки занятости)."));

    m_stopTimeoutSpin = new QSpinBox(m_advancedGroup);
    m_stopTimeoutSpin->setObjectName(QStringLiteral("WizardStopTimeout"));
    m_stopTimeoutSpin->setRange(1, 300);
    m_stopTimeoutSpin->setValue(HostConfig::DefaultStopTimeoutSeconds);
    m_stopTimeoutSpin->setSuffix(tr(" с"));
    m_stopTimeoutSpin->setToolTip(tr("Сколько секунд ждать нормальной остановки процесса, прежде чем завершить дерево процессов принудительно."));
    if (QLineEdit *editor = m_stopTimeoutSpin->findChild<QLineEdit *>(QStringLiteral("qt_spinbox_lineedit")))
        editor->setTextMargins(4, 0, 0, 0);

    m_envEdit = new QPlainTextEdit(m_advancedGroup);
    m_envEdit->setObjectName(QStringLiteral("WizardEnv"));
    m_envEdit->setPlaceholderText(tr("KEY=VALUE — по одной переменной на строку"));
    m_envEdit->setFixedHeight(72);

    advancedForm->addRow(tr("Рабочая папка:"),
                         makeRow(m_workingDirEdit, workDirectoriesButton, m_advancedGroup));
    advancedForm->addRow(tr("Аргументы запуска:"), m_argsEdit);
    advancedForm->addRow(tr("Проверка готовности (URL):"), m_healthUrlEdit);
    advancedForm->addRow(tr("Таймаут остановки:"), m_stopTimeoutSpin);
    advancedForm->addRow(tr("Переменные окружения:"), m_envEdit);

    m_hint = new QLabel(tr("host.json будет создан в папке программы. Порт нужен только веб-сервису: VHost проверит, что он свободен, и покажет «Работает», когда сервис начнёт отвечать. Порт программе не передаётся — укажите его в аргументах или настройках сервиса."), this);
    m_hint->setObjectName(QStringLiteral("HintText"));
    m_hint->setWordWrap(true);

    auto *form = new QFormLayout;
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    form->addRow(tr("Имя хоста:"), m_nameEdit);
    form->addRow(tr("Программа:"), makeRow(m_programEdit, programBrowse, this));
    form->addRow(tr("Порт:"), portRow);
    form->addRow(m_startCheck);
    form->addRow(m_autoStartCheck);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton *createButton = buttons->button(QDialogButtonBox::Ok);
    m_okButton = createButton;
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
    layout->addWidget(m_hint);
    layout->addWidget(m_advancedGroup);
    layout->addWidget(buttons);
}

HostWizardDialog::HostWizardDialog(const HostConfig &original, QWidget *parent)
    : HostWizardDialog(parent)
{
    m_editMode = true;
    m_original = original;
    setWindowTitle(tr("Редактирование хоста"));
    m_hint->setText(tr("host.json будет обновлён. Порт нужен только веб-сервису: VHost проверит, что он свободен, и покажет «Работает», когда сервис начнёт отвечать. Порт программе не передаётся — укажите его в аргументах или настройках сервиса."));
    m_okButton->setText(tr("Сохранить"));
    m_startCheck->hide();

    m_nameEdit->setText(original.name);
    m_programEdit->setText(original.command);
    m_programEdit->setToolTip(tr("Команда запуска из host.json (например, python или путь к .exe)"));
    const QString workingDir = original.workingDirectory.trimmed();
    m_workingDirEdit->setText(workingDir == QLatin1String(".") ? QString() : workingDir);
    m_argsEdit->setText(joinArguments(original.args));
    m_envEdit->setPlainText(environmentText(original.env));
    m_healthUrlEdit->setText(original.healthUrl);
    m_stopTimeoutSpin->setValue(original.stopTimeoutSeconds);
    m_autoStartCheck->setChecked(original.autoStart);
    m_portCheck->setChecked(original.port.has_value());
    if (original.port.has_value())
        m_portEdit->setText(QString::number(*original.port));
    else
        m_portEdit->setEnabled(false);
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
    if (m_editMode)
        return;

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

    // Advanced fields are always visible: a separate checkbox only added a
    // click without adding meaning. Empty fields simply mean default values.
    const QString workingDir = m_workingDirEdit->text().trimmed();
    if (!workingDir.isEmpty())
        config.workingDirectory = QDir::fromNativeSeparators(workingDir);
    if (!QDir(config.resolvedWorkingDirectory()).exists())
        return fail(tr("Рабочая папка не найдена: %1").arg(config.resolvedWorkingDirectory()));

    config.args += QProcess::splitCommand(m_argsEdit->text());

    QString healthUrl;
    QString healthError;
    if (!HostConfig::normalizeHealthUrl(m_healthUrlEdit->text(), &healthUrl, &healthError))
        return fail(healthError);
    config.healthUrl = healthUrl;
    config.stopTimeoutSeconds = m_stopTimeoutSpin->value();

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

    if (m_portCheck->isChecked()) {
        bool portOk = false;
        const int port = m_portEdit->text().trimmed().toInt(&portOk);
        if (!portOk || port < 1 || port > 65535)
            return fail(tr("Укажите корректный порт (1–65535)"));
        config.port = port;
    }

    config.autoStart = m_autoStartCheck->isChecked();
    m_config = config;
    return true;
}

bool HostWizardDialog::buildEditedConfig(QString *error)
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

    const QString command = m_programEdit->text().trimmed();
    if (command.isEmpty())
        return fail(tr("Укажите команду запуска"));

    HostConfig config = m_original;
    config.name = name;
    config.command = command;

    const QString workingDir = m_workingDirEdit->text().trimmed();
    config.workingDirectory = workingDir.isEmpty()
        ? QStringLiteral(".")
        : QDir::fromNativeSeparators(workingDir);
    if (!QFileInfo(config.resolvedWorkingDirectory()).isDir())
        return fail(tr("Рабочая папка не найдена: %1").arg(config.resolvedWorkingDirectory()));

    config.args = QProcess::splitCommand(m_argsEdit->text());

    QString healthUrl;
    QString healthError;
    if (!HostConfig::normalizeHealthUrl(m_healthUrlEdit->text(), &healthUrl, &healthError))
        return fail(healthError);
    config.healthUrl = healthUrl;
    config.stopTimeoutSeconds = m_stopTimeoutSpin->value();

    config.env.clear();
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

    if (m_portCheck->isChecked()) {
        bool portOk = false;
        const int port = m_portEdit->text().trimmed().toInt(&portOk);
        if (!portOk || port < 1 || port > 65535)
            return fail(tr("Укажите корректный порт (1–65535)"));
        config.port = port;
    } else {
        config.port.reset();
    }

    config.autoStart = m_autoStartCheck->isChecked();
    m_config = config;
    return true;
}

void HostWizardDialog::accept()
{
    QString error;
    const bool built = m_editMode ? buildEditedConfig(&error) : buildConfig(&error);
    if (!built) {
        QMessageBox::warning(this, tr("Проверьте данные"), error);
        return;
    }

    if (m_editMode) {
        if (!m_config.save(&error)) {
            QMessageBox::warning(this, tr("Не удалось сохранить host.json"), error);
            return;
        }
        m_openExisting = false;
        m_startAfterAdd = false;
        QDialog::accept();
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
