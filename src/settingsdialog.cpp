#include "settingsdialog.h"

#include "core/autostart.h"
#include "core/settingsmanager.h"
#include "core/thememanager.h"

#include <QComboBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSystemTrayIcon>
#include <QVBoxLayout>

namespace {

// The native combo popup aligns the highlighted row with the field. When the
// last theme is selected it therefore opens upwards. Putting the current row
// first keeps the popup under the field and opens it downwards.
class ThemeComboBox : public QComboBox
{
public:
    explicit ThemeComboBox(QWidget *parent = nullptr)
        : QComboBox(parent)
    {
    }

    void showPopup() override
    {
        const int current = currentIndex();
        if (current > 0) {
            const QSignalBlocker blocker(this);
            const QString text = itemText(current);
            const QVariant data = itemData(current);
            removeItem(current);
            insertItem(0, text, data);
            setCurrentIndex(0);
        }
        QComboBox::showPopup();
    }
};

} // namespace

SettingsDialog::SettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Настройки"));
    setMinimumWidth(420);

    m_themeCombo = new ThemeComboBox(this);
    const QList<ThemeInfo> themes = ThemeManager::instance().availableThemes();
    for (const ThemeInfo &theme : themes)
        m_themeCombo->addItem(theme.name, theme.id);

    const QString savedTheme = SettingsManager::instance().stringValue(
        SettingsKeys::ThemeName, ThemeManager::defaultThemeId());
    int index = m_themeCombo->findData(savedTheme);
    if (index < 0)
        index = m_themeCombo->findData(ThemeManager::instance().currentThemeId());
    if (index >= 0)
        m_themeCombo->setCurrentIndex(index);

    SettingsManager &settings = SettingsManager::instance();

    auto *form = new QFormLayout;
    form->addRow(tr("Тема оформления:"), m_themeCombo);

    m_showLogsCheck = new QCheckBox(tr("Показывать панель логов"), this);
    m_showLogsCheck->setChecked(settings.boolValue(SettingsKeys::ShowLogs, false));
    form->addRow(m_showLogsCheck);

    const bool trayAvailable = QSystemTrayIcon::isSystemTrayAvailable();

    m_showTrayCheck = new QCheckBox(tr("Показывать значок в трее"), this);
    m_showTrayCheck->setChecked(trayAvailable
                                && settings.boolValue(SettingsKeys::TrayShowIcon, true));
    m_showTrayCheck->setEnabled(trayAvailable);
    if (!trayAvailable)
        m_showTrayCheck->setToolTip(tr("Системный трей недоступен в этой сессии"));

    m_closeToTrayCheck = new QCheckBox(tr("При закрытии окна сворачивать в трей"), this);
    m_closeToTrayCheck->setChecked(settings.boolValue(SettingsKeys::TrayCloseToTray, true));
    m_closeToTrayCheck->setEnabled(trayAvailable && m_showTrayCheck->isChecked());
    connect(m_showTrayCheck, &QCheckBox::toggled, m_closeToTrayCheck, &QWidget::setEnabled);

    form->addRow(m_showTrayCheck);
    form->addRow(m_closeToTrayCheck);

    m_autoStartCheck = new QCheckBox(tr("Запускать VoidHost при входе в Windows"), this);
    m_autoStartCheck->setObjectName(QStringLiteral("AutoStartCheckbox"));
    m_autoStartCheck->setChecked(AutoStart::isEnabled());
    m_autoStartCheck->setEnabled(AutoStart::isSupported());
    m_autoStartCheck->setToolTip(tr("Добавить VoidHost в автозагрузку текущего пользователя Windows. Если запись в реестр недоступна, используется ярлык в папке автозагрузки. При входе в систему приложение откроется и запустит сервисы с галочкой «Запускать при старте VoidHost»."));
    if (!AutoStart::isSupported())
        m_autoStartCheck->setToolTip(tr("Автозапуск при входе в Windows доступен только в Windows"));
    form->addRow(m_autoStartCheck);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel
                                             | QDialogButtonBox::Apply, this);
    QPushButton *okButton = buttons->button(QDialogButtonBox::Ok);
    QPushButton *applyButton = buttons->button(QDialogButtonBox::Apply);
    QPushButton *cancelButton = buttons->button(QDialogButtonBox::Cancel);
    okButton->setText(tr("ОК"));
    applyButton->setText(tr("Применить"));
    cancelButton->setText(tr("Отмена"));
    okButton->setObjectName(QStringLiteral("PrimaryButton"));
    okButton->setDefault(true);
    okButton->setAutoDefault(true);
    applyButton->setAutoDefault(false);
    applyButton->setDefault(false);
    cancelButton->setAutoDefault(false);
    cancelButton->setDefault(false);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
    connect(applyButton, &QPushButton::clicked, this, [this]() { saveSettings(); });

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(16);
    layout->addLayout(form);
    layout->addStretch();
    layout->addWidget(buttons);
}

bool SettingsDialog::saveSettings()
{
    SettingsManager &settings = SettingsManager::instance();

    if (m_autoStartCheck->isEnabled() && m_autoStartCheck->isChecked() != AutoStart::isEnabled()) {
        QString error;
        if (!AutoStart::setEnabled(m_autoStartCheck->isChecked(), &error)) {
            QMessageBox::warning(this, tr("Не удалось изменить автозапуск"), error);
            m_autoStartCheck->setChecked(AutoStart::isEnabled());
            return false;
        }
    }

    if (m_themeCombo->currentIndex() >= 0) {
        settings.setValue(SettingsKeys::ThemeName,
                          m_themeCombo->currentData().toString());
    }
    settings.setValue(SettingsKeys::ShowLogs, m_showLogsCheck->isChecked());
    if (m_showTrayCheck->isEnabled())
        settings.setValue(SettingsKeys::TrayShowIcon, m_showTrayCheck->isChecked());
    settings.setValue(SettingsKeys::TrayCloseToTray, m_closeToTrayCheck->isChecked());
    return true;
}

void SettingsDialog::accept()
{
    if (!saveSettings())
        return;
    QDialog::accept();
}
