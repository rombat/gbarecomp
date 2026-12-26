// Remapping from the in-game menu. Included by host_window.cpp, inside its unnamed namespace.
//
// Menu item keys:
//   input.keyboard.<a|b|select|start|right|left|up|down|r|l>
//   input.controller.<same names>
//   input.shortcut.<kHotkeyNames>
//   input.controller_shortcut.<fast_forward|menu>
//   input.controller_choice

struct BindTarget {
    enum Kind { None, Key, Shortcut, Pad, PadFastForward, PadMenu, Controller } kind = None;
    int index = 0;  // bind_sc bit, HostHotkey or kRuiGbaPadSpec slot
};

struct KeyPress {
    SDL_Scancode code = SDL_SCANCODE_UNKNOWN;
    Uint16 mods = 0;
    bool operator==(const KeyPress& other) const { return code == other.code && mods == other.mods; }
};

constexpr Uint32 kCaptureTimeoutMs = 5000;
constexpr int kAxisPressed = 16000;
constexpr int kMenuTriggerPressed = 20000;  // SDL 2 can read 16383 from a trigger nobody touched yet

BindTarget bind_target(const std::string& key) {
    const auto named = [&](const char* prefix, const char* name) { return key == std::string(prefix) + name; };
    for (const auto& button : kBindKeys)
        if (named("input.keyboard.", button.name)) return {BindTarget::Key, button.bit};
    for (int h = 0; h < HK_COUNT; ++h)
        if (named("input.shortcut.", kHotkeyNames[h])) return {BindTarget::Shortcut, h};
    for (int slot = 0; slot < RUI_GBA_PAD_ACTIONS; ++slot)
        if (named("input.controller.", kRuiGbaPadKeys[slot])) return {BindTarget::Pad, slot};
    if (key == "input.controller_shortcut.fast_forward") return {BindTarget::PadFastForward, 0};
    if (key == "input.controller_shortcut.menu") return {BindTarget::PadMenu, 0};
    if (key == "input.controller_choice") return {BindTarget::Controller, 0};
    return {};
}

bool uses_keyboard(BindTarget target) {
    return target.kind == BindTarget::Key || target.kind == BindTarget::Shortcut;
}

// ---- keyboard ---------------------------------------------------------------

std::string hotkey_text(const HotkeyBind& bind) {
    if (bind.key == SDLK_UNKNOWN) return {};
    return std::string(bind.mods & KMOD_CTRL ? "Ctrl+" : "") + (bind.mods & KMOD_ALT ? "Alt+" : "") +
           (bind.mods & KMOD_SHIFT ? "Shift+" : "") + SDL_GetKeyName(bind.key);
}

KeyPress bound_key(const Backend* b, BindTarget target) {
    if (target.kind == BindTarget::Key) return {b->bind_sc[target.index], 0};
    const HotkeyBind& bind = b->hotkeys[target.index];
    return {SDL_GetScancodeFromKey(bind.key), bind.mods};
}

// Both files are read back by name, and '#' starts a comment there.
bool can_bind_key(BindTarget target, const KeyPress& press) {
    if (press.code == SDL_SCANCODE_UNKNOWN) return false;
    if (target.kind == BindTarget::Key) {
        const std::string name = SDL_GetScancodeName(press.code);
        return press.mods == 0 && name.find('#') == std::string::npos && scancode_from_name(name.c_str()) == press.code;
    }
    // A modifier alone never fires: holding it is one modifier too many.
    if (press.code >= SDL_SCANCODE_LCTRL && press.code <= SDL_SCANCODE_RGUI) return false;
    const HotkeyBind bind{SDL_GetKeyFromScancode(press.code), press.mods};
    const std::string text = hotkey_text(bind);
    const HotkeyBind read = parse_hotkey(text.c_str());
    return !text.empty() && text.find('#') == std::string::npos && read.key == bind.key && read.mods == bind.mods;
}

void bind_key(Backend* b, BindTarget target, const KeyPress& press) {
    if (target.kind == BindTarget::Key) {
        b->bind_sc[target.index] = press.code;
        const char* name = press.code == SDL_SCANCODE_UNKNOWN ? "None" : SDL_GetScancodeName(press.code);
        for (const auto& button : kBindKeys)
            if (button.bit == target.index) save_ini_value(b->keybinds_path, "player1", button.name, name);
        return;
    }
    HotkeyBind& bind = b->hotkeys[target.index];
    bind = {press.code == SDL_SCANCODE_UNKNOWN ? SDLK_UNKNOWN : SDL_GetKeyFromScancode(press.code), press.mods};
    save_ini_value(b->launcher_config_path, "KeyMap", kHotkeyNames[target.index], hotkey_text(bind));
}

