#include "settingsdialog.h"

#include "core/settingsmanager.h"
#include "core/thememanager.h"

#include <QComboBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPushButton>
#include <QSystemTrayIcon>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Настройки"));
    setMinimumWidth(420);

    m_themeCombo = new QComboBox(this);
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

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel
                                             | QDialogButtonBox::Apply, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("ОК"));
    buttons->button(QDialogButtonBox::Apply)->setText(tr("Применить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked,
            this, &SettingsDialog::saveSettings);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(16);
    layout->addLayout(form);
    layout->addStretch();
    layout->addWidget(buttons);
}

void SettingsDialog::saveSettings()
{
    SettingsManager &settings = SettingsManager::instance();
    if (m_themeCombo->currentIndex() >= 0) {
        settings.setValue(SettingsKeys::ThemeName,
                          m_themeCombo->currentData().toString());
    }
    settings.setValue(SettingsKeys::ShowLogs, m_showLogsCheck->isChecked());
    if (m_showTrayCheck->isEnabled())
        settings.setValue(SettingsKeys::TrayShowIcon, m_showTrayCheck->isChecked());
    settings.setValue(SettingsKeys::TrayCloseToTray, m_closeToTrayCheck->isChecked());
}

void SettingsDialog::accept()
{
    saveSettings();
    QDialog::accept();
}
