#ifndef HOSTWIZARD_H
#define HOSTWIZARD_H

#include "core/hostconfig.h"

#include <QDialog>

class QCheckBox;
class QGroupBox;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

class HostWizardDialog : public QDialog
{
    Q_OBJECT

public:
    explicit HostWizardDialog(QWidget *parent = nullptr);

    HostConfig config() const { return m_config; }
    bool openExisting() const { return m_openExisting; }
    bool startAfterAdd() const { return m_startAfterAdd; }

    void accept() override;

private slots:
    void browseProgram();
    void browseWorkingDirectory();
    void onProgramChanged();

private:
    bool buildConfig(QString *error);

    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_programEdit = nullptr;
    QCheckBox *m_portCheck = nullptr;
    QSpinBox *m_portSpin = nullptr;
    QCheckBox *m_startCheck = nullptr;
    QGroupBox *m_advancedGroup = nullptr;
    QLineEdit *m_workingDirEdit = nullptr;
    QLineEdit *m_argsEdit = nullptr;
    QPlainTextEdit *m_envEdit = nullptr;

    HostConfig m_config;
    bool m_openExisting = false;
    bool m_startAfterAdd = false;
    QString m_autoName;
};

#endif // HOSTWIZARD_H

