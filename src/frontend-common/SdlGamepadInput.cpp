#include "frontend-common/SdlGamepadInput.h"

#define SDL_MAIN_HANDLED    // Ver SdlAudioOutput.cpp
#include <SDL.h>

namespace
{
    using C = GamepadControl;

    struct ButtonMap
    {
        SDL_GameControllerButton sdl;
        GamepadControl           control;
    };

    constexpr ButtonMap BUTTONS[] =
    {
        { SDL_CONTROLLER_BUTTON_A,             C::South         },
        { SDL_CONTROLLER_BUTTON_B,             C::East          },
        { SDL_CONTROLLER_BUTTON_X,             C::West          },
        { SDL_CONTROLLER_BUTTON_Y,             C::North         },
        { SDL_CONTROLLER_BUTTON_BACK,          C::Back          },
        { SDL_CONTROLLER_BUTTON_GUIDE,         C::Guide         },
        { SDL_CONTROLLER_BUTTON_START,         C::Start         },
        { SDL_CONTROLLER_BUTTON_LEFTSTICK,     C::LeftStick     },
        { SDL_CONTROLLER_BUTTON_RIGHTSTICK,    C::RightStick    },
        { SDL_CONTROLLER_BUTTON_LEFTSHOULDER,  C::LeftShoulder  },
        { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, C::RightShoulder },
        { SDL_CONTROLLER_BUTTON_DPAD_UP,       C::DpadUp        },
        { SDL_CONTROLLER_BUTTON_DPAD_DOWN,     C::DpadDown      },
        { SDL_CONTROLLER_BUTTON_DPAD_LEFT,     C::DpadLeft      },
        { SDL_CONTROLLER_BUTTON_DPAD_RIGHT,    C::DpadRight     },
    };

    // Eixo -> controle no lado negativo e no positivo (gatilhos só têm o positivo)
    struct AxisMap
    {
        SDL_GameControllerAxis sdl;
        GamepadControl         negative;
        GamepadControl         positive;
    };

    constexpr AxisMap AXES[] =
    {
        { SDL_CONTROLLER_AXIS_LEFTX,        C::LeftStickLeft,  C::LeftStickRight  },
        { SDL_CONTROLLER_AXIS_LEFTY,        C::LeftStickUp,    C::LeftStickDown   },
        { SDL_CONTROLLER_AXIS_RIGHTX,       C::RightStickLeft, C::RightStickRight },
        { SDL_CONTROLLER_AXIS_RIGHTY,       C::RightStickUp,   C::RightStickDown  },
        { SDL_CONTROLLER_AXIS_TRIGGERLEFT,  C::None,           C::LeftTrigger     },
        { SDL_CONTROLLER_AXIS_TRIGGERRIGHT, C::None,           C::RightTrigger    },
    };

    constexpr Sint16 AXIS_THRESHOLD = 16000;    // ~50% do curso: abaixo disso conta como solto

    SDL_GameController* asController(void* handle) { return static_cast<SDL_GameController*>(handle); }
}

bool SdlGamepadInput::open(std::string* error)
{
    close();

    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    // Sem janela do SDL, o foco é decidido pelo Qt
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Controles da Nintendo seguem a posição dos botões
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    // Windows: o estado dos controles chega como mensagens (Raw Input) a uma janela oculta
    // do SDL, que só o laço de vídeo do SDL processa. Sem vídeo do SDL, uma thread
    // própria precisa processá-las, senão os botões nunca saem do zero
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");

    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0)
    {
        if (error) *error = SDL_GetError();
        return false;
    }
    initialized = true;
    return true;    // Os gamepads já conectados chegam como eventos no primeiro poll()
}

void SdlGamepadInput::close()
{
    if (!initialized) return;
    for (Slot& slot : pads)
    {
        if (slot.controller) SDL_GameControllerClose(asController(slot.controller));
        slot = Slot{};
    }
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    initialized = false;
}

std::vector<GamepadInput::Change> SdlGamepadInput::poll()
{
    std::vector<Change> changes;
    if (!initialized) return changes;

    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        if (event.type == SDL_CONTROLLERDEVICEADDED)
            attach(event.cdevice.which, changes);       // which = índice do dispositivo
        else if (event.type == SDL_CONTROLLERDEVICEREMOVED)
            detach(event.cdevice.which, changes);       // which = id da instância
    }
    return changes;
}

GamepadState SdlGamepadInput::state(int slot) const
{
    if (slot < 0 || slot >= SLOT_COUNT || !pads[slot].controller) return 0;
    SDL_GameController* pad = asController(pads[slot].controller);

    GamepadState state = 0;
    for (const ButtonMap& map : BUTTONS)
        if (SDL_GameControllerGetButton(pad, map.sdl))
            state |= bitOf(map.control);

    for (const AxisMap& map : AXES)
    {
        const Sint16 value = SDL_GameControllerGetAxis(pad, map.sdl);
        if (value < -AXIS_THRESHOLD) state |= bitOf(map.negative);
        if (value >  AXIS_THRESHOLD) state |= bitOf(map.positive);
    }
    return state;
}

std::string SdlGamepadInput::name(int slot) const
{
    return (slot >= 0 && slot < SLOT_COUNT) ? pads[slot].name : std::string();
}

void SdlGamepadInput::attach(int deviceIndex, std::vector<Change>& changes)
{
    const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(deviceIndex);
    for (const Slot& slot : pads)
        if (slot.controller && slot.instanceId == id) return;   // Já conectado

    for (int i = 0; i < SLOT_COUNT; i++)
    {
        if (pads[i].controller) continue;
        SDL_GameController* pad = SDL_GameControllerOpen(deviceIndex);
        if (!pad) return;

        const char* name = SDL_GameControllerName(pad);
        pads[i] = { pad, id, name ? name : "Gamepad" };
        changes.push_back({ i, true, pads[i].name });
        return;
    }
    // Sem vaga livre: o gamepad é ignorado até uma vaga ser liberada
}

void SdlGamepadInput::detach(int32_t instanceId, std::vector<Change>& changes)
{
    for (int i = 0; i < SLOT_COUNT; i++)
    {
        if (!pads[i].controller || pads[i].instanceId != instanceId) continue;
        SDL_GameControllerClose(asController(pads[i].controller));
        changes.push_back({ i, false, pads[i].name });
        pads[i] = Slot{};
        return;
    }
}
