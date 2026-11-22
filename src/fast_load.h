#pragma once

#include <Windows.h>

namespace goh::fastload {

void InitializeWorker(HMODULE selfModule);
void Shutdown(bool processTerminating);

} // namespace goh::fastload
