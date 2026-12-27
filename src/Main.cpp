#include "Application.hpp"

int main(int argc, char** argv)
{
    Application app;

    // FractalEngine.exe [pasta-do-projeto]  abre o projeto direto, sem o Project Manager
    if (!app.Init(argc, argv))
        return -1;

    app.Run();
    app.Shutdown();

    return 0;
}
