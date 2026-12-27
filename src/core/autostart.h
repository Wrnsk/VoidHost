#ifndef AUTOSTART_H
#define AUTOSTART_H

#include <QString>

// Per-user autostart of VoidHost itself: HKCU\...\Run primarily, falling back
// to a shortcut in the user's Startup folder if the registry is not writable.
class AutoStart
{
public:
    static bool isSupported();
    static bool isEnabled(const QString &valueName = QString());
    static bool setEnabled(bool enabled, QString *error = nullptr, const QString &valueName = QString());
    static bool setStartupFolderEntry(bool enabled, QString *error = nullptr,
                                      const QString &valueName = QString());
    static QString commandLine();

private:
    static QString resolvedValueName(const QString &valueName);
};

#endif // AUTOSTART_H
