#ifndef HOSTWIZARD_H
#define HOSTWIZARD_H

#include "core/hostconfig.h"

#include <QDialog>

class QCheckBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

class HostWizardDialog : public QDialog
{
    Q_OBJECT

public:
    explicit HostWizardDialog(QWidget *parent = nullptr);
    explicit HostWizardDialog(const HostConfig &original, QWidget *parent = nullptr);

    HostConfig config() const { return m_config; }
    bool openExisting() const { return m_openExisting; }
    bool startAfterAdd() const { return m_startAfterAdd; }
    bool isEditMode() const { return m_editMode; }

    void accept() override;

private slots:
    void browseProgram();
    void browseWorkingDirectory();
    void onProgramChanged();

private:
    bool buildConfig(QString *error);
    bool buildEditedConfig(QString *error);

    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_programEdit = nullptr;
    QCheckBox *m_portCheck = nullptr;
    QLineEdit *m_portEdit = nullptr;
    QCheckBox *m_startCheck = nullptr;
    QCheckBox *m_autoStartCheck = nullptr;
    QGroupBox *m_advancedGroup = nullptr;
    QLineEdit *m_workingDirEdit = nullptr;
    QLineEdit *m_argsEdit = nullptr;
    QPlainTextEdit *m_envEdit = nullptr;
    QLineEdit *m_healthUrlEdit = nullptr;
    QSpinBox *m_stopTimeoutSpin = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_okButton = nullptr;

    HostConfig m_config;
    HostConfig m_original;
    bool m_openExisting = false;
    bool m_startAfterAdd = false;
    bool m_editMode = false;
    QString m_autoName;
};

#endif // HOSTWIZARD_H
