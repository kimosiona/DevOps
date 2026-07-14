#include <iostream>

#ifdef _WIN32
#include <windows.h>
#endif

#include "tui/TuiApp.h"
int main() {
#ifdef _WIN32
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif
    devops::tui::TuiApp app;

    return app.Run();
}
