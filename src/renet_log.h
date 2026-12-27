#pragma once

namespace renet {

void logInit();
void logShutdown();
void logMsg(const char* fmt, ...);

} // namespace renet
