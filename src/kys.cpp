#include "Application.h"
#include "Engine.h"
#include "DragonMaps.h"
#include "GameUtil.h"
#include "McpServer.h"
#ifndef _WIN32
#include <csignal>
#endif

#include "SDL3/SDL_main.h"

int main(int argc, char* argv[])
{
    bool mcp = false;
    bool showcase = false;
    std::string path;
    int capture = 0;
    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if (arg == "--mcp-stdio") { mcp = true; }
        else if (arg == "--showcase" && !showcase) { showcase = true; }
        else if (arg == "--capture-map" && !mcp && !showcase) { capture = i; break; }
        else if (arg == "--help" || arg == "-h")
        {
            std::puts("Usage: kys [game-directory] [--mcp-stdio]\nMCP mode uses stdin/stdout for JSON-RPC and stderr for game logs. Closing stdin exits.");
            std::puts("       kys [game-directory] --showcase   Explore Dragon lighting and weather without changing saves\n"
                "       kys [game-directory] --capture-map OUT.png (world | scene ID | battle ID) X Y\n"
                "           [--actor ID] [--light cycle|golden|day|night] [--weather auto|clear|rain|storm|snow|mist|dust]\n"
                "           [--at-ms N] [--size 1280x720] [--no-details] [--no-reflections]");
            return 0;
        }
        else if (arg.empty() || arg.starts_with("--") || !path.empty())
        {
            std::fprintf(stderr, "Invalid argument: %s\n", arg.c_str());
            return 2;
        }
        else
        {
            path = std::move(arg);
        }
    }
    if (mcp)
    {
#ifndef _WIN32
        std::signal(SIGPIPE, SIG_IGN);
#endif
        if (!McpServer::instance().start())
        {
            std::fputs("Unable to initialize MCP stdio\n", stderr);
            return 1;
        }
    }
#ifdef _WIN32
    if (!mcp && !capture) { system("chcp 65001"); }
#endif
    if (!path.empty())
    {
        if (path.back() != '/' && path.back() != '\\') { path += '/'; }
        GameUtil::PATH() = path;
    }
    if (capture) { return DragonMaps::capture(argc - capture, argv + capture); }
    LOG("Game path is {}\n", GameUtil::PATH());
    Application app;
    return app.run(showcase);
}