BindTarget key_owner(const Backend* b, const KeyPress& press) {
    for (int bit = 0; bit < 10; ++bit)
        if (bound_key(b, {BindTarget::Key, bit}) == press) return {BindTarget::Key, bit};
    for (int h = 0; h < HK_COUNT; ++h)
        if (bound_key(b, {BindTarget::Shortcut, h}) == press) return {BindTarget::Shortcut, h};
    return {};
}

// The second fast-forward key has no row in the menu, so it gives way.
void free_second_fast_forward_key(Backend* b, const KeyPress& press) {
    if (press.code == SDL_SCANCODE_UNKNOWN || press.mods || press.code != b->assist_key[kFastForward]) return;
    b->assist_key[kFastForward] = SDL_SCANCODE_UNKNOWN;
    save_ini_value(b->launcher_config_path, "Launcher", "assist_fast_key", "0");
}

const char* assign_key(Backend* b, BindTarget target, const KeyPress& press) {
    if (!can_bind_key(target, press)) return "This key can't be used";
    const KeyPress old = bound_key(b, target);
    if (old == press) return "Saved";
    const BindTarget owner = key_owner(b, press);
    if (owner.kind != BindTarget::None) {
        if (!can_bind_key(owner, old)) return "Already used";
        bind_key(b, owner, old);
    }
    free_second_fast_forward_key(b, press);
    bind_key(b, target, press);
    return owner.kind == BindTarget::None ? "Saved" : "Swapped with the other one";
}

// After a reset, a key can be both a game key and a shortcut: the game keeps it.
void drop_shadowed_shortcuts(Backend* b) {
    for (int h = 0; h < HK_COUNT; ++h) {
        const KeyPress press = bound_key(b, {BindTarget::Shortcut, h});
        if (press.code != SDL_SCANCODE_UNKNOWN && key_owner(b, press).kind == BindTarget::Key)
            bind_key(b, {BindTarget::Shortcut, h}, {});
    }
    for (int bit = 0; bit < 10; ++bit) free_second_fast_forward_key(b, bound_key(b, {BindTarget::Key, bit}));
}

// ---- controller -------------------------------------------------------------
// A source is stored like assist_pad: 0 none, 1 + button, or assist_pad_axis().

std::string pad_guid(SDL_GameController* controller) {
    char guid[40] = {};
    if (controller)
        SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(SDL_GameControllerGetJoystick(controller)), guid, sizeof(guid));
    return guid;
}

std::string pad_binds_path(const Backend* b) { return b->input_config_dir + "/input.ini"; }

int bound_source(const Backend* b, BindTarget target) {
    if (target.kind == BindTarget::PadFastForward) return fast_forward_source(b);
    if (target.kind == BindTarget::PadMenu) return menu_source(b);
    if (b->pad_buttons[target.index] >= 0) return 1 + b->pad_buttons[target.index];
    if (b->pad_axes[target.index] >= 0)
        return assist_pad_axis(b->pad_axes[target.index], b->pad_axis_dirs[target.index] > 0);
    return 0;
}

// Call load_controller_bindings() after the last one of a swap: reading the file
// "repairs" two directions that share a button, as they do halfway through.
void save_source(Backend* b, BindTarget target, int source) {
    if (target.kind == BindTarget::PadFastForward) {
        b->assist_pad[kFastForward] = source;
        save_ini_value(b->launcher_config_path, "Launcher", "assist_fast_pad", std::to_string(source));
        return;
    }
    if (target.kind == BindTarget::PadMenu) {
        b->menu_pad = source;
        save_ini_value(b->launcher_config_path, "Launcher", "menu_pad", std::to_string(source));
        return;
    }
    const std::string path = pad_binds_path(b), guid = pad_guid(b->controller);
    const bool axis = source >= 100;
    const int kind = source == 0 ? 0 : axis ? 2 : 1;
    const int code = axis ? (source - 100) / 2 : source - 1;
    rui_pad_binds_set(&kRuiGbaPadSpec, path.c_str(), guid.c_str(), target.index, kind, code,
                      axis && (source - 100) % 2 == 0 ? -1 : 1);
}

