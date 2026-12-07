/*
 * Saturn gamepad: SRL's digital pad on port 0.
 */

#include <srl_input.hpp>
#include <srl_log.hpp>
#include "system_factory.h"
#include "gamepad.h"

using namespace SRL::Input;

/** @brief Opens pad 0; false (not fatal) if it can't be created or isn't plugged in. */
bool initGamepad() {
    gamepad = createDigitalGamepad(0);
    if (gamepad == nullptr) {
        SRL::Logger::LogWarning("[GAMEPAD] Failed to initialize gamepad; continuing without controller");
        return false;
    }
    if (!gamepad->IsConnected()) {
        SRL::Logger::LogWarning("[GAMEPAD] No gamepad detected");
        return false;
    }
    SRL::Logger::LogInfo("[GAMEPAD] Gamepad is connected");
    return true;
}

/** @brief Releases the active gamepad handle. */
void closeGamepad() {
    destroyDigitalGamepad(gamepad);
}
