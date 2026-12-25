#ifndef AUTOSTART_H
#define AUTOSTART_H

#include <QString>

// Per-user autostart of VoidHost itself (HKCU\...\Run on Windows).
class AutoStart
{
public:
    static bool isSupported();
    static bool isEnabled(const QString &valueName = QString());
    static bool setEnabled(bool enabled, QString *error = nullptr, const QString &valueName = QString());
    static QString commandLine();

private:
    static QString resolvedValueName(const QString &valueName);
};

#endif // AUTOSTART_H