const char* assign_source(Backend* b, BindTarget target, int source) {
    const int old = bound_source(b, target);
    if (old == source) return "Saved";
    // No swap with the menu: it would hand its stick click to the game.
    if (target.kind == BindTarget::PadMenu) {
        if (game_uses_source(b, source) || fast_forward_source(b) == source) return "Already used";
        save_source(b, target, source);
        return "Saved";
    }
    if (menu_source(b) == source) return "Already used";
    // The left stick already moves the character, unless a direction uses it.
    if (target.kind == BindTarget::PadFastForward && b->stick_dpad &&
        source >= assist_pad_axis(SDL_CONTROLLER_AXIS_LEFTX, false) &&
        source <= assist_pad_axis(SDL_CONTROLLER_AXIS_LEFTY, true))
        return "Already used";
    BindTarget owner;
    if (bound_source(b, {BindTarget::PadFastForward, 0}) == source) owner = {BindTarget::PadFastForward, 0};
    for (int slot = 0; slot < RUI_GBA_PAD_ACTIONS; ++slot)
        if (bound_source(b, {BindTarget::Pad, slot}) == source) owner = {BindTarget::Pad, slot};
    if (owner.kind != BindTarget::None && old == 0) return "Already used";
    if (target.kind == BindTarget::Pad)
        rui_pad_binds_remember(&kRuiGbaPadSpec, pad_binds_path(b).c_str(), pad_guid(b->controller).c_str(),
                               SDL_GameControllerName(b->controller), -1);
    // A second source for the same button has no row in the menu, so it gives way.
    for (int slot = RUI_GBA_PAD_ACTIONS; slot < kRuiGbaPadSpec.count; ++slot)
        if (bound_source(b, {BindTarget::Pad, slot}) == source) save_source(b, {BindTarget::Pad, slot}, 0);
    if (owner.kind != BindTarget::None) save_source(b, owner, old);
    save_source(b, target, source);
    load_controller_bindings(b);
    return owner.kind == BindTarget::None ? "Saved" : "Swapped with the other one";
}

const char* source_text(int source) {
    static const char* const buttons[] = {
        "A", "B", "X", "Y", "Back", "Guide", "Start", "Left stick click", "Right stick click", "LB", "RB",
        "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Misc", "Paddle 1", "Paddle 2", "Paddle 3",
        "Paddle 4", "Touchpad"};
    static const char* const axes[] = {
        "Left stick left", "Left stick right", "Left stick up", "Left stick down",
        "Right stick left", "Right stick right", "Right stick up", "Right stick down",
        "Left trigger", "Left trigger", "Right trigger", "Right trigger"};
    if (source >= 100) return source - 100 < int(std::size(axes)) ? axes[source - 100] : "None";
    return source > 0 && source <= int(std::size(buttons)) ? buttons[source - 1] : "None";
}

// ---- waiting for a press ----------------------------------------------------

void end_capture(Backend* b, const char* status) {
    b->capture_key.clear();
    for (SDL_GameController* controller : b->capture_controllers) SDL_GameControllerClose(controller);
    b->capture_controllers.clear();
    if (status && b->runtime_ui) recomp_runtime_ui_set_status(b->runtime_ui, status);
}

void begin_capture(Backend* b, const std::string& key) {
    end_capture(b, nullptr);
    b->capture_key = key;
    b->capture_until = SDL_GetTicks() + kCaptureTimeoutMs;
    b->capture_axes_held = 0;
    b->runtime_ui_dir = -1;  // its release would be missed, and the selection would run away
    for (int axis = 0; b->controller && axis < SDL_CONTROLLER_AXIS_MAX; ++axis)
        if (std::abs(int(SDL_GameControllerGetAxis(b->controller, SDL_GameControllerAxis(axis)))) > kAxisPressed / 2)
            b->capture_axes_held |= 1u << axis;
    // Only an open controller sends its presses.
    if (bind_target(key).kind == BindTarget::Controller)
        for (int device = 0; device < SDL_NumJoysticks(); ++device)
            if (SDL_IsGameController(device))
                if (SDL_GameController* controller = SDL_GameControllerOpen(device))
                    b->capture_controllers.push_back(controller);
}

