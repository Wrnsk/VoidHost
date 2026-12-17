#ifndef FIRSTRUN_H
#define FIRSTRUN_H

#include <QString>

namespace FirstRun {

// On the first run of a fresh installation, unpacks the bundled demo example
// to the app data folder and adds it to an empty host list. Returns the demo
// folder if it was added, otherwise an empty string.
QString installDemoExample();

} // namespace FirstRun

#endif // FIRSTRUN_H
