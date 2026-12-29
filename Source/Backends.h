#pragma once
#include <memory>
#include "AudioTypes.h"
namespace mn {
std::unique_ptr<IAudioBackend> makeWinMmBackend();
std::unique_ptr<IAudioBackend> makeWasapiBackend(bool exclusive);
std::unique_ptr<IAudioBackend> makeAsioBackend();
}