void update_capture(Backend* b) {
    if (b->capture_key.empty()) return;
    if (!runtime_menu_open(b)) end_capture(b, nullptr);
    else if (SDL_TICKS_PASSED(SDL_GetTicks(), b->capture_until)) end_capture(b, "Nothing changed");
}

void use_controller(Backend* b, SDL_JoystickID id) {
    for (int device = 0; device < SDL_NumJoysticks(); ++device) {
        if (SDL_JoystickGetDeviceInstanceID(device) != id) continue;
        close_game_controller(b);
        open_game_controller(b, device);
        b->preferred_pad_guid = pad_guid(b->controller);
        save_ini_value(b->launcher_config_path, "Launcher", "player_guid", b->preferred_pad_guid);
        return;
    }
}

bool is_stick_click(int button) {
    return button == SDL_CONTROLLER_BUTTON_LEFTSTICK || button == SDL_CONTROLLER_BUTTON_RIGHTSTICK;
}

// These already do something in the menu, or open it together (Start + Back).
bool used_by_menu(int button) {
    return button == SDL_CONTROLLER_BUTTON_A || button == SDL_CONTROLLER_BUTTON_B ||
           button == SDL_CONTROLLER_BUTTON_START || button == SDL_CONTROLLER_BUTTON_BACK ||
           (button >= SDL_CONTROLLER_BUTTON_DPAD_UP && button <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
}

// A trigger sends its position, not presses.
// The one just pressed for a row of the menu must not open or close it too.
void update_menu_trigger(Backend* b, bool was_capturing) {
    const int source = menu_source(b);
    const int value = is_trigger(source) && b->controller
        ? SDL_GameControllerGetAxis(b->controller, SDL_GameControllerAxis((source - 100) / 2)) : 0;
    const bool down = value > (b->menu_trigger_down ? kAxisPressed / 2 : kMenuTriggerPressed);
    if (down && !b->menu_trigger_down && !was_capturing && b->runtime_ui) runtime_ui_toggle(b->runtime_ui);
    b->menu_trigger_down = down;
}

// True when the press is for the row being remapped, so nothing else may see it.
bool capture_event(Backend* b, const SDL_Event& e) {
    const BindTarget target = bind_target(b->capture_key);
    if (target.kind == BindTarget::None) {
        // The key just bound may still be held: its repeats would move the selection.
        if (e.type == SDL_KEYUP && e.key.keysym.scancode == b->capture_key_held)
            b->capture_key_held = SDL_SCANCODE_UNKNOWN;
        return e.type == SDL_KEYDOWN && e.key.repeat && e.key.keysym.scancode == b->capture_key_held;
    }
    const auto reserved = [b] { recomp_runtime_ui_set_status(b->runtime_ui, "Reserved, try another one"); };
    switch (e.type) {
        case SDL_KEYDOWN: {
            const SDL_Scancode code = e.key.keysym.scancode;
            if (e.key.repeat) return true;
            if (code == SDL_SCANCODE_ESCAPE) {
                end_capture(b, "Nothing changed");
            } else if (uses_keyboard(target)) {
                if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F9) { reserved(); return true; }
                KeyPress press{code, 0};
                if (target.kind == BindTarget::Shortcut) {
                    if (code >= SDL_SCANCODE_LCTRL && code <= SDL_SCANCODE_RGUI) return true;
                    for (const int mod : {KMOD_CTRL, KMOD_ALT, KMOD_SHIFT})
                        if (e.key.keysym.mod & mod) press.mods |= Uint16(mod);
                }
                end_capture(b, assign_key(b, target, press));
            } else {
                return true;
            }
            b->capture_key_held = code;
            return true;
        }
        case SDL_CONTROLLERBUTTONDOWN: {
            const int button = e.cbutton.button;
            if (target.kind == BindTarget::Controller) {
                use_controller(b, e.cbutton.which);
                end_capture(b, "Saved");
            } else if (e.cbutton.which != b->controller_id) {
                return true;
            } else if (uses_keyboard(target)) {
                if (button == SDL_CONTROLLER_BUTTON_B) end_capture(b, "Nothing changed");
            } else if (target.kind == BindTarget::PadMenu ? used_by_menu(button) : is_stick_click(button)) {
                reserved();
            } else if (button == SDL_CONTROLLER_BUTTON_GUIDE) {
                reserved();
            } else {
                end_capture(b, assign_source(b, target, 1 + button));
            }
            return true;
        }
        case SDL_CONTROLLERAXISMOTION: {
            const int axis = e.caxis.axis, value = e.caxis.value;
            const int source = assist_pad_axis(axis, value > 0);
            // A click often tilts the stick too, so the menu takes no stick direction.
            if (uses_keyboard(target) || target.kind == BindTarget::Controller ||
                (target.kind == BindTarget::PadMenu && !is_trigger(source)) || e.caxis.which != b->controller_id)
                return true;
            if (std::abs(value) <= kAxisPressed / 2) b->capture_axes_held &= ~(1u << axis);
            if (std::abs(value) <= kAxisPressed || (b->capture_axes_held & (1u << axis))) return true;
            if (is_trigger(source)) b->menu_trigger_down = true;  // the rest of this pull isn't a new press
            end_capture(b, assign_source(b, target, source));
            // Still tilted: the menu must not take it for a move.
            if (axis == SDL_CONTROLLER_AXIS_LEFTX) b->runtime_ui_stick_x = value > 0 ? 1 : -1;
            if (axis == SDL_CONTROLLER_AXIS_LEFTY) b->runtime_ui_stick_y = value > 0 ? 1 : -1;
            return true;
        }
        case SDL_KEYUP:
        case SDL_CONTROLLERBUTTONUP: return true;
        default: return false;
    }
}

