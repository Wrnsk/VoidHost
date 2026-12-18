#include "thememanager.h"

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPalette>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>
#include <QStyleHints>
#include <QWidget>

#include <algorithm>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <dwmapi.h>
#endif

namespace {

const QStringList &requiredColorKeys()
{
    static const QStringList keys = {
        QStringLiteral("window"),
        QStringLiteral("surface"),
        QStringLiteral("surfaceHover"),
        QStringLiteral("input"),
        QStringLiteral("border"),
        QStringLiteral("text"),
        QStringLiteral("textMuted"),
        QStringLiteral("textDisabled"),
        QStringLiteral("accent"),
        QStringLiteral("accentHover"),
        QStringLiteral("accentPressed"),
        QStringLiteral("accentText"),
        QStringLiteral("selection"),
        QStringLiteral("selectionText"),
        QStringLiteral("danger"),
        QStringLiteral("success"),
        QStringLiteral("warning"),
    };
    return keys;
}

const QStringList &requiredSizeKeys()
{
    static const QStringList keys = {
        QStringLiteral("radius"),
        QStringLiteral("radiusSmall"),
        QStringLiteral("padding"),
        QStringLiteral("paddingSmall"),
        QStringLiteral("fontPt"),
    };
    return keys;
}

} // namespace

QString ThemeManager::defaultThemeId()
{
    return QStringLiteral("crimson_void");
}

QString ThemeManager::userThemesDir()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
        .filePath(QStringLiteral("themes"));
}

ThemeManager &ThemeManager::instance()
{
    static ThemeManager manager;
    return manager;
}

bool ThemeManager::isValidThemeId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{1,64}$"));
    return re.match(id).hasMatch();
}

bool ThemeManager::readThemeFile(const QString &path, const QString &id, bool userTheme,
                                 Theme *out, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("cannot open file"));

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail(QStringLiteral("invalid JSON: %1").arg(parseError.errorString()));

    const QJsonObject root = document.object();

    const int schemaVersion = root.value(QStringLiteral("schemaVersion")).toInt(1);
    if (schemaVersion != 1)
        return fail(QStringLiteral("unsupported schemaVersion %1").arg(schemaVersion));

    Theme theme;
    theme.id = id;
    theme.name = root.value(QStringLiteral("name")).toString(id).trimmed();
    if (theme.name.isEmpty())
        theme.name = id;
    theme.variant = root.value(QStringLiteral("variant")).toString(QStringLiteral("dark"));
    if (theme.variant != QLatin1String("dark") && theme.variant != QLatin1String("light"))
        return fail(QStringLiteral("variant must be 'dark' or 'light'"));
    theme.order = root.value(QStringLiteral("order")).toInt(1000);
    theme.userTheme = userTheme;

    const QJsonObject colors = root.value(QStringLiteral("colors")).toObject();
    for (auto it = colors.constBegin(); it != colors.constEnd(); ++it) {
        const QColor color(it.value().toString());
        if (!color.isValid())
            return fail(QStringLiteral("invalid color for '%1'").arg(it.key()));
        theme.colors.insert(it.key(), color);
    }
    for (const QString &key : requiredColorKeys()) {
        if (!theme.colors.contains(key))
            return fail(QStringLiteral("missing color token '%1'").arg(key));
    }

    const QJsonObject sizes = root.value(QStringLiteral("sizes")).toObject();
    for (auto it = sizes.constBegin(); it != sizes.constEnd(); ++it) {
        if (!it.value().isDouble())
            return fail(QStringLiteral("size '%1' must be a number").arg(it.key()));
        const double value = it.value().toDouble();
        if (value < 0.0 || value > 10000.0)
            return fail(QStringLiteral("size '%1' is out of range").arg(it.key()));
        theme.sizes.insert(it.key(), qRound(value));
    }
    for (const QString &key : requiredSizeKeys()) {
        if (!theme.sizes.contains(key))
            return fail(QStringLiteral("missing size token '%1'").arg(key));
    }

    *out = theme;
    return true;
}

