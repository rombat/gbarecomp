// Remapping from the in-game menu (menu_bindings.inc), with a virtual controller:
// what a press binds, what it takes from another row, and what the next start reads back.
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "host_window.h"
#include "ini_file.h"
#include "recomp_runtime_ui.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#if !SDL_VERSION_ATLEAST(2,24,0)
int main() { return 77; }
#else

namespace {

int failures = 0;

void check(bool yes, const char* what) {
    if (yes) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
}

std::string read(const std::string& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), {}};
}

void ini_file_keeps_the_rest(const std::string& dir) {
    const std::string path = dir + "/edit.ini";
    std::filesystem::remove(path);
    gbarecomp::save_ini_value(path, "Menu", "sound", "0");
    check(read(path) == "[Menu]\nsound = 0\n", "a missing file is created");
    { std::ofstream(path) << "; note\n[A]\nx = 1\n\n[Menu]\nSound = 1\n# keep\n\n[B]\nsound = 9\n"; }
    gbarecomp::save_ini_value(path, "Menu", "sound", "0");
    gbarecomp::save_ini_value(path, "A", "y", "2");
    check(read(path) == "; note\n[A]\nx = 1\ny = 2\n\n[Menu]\nsound = 0\n# keep\n\n[B]\nsound = 9\n",
          "only the asked value changes, in its own section");
}

