#include "autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <objbase.h>
#  include <shobjidl.h>
#endif

#ifdef Q_OS_WIN
namespace {
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

QString registryErrorText(LONG code)
{
    return QStringLiteral("Код ошибки Windows: %1").arg(code);
}

QString startupShortcutPath(const QString &valueName)
{
    const QString programs = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    return QDir(programs).filePath(QStringLiteral("Startup/") + valueName + QStringLiteral(".lnk"));
}

bool registryEntryExists(const QString &name)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    DWORD type = 0;
    DWORD bytes = 0;
    const LONG result = RegQueryValueExW(key, reinterpret_cast<LPCWSTR>(name.utf16()), nullptr,
                                         &type, nullptr, &bytes);
    RegCloseKey(key);
    return result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && bytes > 0;
}

bool setRegistryEntry(bool enabled, const QString &name, QString *error)
{
    if (error)
        error->clear();
    if (!enabled) {
        if (!registryEntryExists(name))
            return true;
        HKEY key = nullptr;
        LONG result = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key);
        if (result != ERROR_SUCCESS) {
            if (error)
                *error = QStringLiteral("Не удалось открыть реестр автозапуска: %1").arg(registryErrorText(result));
            return false;
        }
        result = RegDeleteValueW(key, reinterpret_cast<LPCWSTR>(name.utf16()));
        RegCloseKey(key);
        if (result == ERROR_FILE_NOT_FOUND)
            return true;
        if (result != ERROR_SUCCESS) {
            if (error)
                *error = QStringLiteral("Не удалось удалить запись автозапуска: %1").arg(registryErrorText(result));
            return false;
        }
        return true;
    }

    HKEY key = nullptr;
    LONG result = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                                   KEY_SET_VALUE | KEY_QUERY_VALUE, nullptr, &key, nullptr);
    if (result != ERROR_SUCCESS) {
        if (error)
            *error = QStringLiteral("Не удалось открыть реестр автозапуска: %1").arg(registryErrorText(result));
        return false;
    }
    const QString command = AutoStart::commandLine();
    const DWORD bytes = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
    result = RegSetValueExW(key, reinterpret_cast<LPCWSTR>(name.utf16()), 0, REG_SZ,
                            reinterpret_cast<const BYTE *>(command.utf16()), bytes);
    RegCloseKey(key);
    if (result != ERROR_SUCCESS) {
        if (error)
            *error = QStringLiteral("Не удалось записать автозапуск: %1").arg(registryErrorText(result));
        return false;
    }
    return true;
}

QString hresultText(HRESULT hr)
{
    return QStringLiteral("HRESULT 0x%1").arg(static_cast<quint32>(hr), 8, 16, QLatin1Char('0'));
}

bool createStartupShortcut(const QString &name, QString *error)
{
    if (error)
        error->clear();
    const QString shortcut = startupShortcutPath(name);
    QDir().mkpath(QFileInfo(shortcut).absolutePath());

    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool shouldUninitialize = SUCCEEDED(init);

    IShellLinkW *shellLink = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IShellLinkW, reinterpret_cast<void **>(&shellLink));
    if (FAILED(hr)) {
        if (error)
            *error = QStringLiteral("Не удалось создать ярлык автозагрузки: %1").arg(hresultText(hr));
        if (shouldUninitialize)
            CoUninitialize();
        return false;
    }

    const QString exePath = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    shellLink->SetPath(reinterpret_cast<LPCWSTR>(exePath.utf16()));
    shellLink->SetWorkingDirectory(
        reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(QFileInfo(exePath).absolutePath()).utf16()));
    shellLink->SetDescription(L"VoidHost");

    IPersistFile *persist = nullptr;
    hr = shellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&persist));
    if (SUCCEEDED(hr)) {
        hr = persist->Save(reinterpret_cast<LPCOLESTR>(shortcut.utf16()), TRUE);
        persist->Release();
    }
    shellLink->Release();
    if (shouldUninitialize)
        CoUninitialize();
    if (FAILED(hr)) {
        if (error)
            *error = QStringLiteral("Не удалось сохранить ярлык автозагрузки: %1").arg(hresultText(hr));
        return false;
    }
    return true;
}

bool removeStartupShortcut(const QString &name, QString *error)
{
    if (error)
        error->clear();
    const QString shortcut = startupShortcutPath(name);
    if (!QFileInfo::exists(shortcut))
        return true;
    QFile file(shortcut);
    if (file.remove())
        return true;
    if (error)
        *error = QStringLiteral("Не удалось удалить ярлык автозагрузки %1: %2")
                     .arg(QDir::toNativeSeparators(shortcut), file.errorString());
    return false;
}
} // namespace
#endif

QString AutoStart::resolvedValueName(const QString &valueName)
{
    if (!valueName.isEmpty())
        return valueName;
    const QString appName = QCoreApplication::applicationName().trimmed();
    return appName.isEmpty() ? QStringLiteral("VoidHost") : appName;
}

QString AutoStart::commandLine()
{
    const QString path = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    return QLatin1Char('"') + path + QLatin1Char('"');
}

bool AutoStart::isSupported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool AutoStart::isEnabled(const QString &valueName)
{
#ifdef Q_OS_WIN
    const QString name = resolvedValueName(valueName);
    return registryEntryExists(name) || QFileInfo::exists(startupShortcutPath(name));
#else
    Q_UNUSED(valueName);
    return false;
#endif
}

bool AutoStart::setStartupFolderEntry(bool enabled, QString *error, const QString &valueName)
{
    if (error)
        error->clear();
#ifndef Q_OS_WIN
    Q_UNUSED(enabled);
    Q_UNUSED(valueName);
    if (error)
        *error = QStringLiteral("Автозапуск при входе в Windows доступен только в Windows");
    return false;
#else
    const QString name = resolvedValueName(valueName);
    return enabled ? createStartupShortcut(name, error) : removeStartupShortcut(name, error);
#endif
}

bool AutoStart::setEnabled(bool enabled, QString *error, const QString &valueName)
{
    if (error)
        error->clear();
#ifdef Q_OS_WIN
    const QString name = resolvedValueName(valueName);
    if (enabled) {
        QString registryError;
        if (setRegistryEntry(true, name, &registryError)) {
            removeStartupShortcut(name, nullptr);
            return true;
        }
        QString shortcutError;
        if (createStartupShortcut(name, &shortcutError))
            return true;
        if (error)
            *error = QStringLiteral("Не удалось включить автозапуск.\nРеестр: %1\nПапка автозагрузки: %2")
                         .arg(registryError, shortcutError);
        return false;
    }

    QString registryError;
    const bool registryOk = setRegistryEntry(false, name, &registryError);
    QString shortcutError;
    const bool shortcutOk = removeStartupShortcut(name, &shortcutError);
    if (registryOk && shortcutOk)
        return true;
    if (error) {
        QStringList problems;
        if (!registryOk)
            problems.append(registryError);
        if (!shortcutOk)
            problems.append(shortcutError);
        *error = problems.join(QLatin1Char('\n'));
    }
    return false;
#else
    Q_UNUSED(enabled);
    Q_UNUSED(valueName);
    if (error)
        *error = QStringLiteral("Автозапуск при входе в Windows доступен только в Windows");
    return false;
#endif
}
