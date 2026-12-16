#ifndef APPICON_H
#define APPICON_H

#include <QIcon>

class QColor;

// Draws the placeholder VoidHost mark in the current theme's accent colors.
// It is used for the window and the system tray until a real brand icon appears.
QIcon makeVoidHostIcon(const QColor &accent, const QColor &accentText);

#endif // APPICON_H

