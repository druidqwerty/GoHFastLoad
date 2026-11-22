#pragma once

namespace goh::log {

void Init();
void Shutdown();
void Write(const char* fmt, ...);

} // namespace goh::log
