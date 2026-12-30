#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace onda {
inline const juce::String audioFilePatterns = "*.wav;*.wave;*.mp3;*.flac;*.ogg;*.oga;*.opus;*.m4a;*.m4b;*.aac;*.aif;*.aiff;*.aifc;*.wma;*.ape;*.wv;*.ac3;*.amr;*.au;*.snd;*.caf;*.mp2;*.mka;*.mid;*.midi";
inline juce::File musicRoot() {
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("music/neobox");
}
}
