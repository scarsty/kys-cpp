#include "Application.h"
#include "Engine.h"
#include "GameUtil.h"
#include "McpServer.h"
#include "WebStorage.h"
#ifndef _WIN32
#include <csignal>
#endif

#define SDL_MAIN_USE_CALLBACKS 1
#include "SDL3/SDL_main.h"

SDL_AppResult SDL_AppInit(void** state, int argc, char* argv[])
{
    bool mcp = false;
    std::string path;
    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if (arg == "--mcp-stdio") { mcp = true; }
        else if (arg == "--help" || arg == "-h")
        {
            std::puts("Usage: kys [game-directory] [--mcp-stdio]\nMCP mode uses stdin/stdout for JSON-RPC and stderr for game logs. Closing stdin exits.");
            return SDL_APP_SUCCESS;
        }
        else if (arg.empty() || arg.starts_with("--") || !path.empty())
        {
            std::fprintf(stderr, "Invalid argument: %s\n", arg.c_str());
            return SDL_APP_FAILURE;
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
            return SDL_APP_FAILURE;
        }
    }
#ifdef _WIN32
    if (!mcp) { system("chcp 65001"); }
#endif
    if (!path.empty())
    {
        if (path.back() != '/' && path.back() != '\\') { path += '/'; }
        GameUtil::PATH() = path;
    }
    LOG("Game path is {}\n", GameUtil::PATH());
    auto* app = new Application;
    *state = app;
    SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, "60");
    return app->start() ? SDL_APP_CONTINUE : SDL_APP_FAILURE;
}

SDL_AppResult SDL_AppIterate(void* state)
{
    if (static_cast<Application*>(state)->session.iterate()) return SDL_APP_CONTINUE;
#ifdef __EMSCRIPTEN__
    if (webStoragePending()) return SDL_APP_CONTINUE;
#endif
    return SDL_APP_SUCCESS;
}

SDL_AppResult SDL_AppEvent(void* state, SDL_Event* event)
{
    if (state) { static_cast<Application*>(state)->session.enqueue(*event); }
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* state, SDL_AppResult)
{
    delete static_cast<Application*>(state);
}
