#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace onda {
inline const juce::String audioFilePatterns = "*.wav;*.wave;*.mp3;*.flac;*.ogg;*.oga;*.opus;*.m4a;*.m4b;*.aac;*.aif;*.aiff;*.aifc;*.wma;*.ape;*.wv;*.ac3;*.amr;*.au;*.snd;*.caf;*.mp2;*.mka;*.mid;*.midi";
// ".ts" and ".mts" are left out because folders of source code are full of them; those files
// still play when opened directly.
inline const juce::String videoFilePatterns = "*.mp4;*.m4v;*.mov;*.qt;*.mkv;*.webm;*.avi;*.divx;*.mpg;*.mpeg;*.mpe;*.m2v;*.m2ts;*.vob;*.wmv;*.asf;*.flv;*.f4v;*.3gp;*.3g2;*.ogv;*.ogm;*.mxf;*.dv;*.rm;*.rmvb;*.nsv;*.mj2";
inline const juce::String mediaFilePatterns = audioFilePatterns + ";" + videoFilePatterns;
inline bool isAudioFile(const juce::File& file) { return file.hasFileExtension(audioFilePatterns.replace("*.", "")); }
inline bool isVideoFile(const juce::File& file) { return file.hasFileExtension(videoFilePatterns.replace("*.", "")); }
inline juce::File musicRoot() {
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("music/neobox");
}
}
