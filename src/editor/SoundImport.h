// Sound files of all kinds that Windows can play, turned into the WAV files that the engine uses.
#pragma once
#include "../engine/Sound.h"
bool IsSoundFile(const std::string& path);                                       // by extension
bool ReadSoundFile(const std::string& path, SoundClip& c, std::string& error);
