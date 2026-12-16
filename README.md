# VoidHost

Локальный хостинг сервисов для экосистемы Void. VoidHost — отдельное приложение, которое запускает, останавливает и показывает состояние локальных сервисов (в первую очередь backend VoidCRM), чтобы не делать это вручную из консоли.

Проект — часть учебной работы над VoidCRM. Договорённости и план — в [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Состояние

Сейчас готово:

- темы оформления (4 встроенных) и выбор темы в настройках;
- настройки в INI;
- список хостов из реестра, добавление папки с `host.json` и удаление из списка (файлы на диске не трогаются);
- запуск / остановка / перезапуск процессов, статусы (остановлен, запускается, работает, останавливается, ошибка), проверка занятости порта и его готовности;
- логи выбранного хоста в реальном времени;
- на Windows дерево процессов завершается через Job Object — дочерние процессы не остаются висеть.

Пока нет: трея, простого мастера создания хоста, автозапуска, редактора `host.json` в интерфейсе, reverse proxy/HTTPS и редактора пользовательских тем.

## Стек

- C++17, Qt 6 (Widgets, Network)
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
- `src/core/hostprocess.*` — один запущенный сервис: `QProcess`, состояния, проверка порта, остановка дерева процессов, история логов.
- `src/core/hostmanager.*` — связка реестра и процессов; отдаёт интерфейсу список хостов и их события.
- `resources/themes/*.json` — встроенные темы: Crimson Void, Dark, Light, Pure Void.
- `resources/styles/app.qss` — шаблон стилей с токенами `${...}`.
- `docs/ARCHITECTURE.md` — архитектурные решения и этапы.

## Как добавить хост

1. Создайте папку сервиса и положите в неё `host.json` (пример ниже).
2. В VoidHost нажмите «Добавить хост…» и выберите эту папку.

Пример `host.json` (Windows):

```json
{
  "schemaVersion": 1,
  "name": "VoidCRM",
  "command": "VoidCRM.exe",
  "args": [],
  "workingDirectory": ".",
  "port": 8080,
  "autoStart": false,
  "env": {}
}
```

`command` обязателен; относительные `command` и `workingDirectory` считаются от папки с `host.json`. `args`, `workingDirectory`, `env`, `port` и `autoStart` необязательны. Если `port` указан, VHost проверит его занятость перед запуском и перейдёт в «Работает», когда порт начнёт принимать подключения. Без порта «Работает» означает «процесс жив». `autoStart` пока не используется.

## Настройки и темы

- Настройки: `<AppConfigLocation>/settings.ini` (путь печатается в консоль при запуске из Qt Creator).
- Пользовательские темы: `<AppConfigLocation>/themes/<id>.json`. Файл с тем же `<id>`, что и встроенная, перекрывает её.
- Чтобы добавить тему, скопируйте любой JSON из `resources/themes/` в пользовательскую папку и поменяйте цвета/имя.