// Clicks and keys of the game must not reach the menu once it opens.
void menu_ignores_earlier_input(RecompRuntimeUi* ui, const int& actions) {
    gbarecomp::HostWindow window;
    check(window.open(3), "window opens for the mouse");
    window.set_runtime_ui(ui);
    window.set_integer_scale(true);  // otherwise SDL gives the mouse in GBA pixels
    const std::vector<unsigned char> picture(240 * 160 * 3, 0);
    const auto frame = [&] { window.pump(); window.present(picture.data()); };
    Uint32 id = 1;
    while (id < 100 && !SDL_GetWindowFromID(id)) ++id;
    const auto click = [&](int x, int y) {
        SDL_Event move{};
        move.type = SDL_MOUSEMOTION;
        move.motion.windowID = id;
        move.motion.x = x;
        move.motion.y = y;
        SDL_PushEvent(&move);
        for (const Uint32 type : {SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP}) {
            SDL_Event press{};
            press.type = type;
            press.button.windowID = id;
            press.button.button = SDL_BUTTON_LEFT;
            press.button.x = x;
            press.button.y = y;
            SDL_PushEvent(&press);
        }
    };
    constexpr int kRowX = 450, kRowY = 150;
    recomp_runtime_ui_open(ui);
    for (int i = 0; i < 3; ++i) frame();
    click(kRowX, kRowY);
    for (int i = 0; i < 6; ++i) frame();
    check(actions == 1, "a click in the open menu works");
    recomp_runtime_ui_close(ui);
    frame();
    click(kRowX, kRowY);
    frame();
    click(kRowX, kRowY);
    window.pump();
    recomp_runtime_ui_open(ui);
    for (int i = 0; i < 10; ++i) frame();
    check(actions == 1, "a click in the game does nothing in the menu opened after it");

    const auto escape = [&](bool repeat) {
        SDL_Event event{};
        event.type = SDL_KEYDOWN;
        event.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
        event.key.keysym.sym = SDLK_ESCAPE;
        event.key.repeat = repeat;
        SDL_PushEvent(&event);
        return window.pump();
    };
    recomp_runtime_ui_close(ui);
    recomp_runtime_ui_open(ui);
    escape(false);
    check(!recomp_runtime_ui_is_open(ui), "Escape closes the menu");
    check(!escape(true).quit && !recomp_runtime_ui_is_open(ui), "holding it doesn't open it again");
    window.set_runtime_ui(nullptr);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : "menu-bindings-fixture";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    ini_file_keeps_the_rest(dir);

    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0xfeed/0xbeef,0xfeed/0xbef0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetMainReady();
    check(SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_VIDEO) == 0, "SDL starts");
    const auto attach = [](Uint16 product, const char* name) {
        SDL_VirtualJoystickDesc desc{};
        desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        desc.naxes = SDL_CONTROLLER_AXIS_MAX;
        desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
        desc.vendor_id = 0xfeed;
        desc.product_id = product;
        desc.name = name;
        desc.button_mask = (1u << SDL_CONTROLLER_BUTTON_MAX) - 1u;
        desc.axis_mask = (1u << SDL_CONTROLLER_AXIS_MAX) - 1u;
        SDL_Joystick* pad = SDL_JoystickOpen(SDL_JoystickAttachVirtualEx(&desc));
        for (const int trigger : {SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT})
            SDL_JoystickSetVirtualAxis(pad, trigger, -32768);
        return pad;
    };
    SDL_Joystick* first = attach(0xbeef, "First pad");
    SDL_Joystick* second = attach(0xbef0, "Second pad");
    check(first && second, "two virtual controllers");
    if (!first || !second) return 1;

    RecompRuntimeUiItem row{};
    row.key = row.label = row.section = "row";
    row.type = RECOMP_RUNTIME_UI_ACTION;
    RecompRuntimeUiConfig config{};
    config.items = &row;
    config.item_count = 1;
    int actions = 0;
    config.callbacks.context = &actions;
    config.callbacks.run_action = [](void* count, const RecompRuntimeUiItem*) { return ++*static_cast<int*>(count); };
    RecompRuntimeUi* ui = recomp_runtime_ui_create(&config);
    menu_ignores_earlier_input(ui, actions);

    {
        gbarecomp::HostWindow window;
        check(window.open(1), "window opens");
        window.set_runtime_ui(ui);
        window.load_input_config(dir.c_str());
        window.set_game_buttons_first(true);
        const auto pump = [&] { SDL_JoystickUpdate(); SDL_PumpEvents(); return window.pump(); };
        const auto text = [&](const char* key) { std::string value; window.menu_text(key, &value); return value; };
        const auto button = [&](SDL_Joystick* pad, int code) {
            SDL_JoystickSetVirtualButton(pad, code, 1);
            const auto held = pump();
            SDL_JoystickSetVirtualButton(pad, code, 0);
            pump();
            return held;
        };
        const auto axis = [&](int code, int value) { SDL_JoystickSetVirtualAxis(first, code, value); pump(); };
        const auto key = [&](SDL_Scancode code, int mods = 0, bool repeat = false) {
            SDL_Event event{};
            event.type = SDL_KEYDOWN;
            event.key.keysym.scancode = code;
            event.key.keysym.sym = SDL_GetKeyFromScancode(code);
            event.key.keysym.mod = static_cast<Uint16>(mods);
            event.key.repeat = repeat;
            SDL_PushEvent(&event);
            return pump();
        };
        const auto bind = [&](const char* item, SDL_Scancode code, int mods = 0) {
            window.menu_action(item);
            key(code, mods);
        };
        pump();
        recomp_runtime_ui_open(ui);

        check(text("input.keyboard.a") == "X" && text("input.keyboard.b") == "Z", "default keys");
        window.menu_action("input.keyboard.a");
        check(text("input.keyboard.a") == "Press a key...", "the row asks for a key");
        key(SDL_SCANCODE_Q);
        check(text("input.keyboard.a") == "Q", "a free key is bound");
        bind("input.keyboard.a", SDL_SCANCODE_Z);
        check(text("input.keyboard.a") == "Z" && text("input.keyboard.b") == "Q", "a used key is swapped");
        bind("input.keyboard.l", SDL_SCANCODE_TAB);
        check(text("input.keyboard.l") == "Tab" && text("input.shortcut.Turbo") == "C",
              "a game key can be swapped with a shortcut");

        bind("input.keyboard.select", SDL_SCANCODE_C);
        check(text("input.keyboard.select") == "Right Shift" && text("input.shortcut.Turbo") == "C",
              "a shortcut can't be left with a modifier alone");

        bind("input.keyboard.r", SDL_SCANCODE_ESCAPE);
        check(text("input.keyboard.r") == "V" && recomp_runtime_ui_is_open(ui), "Escape cancels and keeps the menu");
        bind("input.keyboard.r", SDL_SCANCODE_F5);
        check(text("input.keyboard.r") == "Press a key...", "a save state key is refused, the wait goes on");
        key(SDL_SCANCODE_ESCAPE);

        window.menu_action("input.shortcut.Pause");
        key(SDL_SCANCODE_LCTRL, KMOD_LCTRL);
        key(SDL_SCANCODE_O, KMOD_LCTRL);
        check(text("input.shortcut.Pause") == "Ctrl+O", "a shortcut keeps its modifier");
        bind("input.shortcut.Pause", SDL_SCANCODE_Z);
        check(text("input.shortcut.Pause") == "Ctrl+O" && text("input.keyboard.a") == "Z",
              "a shortcut can't leave a game button without a key");
        bind("input.shortcut.VolumeUp", SDL_SCANCODE_O, KMOD_LCTRL);
        check(text("input.shortcut.VolumeUp").empty() && text("input.shortcut.Pause") == "Ctrl+O",
              "an unbound shortcut takes nothing");
        bind("input.keyboard.start", SDL_SCANCODE_2);
        window.menu_action("input.keyboard.up");
        recomp_runtime_ui_close(ui);
        pump();
        check(text("input.keyboard.up") == "Up", "closing the menu ends the wait");
        recomp_runtime_ui_open(ui);

        check(text("input.controller_choice") == "First pad", "the first controller is used");
        window.menu_action("input.controller.a");
        button(first, SDL_CONTROLLER_BUTTON_LEFTSTICK);
        check(text("input.controller.a") == "Press a button..." && recomp_runtime_ui_is_open(ui),
              "a stick click stays the menu's");
        button(first, SDL_CONTROLLER_BUTTON_X);
        check(text("input.controller.a") == "X", "a free button is bound");
        window.menu_action("input.controller.a");
        button(first, SDL_CONTROLLER_BUTTON_B);
        check(text("input.controller.a") == "B" && text("input.controller.b") == "X", "a used button is swapped");
        window.menu_action("input.controller.up");
        button(first, SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        check(text("input.controller.up") == "D-pad down" && text("input.controller.down") == "D-pad up",
              "two directions are swapped");
        window.menu_action("input.controller.r");
        axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 30000);
        axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, -32768);
        check(text("input.controller.r") == "Right trigger" &&
                  text("input.controller_shortcut.fast_forward") == "RB",
              "a trigger is swapped with fast-forward");
        window.menu_action("input.controller_shortcut.fast_forward");
        axis(SDL_CONTROLLER_AXIS_LEFTX, 30000);
        axis(SDL_CONTROLLER_AXIS_LEFTX, 0);
        check(text("input.controller_shortcut.fast_forward") == "RB", "the stick that moves can't fast-forward");
        const char* const menu = "input.controller_shortcut.menu";
        check(text(menu) == "Click a stick", "a stick click opens the menu by default");
        window.menu_action(menu);
        for (const int used : {SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK})
            button(first, used);
        check(text(menu) == "Press a button...", "what the menu already uses can't open it");
        button(first, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        check(text(menu) == "Click a stick" && text("input.controller_shortcut.fast_forward") == "RB",
              "the menu takes nothing from the rest");
        window.menu_action(menu);
        button(first, SDL_CONTROLLER_BUTTON_Y);
        check(text(menu) == "Y" && recomp_runtime_ui_is_open(ui), "another button opens the menu");
        button(first, SDL_CONTROLLER_BUTTON_LEFTSTICK);
        check(recomp_runtime_ui_is_open(ui), "a stick click does nothing anymore");
        button(first, SDL_CONTROLLER_BUTTON_Y);
        check(!recomp_runtime_ui_is_open(ui), "the new button closes the menu");
        button(first, SDL_CONTROLLER_BUTTON_LEFTSTICK);
        check(!recomp_runtime_ui_is_open(ui), "a stick click doesn't open it");
        button(first, SDL_CONTROLLER_BUTTON_Y);
        check(recomp_runtime_ui_is_open(ui), "the new button does");
        window.menu_action(menu);
        axis(SDL_CONTROLLER_AXIS_RIGHTX, 30000);
        axis(SDL_CONTROLLER_AXIS_RIGHTX, 0);
        check(text(menu) == "Press a button...", "a stick direction can't open the menu");
        // Just past the threshold, then just under it, within one frame.
        for (const int shaky : {1000, -1500}) {
            SDL_JoystickSetVirtualAxis(first, SDL_CONTROLLER_AXIS_TRIGGERLEFT, shaky);
            SDL_JoystickUpdate();
        }
        pump();
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000);
        pump();
        check(text(menu) == "Left trigger" && recomp_runtime_ui_is_open(ui), "a trigger can, and stays quiet when set");
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000);
        check(!recomp_runtime_ui_is_open(ui), "the trigger closes the menu");
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, -5000);
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000);
        check(!recomp_runtime_ui_is_open(ui), "once per press, even if it shakes");
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000);
        check(recomp_runtime_ui_is_open(ui), "and opens it");
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
        window.menu_action("input.controller.a");
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000);
        check(text("input.controller.a") == "B" && recomp_runtime_ui_is_open(ui), "the game can't take it");
        axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, -32768);
        window.menu_action(menu);
        button(first, SDL_CONTROLLER_BUTTON_Y);
        window.menu_action("input.controller.a");
        button(first, SDL_CONTROLLER_BUTTON_Y);
        check(text("input.controller.a") == "B" && text(menu) == "Y", "the game can't take the menu's button");
        window.menu_action("input.keyboard.up");
        button(first, SDL_CONTROLLER_BUTTON_B);
        check(text("input.keyboard.up") == "Up" && recomp_runtime_ui_is_open(ui), "B cancels a key");

        window.menu_action("input.controller_choice");
        button(second, SDL_CONTROLLER_BUTTON_A);
        check(text("input.controller_choice") == "Second pad", "the controller that answers is used");
        check(text("input.controller.a") == "A", "each controller has its own buttons");
        check(text("input.controller.r") == "RB" && text("input.controller_shortcut.fast_forward") == "None",
              "fast-forward gives way to a button of this controller");
        recomp_runtime_ui_close(ui);
        pump();
        SDL_JoystickSetVirtualButton(second, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 1);
        const auto shoulder = pump();
        check((shoulder.keyinput & 0x100u) == 0 && !shoulder.fast_forward, "and only presses R");
        SDL_JoystickSetVirtualButton(second, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 0);
        pump();
        check(key(SDL_SCANCODE_RETURN, KMOD_LALT).toggle_fullscreen, "Alt+Return works with the menu closed");
        recomp_runtime_ui_open(ui);
        pump();
        SDL_JoystickSetVirtualButton(second, SDL_CONTROLLER_BUTTON_B, 1);
        check((pump().keyinput & 2u) != 0 && !recomp_runtime_ui_is_open(ui) && (pump().keyinput & 2u) != 0,
              "the button that closes the menu stays out of the game");
        SDL_JoystickSetVirtualButton(second, SDL_CONTROLLER_BUTTON_B, 0);
        pump();
        SDL_JoystickSetVirtualButton(second, SDL_CONTROLLER_BUTTON_B, 1);
        check((pump().keyinput & 2u) == 0, "until its next press");
        SDL_JoystickSetVirtualButton(second, SDL_CONTROLLER_BUTTON_B, 0);
        pump();
        recomp_runtime_ui_open(ui);
        int deadzone = 0;
        check(window.menu_set("input.controller_deadzone", 35) &&
                  window.menu_get("input.controller_deadzone", &deadzone) && deadzone == 35,
              "the deadzone changes");
        check(window.menu_set("graphics.screen_model", 4), "the screen model changes");
        window.set_runtime_ui(nullptr);
    }
    {
        gbarecomp::HostWindow window;
        check(window.open(1), "window opens again");
        window.load_input_config(dir.c_str());
        const auto text = [&](const char* key) { std::string value; window.menu_text(key, &value); return value; };
        check(text("input.keyboard.a") == "Z" && text("input.keyboard.b") == "Q" &&
                  text("input.keyboard.l") == "Tab" && text("input.shortcut.Turbo") == "C" &&
                  text("input.shortcut.Pause") == "Ctrl+O",
              "keys are read back");
        check(text("input.controller_choice") == "Second pad", "the chosen controller is read back");
        check(window.saved_setting("Launcher", "screen") == "classic" &&
                  window.saved_setting("Launcher", "assist_fast_key") == "0",
              "the screen model is saved, and a game key frees the second fast-forward key");
        SDL_JoystickClose(second);
        for (int device = 0; device < SDL_NumJoysticks(); ++device)
            if (std::string(SDL_JoystickNameForIndex(device)) == "Second pad") {
                SDL_JoystickDetachVirtual(device);
                break;
            }
        SDL_JoystickUpdate(); SDL_PumpEvents(); window.pump();
        check(text("input.controller_choice") == "First pad", "another controller takes over once it's unplugged");
        check(text("input.controller.a") == "B" && text("input.controller.b") == "X" &&
                  text("input.controller.r") == "Right trigger" &&
                  text("input.controller_shortcut.fast_forward") == "RB" &&
                  text("input.controller_shortcut.menu") == "Y",
              "buttons are read back");
        check(window.menu_action("input.reset_keyboard") && window.menu_action("input.reset_shortcuts") &&
                  window.menu_action("input.reset_controller"),
              "resets run");
        check(text("input.keyboard.a") == "X" && text("input.keyboard.l") == "C" &&
                  text("input.shortcut.Turbo") == "Tab" && text("input.controller.a") == "A" &&
                  text("input.controller.r") == "RB" && text("input.controller_shortcut.menu") == "Click a stick",
              "resets bring the defaults back");

        window.set_runtime_ui(ui);
        window.set_game_buttons_first(true);
        recomp_runtime_ui_open(ui);
        const auto set = [&](const char* item, int button) {
            window.menu_action(item);
            for (const int down : {1, 0}) {
                SDL_JoystickSetVirtualButton(first, button, down);
                SDL_JoystickUpdate(); SDL_PumpEvents(); window.pump();
            }
        };
        const char* const menu = "input.controller_shortcut.menu";
        set("input.controller.l", SDL_CONTROLLER_BUTTON_X);
        set(menu, SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        check(text(menu) == "LB", "the menu takes a button the game no longer uses");
        window.menu_action("input.reset_controller");
        check(text("input.controller.l") == "LB" && text(menu) == "Click a stick",
              "the stick clicks are back when the game needs the button");
        set("input.controller_shortcut.fast_forward", SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        check(text("input.controller_shortcut.fast_forward") == "LB" && text(menu) == "Click a stick",
              "or when fast-forward takes it");
        window.set_runtime_ui(nullptr);
        window.save_setting("Launcher", "menu_pad", "109");
        window.load_input_config(dir.c_str());
        check(text(menu) == "Left trigger", "a trigger is read back");
        window.save_setting("Launcher", "menu_pad", "9999");
    }
    {
        gbarecomp::HostWindow window;
        check(window.open(1), "window opens a third time");
        window.load_input_config(dir.c_str());
        std::string value;
        window.menu_text("input.controller_shortcut.menu", &value);
        check(value == "Click a stick", "a wrong value in the file is ignored");
    }
    recomp_runtime_ui_destroy(ui);
    SDL_Quit();
    std::printf("menu bindings contract: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
#endif
