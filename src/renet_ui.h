#pragma once

namespace renet {

// Installs safe hooks for Client::draw (RVA 0x2a24f5), NetMenu::step (RVA 0x15f865),
// and SwapBuffers IAT (chaining cleanly with VaganteContinue.dll and NGPlusTrainer).
void installUiAndMainHooks();

// Returns whether the F9 overlay is currently visible.
bool isOverlayOpen();

} // namespace renet
