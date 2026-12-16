# VoidHost

Локальный хостинг сервисов для экосистемы Void. VoidHost — отдельное приложение, которое запускает, останавливает и показывает состояние локальных сервисов (в первую очередь backend VoidCRM), чтобы не делать это вручную из консоли.

Проект — часть учебной работы над VoidCRM. Договорённости и план — в [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Состояние

Сейчас это каркас:

- есть главное окно-заглушка;
- работают темы оформления и выбор темы в настройках;
- настройки хранятся в INI;
- готовы внутренние классы `HostConfig` и `HostRegistry` (разбор `host.json` и реестр путей хостов), но интерфейс их пока не использует;
- запуска сервисов, логов и трея пока нет.

## Стек

- C++17, Qt 6 (Widgets)
- CMake 3.21+
- Qt Creator + kit `Desktop Qt 6.12.0 MinGW 64-bit`

## Сборка

### Qt Creator

1. Открыть `CMakeLists.txt`.
2. Выбрать kit `Desktop Qt 6.12.0 MinGW 64-bit`.
3. Configure → Build → Run.

### Командная строка

Из корня репозитория (пути к Qt подставить свои):

```powershell
$env:PATH = "D:\Qt\Qt\6.12.0\mingw_64\bin;D:\Qt\Qt\Tools\mingw1310_64\bin;$env:PATH"
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_PREFIX_PATH=D:/Qt/Qt/6.12.0/mingw_64 -DCMAKE_BUILD_TYPE=Debug
cmake --build build
.\build\VoidHost.exe
```

## Структура

- `src/main.cpp` — точка входа, применение темы, чтение настроек.
- `src/mainwindow.*` — главное окно.
- `src/settingsdialog.*` — диалог настроек (пока только выбор темы).
- `src/core/settingsmanager.*` — обёртка над `QSettings` (INI).
- `src/core/thememanager.*` — загрузка тем JSON, QSS и `QPalette`.
- `src/core/hostconfig.*` — чтение, проверка и запись `host.json`.
- `src/core/hostregistry.*` — реестр путей к папкам хостов (`hosts.json` в конфигурации приложения).
- `resources/themes/*.json` — встроенные темы: Crimson Void, Dark, Light, Pure Void.
- `resources/styles/app.qss` — шаблон стилей с токенами `${...}`.
- `docs/ARCHITECTURE.md` — архитектурные решения и этапы.

## Настройки и темы

- Настройки: `<AppConfigLocation>/settings.ini` (путь печатается в консоль при запуске из Qt Creator).
- Пользовательские темы: `<AppConfigLocation>/themes/<id>.json`. Файл с тем же `<id>`, что и встроенная, перекрывает её.
- Чтобы добавить тему, скопируйте любой JSON из `resources/themes/` в пользовательскую папку и поменяйте цвета/имя.