QList<ThemeManager::Theme> ThemeManager::discoverThemes()
{
    QList<Theme> themes;
    QHash<QString, int> indexById;

    const auto addFromDirectory = [&](const QString &directoryPath, bool userTheme) {
        const QDir directory(directoryPath);
        const QStringList files = directory.entryList(QStringList() << QStringLiteral("*.json"),
                                                      QDir::Files, QDir::Name);
        for (const QString &fileName : files) {
            const QString id = QFileInfo(fileName).completeBaseName();
            if (!isValidThemeId(id))
                continue;

            Theme theme;
            QString error;
            if (!readThemeFile(directory.filePath(fileName), id, userTheme, &theme, &error)) {
                qWarning().noquote() << "Theme skipped:" << directory.filePath(fileName)
                                     << "-" << error;
                continue;
            }

            const auto existing = indexById.constFind(id);
            if (existing == indexById.constEnd()) {
                indexById.insert(id, themes.size());
                themes.append(theme);
            } else if (userTheme) {
                themes[existing.value()] = theme;
            }
        }
    };

    addFromDirectory(QStringLiteral(":/themes"), false);
    addFromDirectory(userThemesDir(), true);

    std::sort(themes.begin(), themes.end(), [](const Theme &a, const Theme &b) {
        if (a.order != b.order)
            return a.order < b.order;
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });

    return themes;
}

QList<ThemeInfo> ThemeManager::availableThemes() const
{
    QList<ThemeInfo> result;
    const QList<Theme> themes = discoverThemes();
    result.reserve(themes.size());
    for (const Theme &theme : themes)
        result.append({theme.id, theme.name, theme.variant, theme.order, theme.userTheme});
    return result;
}

bool ThemeManager::loadTheme(const QString &id)
{
    QString requestedId = id;
    if (!isValidThemeId(requestedId)) {
        qWarning().noquote() << "Invalid theme id:" << id;
        requestedId = defaultThemeId();
    }

    const auto tryLoad = [](const QString &themeId, Theme *out) {
        const QString fileName = themeId + QStringLiteral(".json");
        const QString userPath = QDir(userThemesDir()).filePath(fileName);
        const QString builtInPath = QStringLiteral(":/themes/") + fileName;

        // A user theme overrides the built-in one, but only if it is valid.
        bool found = false;
        const auto tryFile = [&](const QString &path, bool userTheme) {
            if (!QFile::exists(path))
                return false;
            found = true;

            QString error;
            if (readThemeFile(path, themeId, userTheme, out, &error))
                return true;

            qWarning().noquote() << "Theme" << themeId << "failed to load from"
                                 << path << ":" << error;
            return false;
        };

        if (tryFile(userPath, true))
            return true;
        if (tryFile(builtInPath, false))
            return true;
        if (!found)
            qWarning().noquote() << "Theme not found:" << themeId;
        return false;
    };

    Theme theme;
    bool loaded = tryLoad(requestedId, &theme);
    if (!loaded && requestedId != defaultThemeId()) {
        qWarning().noquote() << "Falling back to theme:" << defaultThemeId();
        loaded = tryLoad(defaultThemeId(), &theme);
    }
    if (!loaded)
        return false;

    m_current = theme;
    if (qApp)
        qApp->installEventFilter(this);
    applyWindowFrame();
    applyFont();
    applyPalette();
    applyStyleSheet();
    emit themeChanged();
    return true;
}

QColor ThemeManager::color(const QString &key) const
{
    const auto it = m_current.colors.constFind(key);
    if (it == m_current.colors.constEnd()) {
        qWarning().noquote() << "Unknown theme color token:" << key;
        return QColor(Qt::magenta);
    }
    return it.value();
}

int ThemeManager::size(const QString &key) const
{
    const auto it = m_current.sizes.constFind(key);
    if (it == m_current.sizes.constEnd()) {
        qWarning().noquote() << "Unknown theme size token:" << key;
        return 0;
    }
    return it.value();
}

void ThemeManager::applyFont()
{
    QFont font = QApplication::font();
    font.setPointSize(m_current.sizes.value(QStringLiteral("fontPt"), 10));
    QApplication::setFont(font);
}

void ThemeManager::applyWindowFrame()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (QStyleHints *hints = QGuiApplication::styleHints()) {
        hints->setColorScheme(isDark() ? Qt::ColorScheme::Dark
                                      : Qt::ColorScheme::Light);
    }
#endif
#ifdef Q_OS_WIN
    const QWidgetList windows = QApplication::topLevelWidgets();
    for (QWidget *window : windows) {
        const bool isFrameWindow = window->windowType() == Qt::Window
            || window->windowType() == Qt::Dialog;
        if (window->isVisible() && window->isWindow() && isFrameWindow)
            applyNativeTitleBar(window);
    }
