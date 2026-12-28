// The test host's window mode: SDL3, its 2D renderer, a real keyboard, mouse and pads (a Steam Deck's included).
#include <SDL3/SDL.h>

#include <chrono>
#include <cstdio>
#include <vector>

#include "host.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"

int run_window(const std::string& font_path, const std::string& ini_path) {
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    std::printf("SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window* window = SDL_CreateWindow("ports_menu test host", 1280, 800, SDL_WINDOW_RESIZABLE);
  SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
  if (!renderer) {
    std::printf("window: %s\n", SDL_GetError());
    return 1;
  }
  SDL_SetRenderVSync(renderer, 1);
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  ImGui::StyleColorsDark();
  static const float sizes[] = {15.0f, 16.0f, 18.0f, 22.0f, 23.0f, 27.0f, 30.0f, 33.0f, 40.0f, 45.0f, 50.0f, 62.0f, 76.0f};
  std::vector<ImFont*> fonts;
  for (float sz : sizes) {
    ImFont* f = font_path.empty() ? nullptr : io.Fonts->AddFontFromFileTTF(font_path.c_str(), sz);
    if (!f) {
      ImFontConfig fc;
      fc.SizePixels = sz;
      f = io.Fonts->AddFontDefault(&fc);
    }
    fonts.push_back(f);
  }
  ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
  ImGui_ImplSDLRenderer3_Init(renderer);

  testhost::Host host(ini_path);
  host.use_extras = true;
  host.build_menu();   // no icons in the window mode: the list shows that it works without them
  host.use_icons = false;

  std::vector<SDL_Gamepad*> pads;
  auto last = std::chrono::steady_clock::now();
  while (!host.quit) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      ImGui_ImplSDL3_ProcessEvent(&e);
      if (e.type == SDL_EVENT_QUIT) host.quit = true;
      if (e.type == SDL_EVENT_GAMEPAD_ADDED)
        if (SDL_Gamepad* g = SDL_OpenGamepad(e.gdevice.which)) pads.push_back(g);
    }
    pmenu::RawInput in;
    for (size_t i = 0; i < pads.size() && i < 4; ++i) {
      SDL_Gamepad* g = pads[i];
      pmenu::Pad& p = in.pads[i];
      p.connected = SDL_GamepadConnected(g);
      auto b = [&](SDL_GamepadButton x) { return SDL_GetGamepadButton(g, x); };
      p.up = b(SDL_GAMEPAD_BUTTON_DPAD_UP);
      p.down = b(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
      p.left = b(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
      p.right = b(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
      p.a = b(SDL_GAMEPAD_BUTTON_SOUTH);
      p.b = b(SDL_GAMEPAD_BUTTON_EAST);
      p.x = b(SDL_GAMEPAD_BUTTON_WEST);
      p.y = b(SDL_GAMEPAD_BUTTON_NORTH);
      p.lb = b(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
      p.rb = b(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
      p.start = b(SDL_GAMEPAD_BUTTON_START);
      p.back = b(SDL_GAMEPAD_BUTTON_BACK);
      p.l3 = b(SDL_GAMEPAD_BUTTON_LEFT_STICK);
      p.r3 = b(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
      p.stick_x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
      p.stick_y = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
    }
    in.key_down = [](ImGuiKey k) { return ImGui::IsKeyDown(k); };
    in.mouse_down = io.MouseDown[0] || io.MouseDown[1];

    const auto now = std::chrono::steady_clock::now();
    const float dt = std::chrono::duration<float>(now - last).count();
    last = now;
    int w = 0, h = 0;
    SDL_GetWindowSize(window, &w, &h);
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    host.frame(in, dt, ImVec2((float)w, (float)h), fonts.data(), (int)fonts.size());
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    SDL_RenderPresent(renderer);
  }
  ImGui_ImplSDLRenderer3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  for (SDL_Gamepad* g : pads) SDL_CloseGamepad(g);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
