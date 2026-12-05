#include "Audio.h"
#include "Engine.h"
#include "GameUtil.h"
#include "filefunc.h"

#include <fluidsynth.h>

#include <cmath>

namespace
{
float volumePercentToGain(int volume)
{
    if (volume <= 0)
    {
        return 0.0f;
    }
    if (volume >= 100)
    {
        return 1.0f;
    }

    const float normalized = static_cast<float>(volume) / 100.0f;
    return std::pow(normalized, 2.2f);
}

bool isMidiFile(const std::string& file)
{
    return file.contains(".mid") || file.contains(".midi") || file.contains(".kar");
}

void suppressFluidSynthDebugLogs()
{
    fluid_set_log_function(FLUID_DBG, nullptr, nullptr);
    fluid_set_log_function(FLUID_INFO, nullptr, nullptr);
}
}

Audio::Audio()
{
    suppressFluidSynthDebugLogs();
    MIX_Init();
    SDL_AudioSpec spec{};
    spec.freq = 22050;
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;
    mixer_ = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (mixer_ == nullptr)
    {
        LOG("MIX_CreateMixerDevice error: {}\n", SDL_GetError());
    }
    track_music_ = MIX_CreateTrack(mixer_);
    track_wav_.resize(20);
    for (auto& t : track_wav_)
    {
        t = MIX_CreateTrack(mixer_);
    }
    init();
}

Audio::~Audio()
{
    // If SDL_Mixer is used, teardown must happen before SDL_Quit; this singleton cannot guarantee that order, so skip cleanup here.
}

void Audio::init()
{
    // Audio files are loaded on demand in play*() methods.
}

void Audio::playMusic(int num)
{
    if (num < 0)
    {
        return;
    }
    // Lazy load on first access
    if (music_.find(num) == music_.end())
    {
        auto path = std::format("{}music/{}.mid", GameUtil::PATH(), num);
        music_[num] = loadMusic(path);
        if (music_[num] == 0)
        {
            path = std::format("{}music/{}.mp3", GameUtil::PATH(), num);
            music_[num] = loadMusic(path);
        }
    }
    if (music_[num] == 0)
    {
        return;
    }
    stopMusic();
    playMusic(music_[num]);
    current_music_ = music_[num];
    current_music_index_ = num;
}

void Audio::playASound(int num, int volume)
{
    if (num < 0)
    {
        return;
    }
    // Lazy load on first access
    if (asound_.find(num) == asound_.end())
    {
        auto path = std::format("{}sound/atk{:02}.wav", GameUtil::PATH(), num);
        asound_[num] = loadWav(path);
    }
    if (asound_[num] == 0)
    {
        return;
    }
    if (volume < 0 || volume > 100)
    {
        volume = volume_wav_;
    }
    playWav(asound_[num], volume);
    current_sound_ = asound_[num];
}

void Audio::playESound(int num, int volume)
{
    if (num < 0)
    {
        return;
    }
    // Lazy load on first access
    if (esound_.find(num) == esound_.end())
    {
        auto path = std::format("{}sound/e{:02}.wav", GameUtil::PATH(), num);
        esound_[num] = loadWav(path);
    }
    if (esound_[num] == 0)
    {
        return;
    }
    if (volume < 0 || volume > 100)
    {
        volume = volume_wav_;
    }
    playWav(esound_[num], volume);
    current_sound_ = esound_[num];
}

void Audio::pauseMusic()
{
    MIX_PauseTrack(track_music_);
}

void Audio::resumeMusic()
{
    MIX_ResumeTrack(track_music_);
}

void Audio::stopMusic()
{
    MIX_StopTrack(track_music_, 22050);  // ~1 second fade at 22050 Hz (param is sample frames, not ms)
}

void Audio::stopWav()
{
    MIX_StopTrack(track_wav_[0], 0);
}

void Audio::playVoice(int voice_id, int volume)
{
    stopWav();
    if (voice_.find(voice_id) == voice_.end())
    {
        auto filename = std::format("{}voice/{}.mp3", GameUtil::PATH(), voice_id);
        if (!filefunc::fileExist(filename))
        {
            filename = std::format("{}voice/{}.wav", GameUtil::PATH(), voice_id);
        }
        voice_[voice_id] = loadWav(filename);
    }
    playWav(voice_[voice_id], volume, 0);
    current_sound_ = voice_[voice_id];
}

void Audio::setVolume(int v)
{
    volume_ = GameUtil::limit(v, 0, 100);
    if (track_music_)
    {
        MIX_SetTrackGain(track_music_, volumePercentToGain(volume_));
    }
}

void Audio::setVolumeWav(int v)
{
    volume_wav_ = GameUtil::limit(v, 0, 100);
}

