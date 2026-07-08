#include <iostream>
#include <windows.h>

#include "tui/TuiApp.h"
int main() {
    SetConsoleOutputCP(CP_UTF8);
    devops::tui::TuiApp app;

    return app.Run();
}