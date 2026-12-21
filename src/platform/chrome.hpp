#pragma once
#include <SDL3/SDL.h>
#include <string>

namespace mp {
struct App;
enum class Theme { System, Light, Dark };
void setupChrome(App& app);
void updateWindowCorners(SDL_Window* window);
void updateTheme(App& app, Theme theme);
bool captionCommand(App& app, const std::string& command);
void releaseChrome(App& app);
} // namespace mp