#endif
}

void ThemeManager::applyNativeTitleBar(QWidget *window)
{
#ifdef Q_OS_WIN
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;

    const BOOL dark = isDark() ? TRUE : FALSE;
    // Newer Windows 10 builds and Windows 11 use attribute 20; older ones 19.
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark))))
        DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#else
    Q_UNUSED(window);
#endif
}

bool ThemeManager::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Show) {
        QWidget *window = qobject_cast<QWidget *>(watched);
        const bool isFrameWindow = window && window->isWindow()
            && (window->windowType() == Qt::Window || window->windowType() == Qt::Dialog);
        if (isFrameWindow)
            applyNativeTitleBar(window);
    }
    return QObject::eventFilter(watched, event);
}

void ThemeManager::applyPalette()
{
    QPalette palette;
    palette.setColor(QPalette::Window, color(QStringLiteral("window")));
    palette.setColor(QPalette::WindowText, color(QStringLiteral("text")));
    palette.setColor(QPalette::Base, color(QStringLiteral("input")));
    palette.setColor(QPalette::AlternateBase, color(QStringLiteral("surface")));
    palette.setColor(QPalette::ToolTipBase, color(QStringLiteral("surface")));
    palette.setColor(QPalette::ToolTipText, color(QStringLiteral("text")));
    palette.setColor(QPalette::Text, color(QStringLiteral("text")));
    palette.setColor(QPalette::Button, color(QStringLiteral("surface")));
    palette.setColor(QPalette::ButtonText, color(QStringLiteral("text")));
    palette.setColor(QPalette::BrightText, color(QStringLiteral("text")));
    palette.setColor(QPalette::Link, color(QStringLiteral("accent")));
    palette.setColor(QPalette::LinkVisited, color(QStringLiteral("accentPressed")));
    palette.setColor(QPalette::Highlight, color(QStringLiteral("selection")));
    palette.setColor(QPalette::HighlightedText, color(QStringLiteral("selectionText")));
    palette.setColor(QPalette::PlaceholderText, color(QStringLiteral("textMuted")));

    palette.setColor(QPalette::Disabled, QPalette::WindowText, color(QStringLiteral("textDisabled")));
    palette.setColor(QPalette::Disabled, QPalette::Text, color(QStringLiteral("textDisabled")));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, color(QStringLiteral("textDisabled")));
    palette.setColor(QPalette::Disabled, QPalette::Base, color(QStringLiteral("surface")));
    palette.setColor(QPalette::Disabled, QPalette::Button, color(QStringLiteral("surface")));

    QApplication::setPalette(palette);
}

void ThemeManager::applyStyleSheet()
{
    QFile file(QStringLiteral(":/styles/app.qss"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning().noquote() << "Could not open style sheet resource";
        return;
    }

    const QString source = QString::fromUtf8(file.readAll());

    QHash<QString, QString> tokens;
    tokens.reserve(m_current.colors.size() + m_current.sizes.size());
    for (auto it = m_current.colors.constBegin(); it != m_current.colors.constEnd(); ++it)
        tokens.insert(it.key(), it.value().name(QColor::HexRgb));
    for (auto it = m_current.sizes.constBegin(); it != m_current.sizes.constEnd(); ++it)
        tokens.insert(it.key(), QString::number(it.value()));
    tokens.insert(QStringLiteral("checkIcon"),
                  color(QStringLiteral("accentText")).lightness() > 128
                      ? QStringLiteral(":/icons/check_light.svg")
                      : QStringLiteral(":/icons/check_dark.svg"));

    static const QRegularExpression placeholder(QStringLiteral("\\$\\{([A-Za-z0-9_]+)\\}"));
    QString result;
    result.reserve(source.size());
    qsizetype lastPosition = 0;
    auto matches = placeholder.globalMatch(source);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        result.append(source.mid(lastPosition, match.capturedStart() - lastPosition));
        const QString key = match.captured(1);
        const auto token = tokens.constFind(key);
        if (token != tokens.constEnd()) {
            result.append(token.value());
        } else {
            qWarning().noquote() << "Unknown token in style sheet:" << key;
            result.append(match.captured(0));
        }
        lastPosition = match.capturedEnd();
    }
    result.append(source.mid(lastPosition));

    qApp->setStyleSheet(result);
}