MUSIC Audio::loadMusic(const std::string& file)
{
    if (isMidiFile(file))
    {
        // Load MIDI with fluidsynth + soundfont
        Prop pro;
        auto io = SDL_IOFromFile(file.c_str(), "rb");
        if (!io)
        {
            LOG("loadMusic: failed to open {}: {}\n", file, SDL_GetError());
            return nullptr;
        }
        pro.set(MIX_PROP_AUDIO_LOAD_IOSTREAM_POINTER, io);
        pro.set(MIX_PROP_AUDIO_DECODER_STRING, "fluidsynth");
#ifdef __EMSCRIPTEN__
        pro.set("SDL_mixer.decoder.fluidsynth.soundfont_path", (GameUtil::PATH() + "music/mid.sf3").c_str());
        Prop synthProps;
        synthProps.set("synth.lock-memory", 0);
        pro.set("SDL_mixer.decoder.fluidsynth.props", static_cast<int64_t>(synthProps.id()));
#else
        pro.set("SDL_mixer.decoder.fluidsynth.soundfont_path", (GameUtil::PATH() + "music/mid.sf2").c_str());
#endif
        auto m = MIX_LoadAudioWithProperties(pro.id());
        SDL_CloseIO(io);
        if (!m)
        {
            LOG("loadMusic: fluidsynth failed for {}: {}\n", file, SDL_GetError());
        }
        return m;
    }
    auto m = MIX_LoadAudio(nullptr, file.c_str(), false);
    if (!m)
    {
        LOG("loadMusic: failed to load {}: {}\n", file, SDL_GetError());
    }
    return m;
}

WAV Audio::loadWav(const std::string& file)
{
    return MIX_LoadAudio(nullptr, file.c_str(), false);
}

void Audio::playMusic(MUSIC m)
{
    if (!track_music_)
    {
        return;
    }

    LOG("playMusic: m={}, volume={}, track={}\n", (void*)m, volume_, (void*)track_music_);
    MIX_SetTrackGain(track_music_, volumePercentToGain(volume_));
    MIX_SetTrackAudio(track_music_, m);
    Prop pro;
    pro.set(MIX_PROP_PLAY_FADE_IN_MILLISECONDS_NUMBER, 500);
    pro.set(MIX_PROP_PLAY_LOOPS_NUMBER, -1);
    bool ok = MIX_PlayTrack(track_music_, pro.id());
    if (!ok)
    {
        LOG("playMusic: MIX_PlayTrack failed: {}\n", SDL_GetError());
    }
}

void Audio::playWav(WAV w, int volume, int track_num)
{
    if (volume < 0 || volume > 100)
    {
        volume = volume_wav_;
    }

    int tnum = track_num;
    if (tnum < 0)
    {
        tnum = current_track_num_;
    }
    if (tnum < 0 || tnum >= static_cast<int>(track_wav_.size()) || !track_wav_[tnum])
    {
        return;
    }

    MIX_SetTrackGain(track_wav_[tnum], volumePercentToGain(volume));
    MIX_SetTrackAudio(track_wav_[tnum], w);
    MIX_PlayTrack(track_wav_[tnum], 0);
    current_track_num_++;
    if (current_track_num_ >= static_cast<int>(track_wav_.size()))
    {
        current_track_num_ = 0;
    }
}

AssetReadiness Audio::preloadBattleAudio(BattleAudio kind, int id, bool retry)
{
    using enum AssetReadiness;
    if (id < 0) return Absent;
    auto& cache = kind == BattleAudio::Music ? music_ : kind == BattleAudio::Attack ? asound_ : esound_;
    if (auto found = cache.find(id); found != cache.end() && found->second) return Ready;

    const auto& root = GameUtil::PATH();
    AssetReadiness midi = Absent;
    if (kind == BattleAudio::Music)
    {
        const auto path = std::format("{}music/{}.mid", root, id);
        midi = GameUtil::prepareAssetFile(path, retry);
        if (midi == Loading || midi == Failed) return midi;
        if (midi == Ready)
        {
#ifdef __EMSCRIPTEN__
            const auto soundfont = GameUtil::prepareAssetFile(root + "music/mid.sf3", retry);
            if (soundfont == Loading || soundfont == Failed) return soundfont;
#endif
            if (auto audio = loadMusic(path))
            {
                cache[id] = audio;
                return Ready;
            }
        }
    }
    const auto path = kind == BattleAudio::Music ? std::format("{}music/{}.mp3", root, id)
        : std::format("{}sound/{}{:02}.wav", root, kind == BattleAudio::Attack ? "atk" : "e", id);
    const auto status = GameUtil::prepareAssetFile(path, retry);
    if (status == Loading || status == Failed) return status;
    if (status == Absent && midi == Ready) return Failed;
    if (status == Absent) return Absent;

    auto audio = kind == BattleAudio::Music ? loadMusic(path) : loadWav(path);
    if (!audio) return Failed;
    cache[id] = audio;
    return Ready;
}
