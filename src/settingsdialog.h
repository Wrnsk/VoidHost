#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <QDialog>

class QCheckBox;
class QComboBox;

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent = nullptr);

    void accept() override;

private:
    bool saveSettings();

    QComboBox *m_themeCombo = nullptr;
    QCheckBox *m_showLogsCheck = nullptr;
    QCheckBox *m_showTrayCheck = nullptr;
    QCheckBox *m_closeToTrayCheck = nullptr;
    QCheckBox *m_autoStartCheck = nullptr;
};

#endif // SETTINGSDIALOG_H