// ---- what the menu asks -----------------------------------------------------

std::string binding_text(const Backend* b, const std::string& key) {
    const BindTarget target = bind_target(key);
    if (key == b->capture_key) return uses_keyboard(target) ? "Press a key..." : "Press a button...";
    switch (target.kind) {
        case BindTarget::Key: {
            const SDL_Scancode code = b->bind_sc[target.index];
            // The name on the player's keyboard: the B button is Z on QWERTY, W on AZERTY.
            const char* name = SDL_GetKeyName(SDL_GetKeyFromScancode(code));
            return name && *name ? name : SDL_GetScancodeName(code);
        }
        case BindTarget::Shortcut: return hotkey_text(b->hotkeys[target.index]);
        case BindTarget::Pad:
        case BindTarget::PadFastForward: return source_text(bound_source(b, target));
        case BindTarget::PadMenu: {
            const int source = bound_source(b, target);
            return source ? source_text(source) : "Click a stick";
        }
        case BindTarget::Controller: {
            const char* name = b->controller ? SDL_GameControllerName(b->controller) : nullptr;
            return name ? name : "None";
        }
        case BindTarget::None: break;
    }
    return {};
}

bool reset_bindings(Backend* b, const std::string& key) {
    if (key == "input.reset_keyboard") {
        for (int bit = 0; bit < 10; ++bit) bind_key(b, {BindTarget::Key, bit}, {kDefaultBinds[bit], 0});
        drop_shadowed_shortcuts(b);
    } else if (key == "input.reset_shortcuts") {
        for (int h = 0; h < HK_COUNT; ++h) {
            const HotkeyBind bind = parse_hotkey(kHotkeyDefaults[h]);
            bind_key(b, {BindTarget::Shortcut, h}, {SDL_GetScancodeFromKey(bind.key), bind.mods});
        }
        b->assist_key[kFastForward] = SDL_SCANCODE_2;
        save_ini_value(b->launcher_config_path, "Launcher", "assist_fast_key", std::to_string(SDL_SCANCODE_2));
        drop_shadowed_shortcuts(b);
        save_source(b, {BindTarget::PadFastForward, 0}, assist_pad_axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, true));
        save_source(b, {BindTarget::PadMenu, 0}, 0);
    } else if (key == "input.reset_controller") {
        if (!b->controller) return false;
        const std::string path = pad_binds_path(b), guid = pad_guid(b->controller);
        rui_pad_binds_reset(&kRuiGbaPadSpec, path.c_str(), guid.c_str());
        rui_pad_binds_remember(&kRuiGbaPadSpec, path.c_str(), guid.c_str(), SDL_GameControllerName(b->controller),
                               kRuiGbaPadSpec.default_deadzone_pct);
        load_controller_bindings(b);
        b->preferred_pad_guid.clear();
        save_ini_value(b->launcher_config_path, "Launcher", "player_guid", "");
    } else {
        return false;
    }
    return true;
}
