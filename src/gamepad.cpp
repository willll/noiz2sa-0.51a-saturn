/*
 * Saturn-compatible gamepad implementation
 * Simplified version using SDL1 joystick API directly
 * Replaces Linux evdev-based implementation
 */

#include <SDL.h>
#include <srl.hpp>
#include <srl_memory.hpp>  // for memory allocation
#include <srl_input.hpp>   // for Digital input
#include <srl_log.hpp>     // for logging
#include "system_factory.h"
#include "gamepad.h"

using namespace SRL::Input;

/** @brief Initialises the gamepad wrapper and verifies connectivity. */
bool initGamepad() {
    SRL::Logger::LogInfo("[GAMEPAD] create begin");
    gamepad = createDigitalGamepad(0);
    SRL::Logger::LogInfo("[GAMEPAD] create end ptr=%p", gamepad);
    if(gamepad == nullptr) {
        SRL::Logger::LogWarning("[GAMEPAD] Failed to initialize gamepad; continuing without controller");
        return false;
    } else {
        SRL::Logger::LogInfo("[GAMEPAD] Gamepad initialized successfully");
    }

    if (gamepad->IsConnected()) {
        SRL::Logger::LogInfo("[GAMEPAD] Gamepad is connected");
        return true;
    } else {
        SRL::Logger::LogWarning("[GAMEPAD] No gamepad detected");
        return false;
    }
}

/** @brief Releases the active gamepad handle. */
void closeGamepad() {
    destroyDigitalGamepad(gamepad);
}
