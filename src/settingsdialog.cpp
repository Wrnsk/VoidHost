#include "settingsdialog.h"

#include "core/settingsmanager.h"
#include "core/thememanager.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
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

    auto *form = new QFormLayout;
    form->addRow(tr("Тема оформления:"), m_themeCombo);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(16);
    layout->addLayout(form);
    layout->addStretch();
    layout->addWidget(buttons);
}

void SettingsDialog::accept()
{
    if (m_themeCombo->currentIndex() >= 0) {
        SettingsManager::instance().setValue(SettingsKeys::ThemeName,
                                             m_themeCombo->currentData().toString());
    }
    QDialog::accept();
}

