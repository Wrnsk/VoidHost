#include "autostart.h"

#include <QCoreApplication>
#include <QDir>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

#ifdef Q_OS_WIN
namespace {
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

QString registryErrorText(LONG code)
{
    return QStringLiteral("Код ошибки Windows: %1").arg(code);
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
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    DWORD type = 0;
    DWORD bytes = 0;
    const LONG result = RegQueryValueExW(key, reinterpret_cast<LPCWSTR>(name.utf16()), nullptr,
                                         &type, nullptr, &bytes);
    RegCloseKey(key);
    return result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && bytes > 0;
#else
    Q_UNUSED(valueName);
    return false;
#endif
}

bool AutoStart::setEnabled(bool enabled, QString *error, const QString &valueName)
{
    if (error)
        error->clear();
#ifdef Q_OS_WIN
    const QString name = resolvedValueName(valueName);
    if (!enabled) {
        HKEY key = nullptr;
        LONG result = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key);
        if (result == ERROR_FILE_NOT_FOUND)
            return true;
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
    const QString command = commandLine();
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
#else
    Q_UNUSED(enabled);
    Q_UNUSED(valueName);
    if (error)
        *error = QStringLiteral("Автозапуск при входе в Windows доступен только в Windows");
    return false;
#endif
}
