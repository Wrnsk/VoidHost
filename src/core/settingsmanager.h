#ifndef SETTINGSMANAGER_H
#define SETTINGSMANAGER_H

#include <QObject>
#include <QSettings>
#include <QString>
#include <QVariant>

class SettingsManager : public QObject
{
    Q_OBJECT

public:
    static SettingsManager &instance();

    QVariant value(const QString &key, const QVariant &defaultValue = {}) const;
    void setValue(const QString &key, const QVariant &value);

    QString stringValue(const QString &key, const QString &defaultValue = {}) const;
    int intValue(const QString &key, int defaultValue = 0) const;
    bool boolValue(const QString &key, bool defaultValue = false) const;

    QString filePath() const { return m_settings.fileName(); }
    void sync();

signals:
    void settingChanged(const QString &key, const QVariant &value);

private:
    SettingsManager();
    SettingsManager(const SettingsManager &) = delete;
    SettingsManager &operator=(const SettingsManager &) = delete;

    QSettings m_settings;
};

namespace SettingsKeys {
inline constexpr auto ThemeName = "appearance/theme";
inline constexpr auto ShowLogs = "ui/showLogs";
inline constexpr auto TrayShowIcon = "tray/showIcon";
inline constexpr auto TrayCloseToTray = "tray/closeToTray";
inline constexpr auto FirstRunExampleSeeded = "onboarding/demoExampleSeeded";
}

#endif // SETTINGSMANAGER_H
