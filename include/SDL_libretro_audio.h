/**
 * SDL_libretro - audio subsystem
 *
 * Pushes libretro's S16 stereo samples directly to SDL3 via SDL_PutAudioStreamData().
 * SDL handles the format conversion and volume gain.
 *
 * @file SDL_libretro_audio.h
 */

#if defined(SDL_LIBRETRO_IMPLEMENTATION) && !defined(SDL_LIBRETRO_AUDIO_IMPL_ONCE)
#define SDL_LIBRETRO_AUDIO_IMPL_ONCE

#ifndef SDL_LIBRETRO_AUDIO_DEFAULT_LATENCY_MS
/**
 * The threshold of audio latency in milliseconds.
 *
 * @see SDL_Libretro_GetAudioLatency()
 * @see SDL_Libretro_SetAudioLatency()
 */
#define SDL_LIBRETRO_AUDIO_DEFAULT_LATENCY_MS 100
#endif

#ifndef SDL_LIBRETRO_AUDIO_MAX_LATENCY_MS
/**
 * The highest audio latency in effect, in milliseconds.
 *
 * Latency requested above this by the application or the core is clamped.
 *
 * @see SDL_Libretro_UpdateAudioThreshold()
 */
#define SDL_LIBRETRO_AUDIO_MAX_LATENCY_MS 512
#endif

#ifndef SDL_LIBRETRO_AUDIO_DEFAULT_SAMPLE_RATE
/**
 * Fallback rate used when a core reports no audio sample rate (<= 0).
 */
#define SDL_LIBRETRO_AUDIO_DEFAULT_SAMPLE_RATE 48000
#endif

#ifndef SDL_LIBRETRO_AUDIO_DRC_MAX_DELTA
/**
 * The amount to push the DRC to correct audio pitch.
 *
 * The default is good for general use smoothing. Increase when expecting stutter.
 *
 * @see SDL_Libretro_UpdateDRC()
 */
#define SDL_LIBRETRO_AUDIO_DRC_MAX_DELTA 0.005
#endif

/**
 * @internal
 * Set how fast the audio stream consumes its queue, clamped to the range SDL accepts.
 *
 * SDL rejects frequency ratios outside [0.01, 100], which would otherwise
 * leave the previous ratio in place at extreme speeds.
 */
static bool SDL_Libretro_SetAudioRatio(SDL_Libretro* lr, float ratio) {
    if (!(ratio >= 0.01f)) ratio = 0.01f; // Also catches NaN.
    if (ratio > 100.0f) ratio = 100.0f;
    return SDL_SetAudioStreamFrequencyRatio(lr->core.audioStream, ratio);
}

/**
 * @internal
 * Top the audio queue up with silence to the DRC target (half the latency threshold).
 *
 * An empty queue underruns on any frame-time jitter, and DRC alone takes
 * seconds to build the headroom back, so playback starts from the target
 * fill instead: on init, after the queue is cleared, and after an underrun.
 * The target is a quarter of the hard cap in SDL_Libretro_QueueAudio(), so
 * the prefill is never trimmed, and it's where DRC reads zero drift.
 */
static void SDL_Libretro_PrefillAudio(SDL_Libretro* lr) {
    if (!lr || !lr->core.audioStream || lr->core.audioQueueThresholdBytes <= 0) return;

    int queued = SDL_GetAudioStreamQueued(lr->core.audioStream);
    if (queued < 0) return; // Ignore SDL errors.

    int16_t silence[512 * 2];
    SDL_zeroa(silence);
    int remaining = lr->core.audioQueueThresholdBytes / 2 - queued;
    remaining -= remaining % (int)(sizeof(int16_t) * 2); // Keep whole frames.
    while (remaining > 0) {
        int chunk = remaining > (int)sizeof(silence) ? (int)sizeof(silence) : remaining;
        if (!SDL_PutAudioStreamData(lr->core.audioStream, silence, chunk)) return;
        remaining -= chunk;
    }

    // The queue now sits on the target, so there's no drift left to correct.
    lr->core.drcDriftAvg = 0.0;
}

static void SDL_Libretro_QueueAudio(SDL_Libretro* lr, const void* samples, int bytes) {
    if (!lr->core.audioStream || bytes <= 0) return;

    // DRC steers the queue toward half of audioQueueThresholdBytes, so the
    // hard cap sits at double the threshold and only catches transient spikes
    // DRC can't absorb. When it trips, keep whatever still fits and drop just
    // the overflow: cutting a whole batch mid-waveform is an audible pop.
    int cap = lr->core.audioQueueThresholdBytes * 2;
    if (cap > 0) {
        int queued = SDL_GetAudioStreamQueued(lr->core.audioStream);
        if (queued >= 0 && bytes > cap - queued) {
            int room = cap - queued;
            if (room < 0) room = 0;
            room -= room % (int)(sizeof(int16_t) * 2); // Keep whole frames.

            // Dropping is expected back-pressure when ramping up, so this can be debug noise.
            if (lr->core.audioDropWarnCount < 10) {
                SDL_LogDebug(SDL_LOG_CATEGORY_AUDIO, "[SDL_Libretro] Audio queue full with %d bytes queued, dropping %d bytes", queued, bytes - room);
                lr->core.audioDropWarnCount++;
            }

            bytes = room;
            if (bytes <= 0) return;
        }
    }

    SDL_PutAudioStreamData(lr->core.audioStream, samples, bytes);
}

/**
 * @internal
 * Collect int16 stereo frames emitted during a rewind step.
 *
 * A core can emit a frame's audio across several callbacks, so it's gathered
 * here and reversed as a whole by SDL_Libretro_FlushRewindAudio() once
 * retro_run() returns; reversing each callback's block on its own would
 * leave the blocks themselves in forward order.
 */
static void SDL_Libretro_CollectRewindAudio(SDL_Libretro* lr, const int16_t* data, size_t frames) {
    if (!lr->core.audioStream || frames == 0) return;

    // Anything beyond the queue's hard cap would be dropped anyway.
    size_t maxFrames = (size_t)lr->core.audioQueueThresholdBytes * 2 / (sizeof(int16_t) * 2);
    if (lr->core.rewindAudioFrames >= maxFrames) return;
    if (frames > maxFrames - lr->core.rewindAudioFrames) frames = maxFrames - lr->core.rewindAudioFrames;

    size_t needed = lr->core.rewindAudioFrames + frames;
    if (needed > lr->core.rewindAudioCapacity) {
        size_t capacity = lr->core.rewindAudioCapacity ? lr->core.rewindAudioCapacity * 2 : 2048;
        while (capacity < needed) capacity *= 2;
        int16_t* buffer = (int16_t*)SDL_realloc(lr->core.rewindAudioBuffer, capacity * sizeof(int16_t) * 2);
        if (!buffer) return; // Out of memory: drop this block.
        lr->core.rewindAudioBuffer = buffer;
        lr->core.rewindAudioCapacity = capacity;
    }

    SDL_memcpy(lr->core.rewindAudioBuffer + lr->core.rewindAudioFrames * 2, data, frames * sizeof(int16_t) * 2);
    lr->core.rewindAudioFrames = needed;
}

/**
 * @internal
 * Queue the audio collected during a rewind step in reverse frame order.
 *
 * Call after the step's retro_run(), while rewindActive is still set. The
 * whole step's audio is emitted back-to-front, and since steps are replayed
 * newest-to-oldest the result is clean time-reversed audio (the classic
 * "rewind" sound) rather than forward chirps.
 */
static void SDL_Libretro_FlushRewindAudio(SDL_Libretro* lr) {
    if (!lr) return;

    // Gather the step's leftover retro_audio_sample() frames first.
    SDL_Libretro_FlushSingleSamples(lr);

    size_t frames = lr->core.rewindAudioFrames;
    lr->core.rewindAudioFrames = 0;
    if (frames == 0) return;

    int16_t* buffer = lr->core.rewindAudioBuffer;
    for (size_t i = 0, j = frames - 1; i < j; i++, j--) {
        int16_t left = buffer[i * 2];
        int16_t right = buffer[i * 2 + 1];
        buffer[i * 2] = buffer[j * 2];
        buffer[i * 2 + 1] = buffer[j * 2 + 1];
        buffer[j * 2] = left;
        buffer[j * 2 + 1] = right;
    }
    SDL_Libretro_QueueAudio(lr, buffer, (int)(frames * sizeof(int16_t) * 2));
}

/**
 * Update the audio stream's consumption rate using dynamic-rate-control (DRC).
 *
 * The frequency ratio scales how fast SDL consumes queued input: `speed` makes
 * fast-forward/slow-mo track pitch and sample consumption, while `drcAdjustment`
 * is a tiny nudge that holds the queue near 50% fill so it never slowly drifts
 * to empty (underrun) or full (drops).
 *
 * DRC nudging is proportional-only and runs at every forward speed, so slow-mo
 * and fast-forward get the same drift correction as normal play. The end result
 * is smooth audio across potentially laggy frames.
 */
static void SDL_Libretro_UpdateDRC(SDL_Libretro* lr, float speed) {
    if (!lr || !lr->core.audioStream) return;

    // There is no need to update DRC when the speed is <= 0, so leave
    // the current ratio untouched while stopped.
    if (speed <= 0.0f) return;

    // Without a valid fill target, there's nothing to tweak.
    if (lr->core.audioQueueThresholdBytes <= 0) {
        SDL_Libretro_SetAudioRatio(lr, speed);
        return;
    }

    int queued = SDL_GetAudioStreamQueued(lr->core.audioStream);
    if (queued < 0) return; // Ignore SDL errors.

    // The queue ran dry (an underrun, or playback resuming after a pause):
    // start again from the target fill rather than one jitter away from the
    // next underrun.
    if (queued == 0) {
        SDL_Libretro_PrefillAudio(lr);
        queued = SDL_GetAudioStreamQueued(lr->core.audioStream);
        if (queued < 0) return;
    }

    // Hold the queue near 50% fill at every speed. Consumption already tracks `speed` (ratio = speed * adj), so slow-mo and fast-forward stay balanced and the small nudge corrects residual clock drift either way. Gating this to normal speed let the queue drift and underrun (audible in slow motion, where audio bursts are spaced farther apart).
    double drift = (double)queued / (double)lr->core.audioQueueThresholdBytes - 0.5; // > + full, - empty
    lr->core.drcDriftAvg += 0.0625 * (drift - lr->core.drcDriftAvg);
    double adj = 1.0 + SDL_LIBRETRO_AUDIO_DRC_MAX_DELTA * (2.0 * lr->core.drcDriftAvg);
    adj = SDL_clamp(adj, 1.0 - SDL_LIBRETRO_AUDIO_DRC_MAX_DELTA, 1.0 + SDL_LIBRETRO_AUDIO_DRC_MAX_DELTA);

    lr->core.drcAdjustment = (float)adj;
    SDL_Libretro_SetAudioRatio(lr, speed * (float)adj);
}

/**
 * Recompute the audio queue latency threshold from the current sample rate and requested latency.
 *
 * The latency is the application's (SDL_Libretro_SetAudioLatency()), raised
 * to the core's RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY when that's
 * higher; a core can ask for more latency, but never lower the application's.
 * Either way it's clamped to SDL_LIBRETRO_AUDIO_MAX_LATENCY_MS.
 *
 * DRC targets half of this fill level; the hard drop cap in
 * SDL_Libretro_QueueAudio() sits at double it.
 *
 * @see SDL_LIBRETRO_AUDIO_DEFAULT_LATENCY_MS
 * @see SDL_LIBRETRO_AUDIO_MAX_LATENCY_MS
 *
 * @return The effective latency in milliseconds.
 */
static unsigned SDL_Libretro_UpdateAudioThreshold(SDL_Libretro* lr) {
    unsigned latencyMs = SDL_Libretro_GetAudioLatency(lr);
    if (lr->core.minimumAudioLatencyMs > latencyMs) latencyMs = lr->core.minimumAudioLatencyMs;

    if (latencyMs > SDL_LIBRETRO_AUDIO_MAX_LATENCY_MS) latencyMs = SDL_LIBRETRO_AUDIO_MAX_LATENCY_MS;

    // Bound the byte count before the cast too, as the sample rate is the core's to report; the hard cap doubles it and must still fit an int.
    double thresholdBytes = SDL_Libretro_GetSampleRate(lr) * latencyMs / 1000.0 * (double)(sizeof(int16_t) * 2);
    int threshold = thresholdBytes < (double)(SDL_MAX_SINT32 / 4) ? (int)thresholdBytes : SDL_MAX_SINT32 / 4;

    // Keep at least a few audio batches of headroom so back-pressure + DRC can function; a tiny latency (or a low sample rate, where each batch spans more time) would otherwise size the queue below a single batch and drop almost everything.
    int minThreshold = 4 * (SDL_LIBRETRO_AUDIO_SINGLE_SAMPLE_BUFFER_SIZE * (int)(sizeof(int16_t) * 2));
    lr->core.audioQueueThresholdBytes = threshold > minThreshold ? threshold : minThreshold;
    return latencyMs;
}

/**
 * Reports the audio buffer's occupancy to the core via the callback it
 * registered with RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK.
 *
 * Per the libretro spec this is invoked right before each retro_run(). A core
 * uses it to attempt frame-skipping when an underrun (audible "crackle") looms.
 *
 * @see RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK
 */
static void SDL_Libretro_ReportAudioBufferStatus(SDL_Libretro* lr) {
    if (!lr || !lr->core.audio_buffer_status.callback) return;

    /**
     * Whether the frontend's audio buffer is in use (a stream is open).
     */
    bool active = (lr->core.audioStream != NULL);

    /**
     * Queued bytes as a percentage (0-100) of the latency threshold.
     *
     * DRC holds the queue near half of it, so a healthy queue reads ~50%.
     * (The hard drop cap sits at twice the threshold, which clamps to 100%.)
     *
     * @see SDL_Libretro_UpdateAudioThreshold
     */
    unsigned occupancy = 0;

    /**
     * Set when fewer than one frame's worth of samples remain queued, so the device is at risk of starving on the next frame.
     */
    bool underrunLikely = false;

    if (active && lr->core.audioQueueThresholdBytes > 0) {
        int queued = SDL_GetAudioStreamQueued(lr->core.audioStream);
        if (queued < 0) queued = 0;

        double pct = (double)queued * 100.0 / (double)lr->core.audioQueueThresholdBytes;
        occupancy = (unsigned)(pct > 100.0 ? 100.0 : pct);

        // One frame drains sampleRate/fps stereo int16 samples; if fewer than that are queued, the next frame risks starving the device.
        double fps = lr->core.fps > 0.0 ? lr->core.fps : 60.0;
        int frameBytes = (int)(SDL_Libretro_GetSampleRate(lr) / fps * (double)(sizeof(int16_t) * 2));
        underrunLikely = (queued < frameBytes);
    }

    lr->core.audio_buffer_status.callback(active, occupancy, underrunLikely);
}

/**
 * Initialize the audio for the given libretro context.
 */
static bool SDL_Libretro_InitAudio(SDL_Libretro* lr) {
    if (!SDL_Libretro_IsCoreReady(lr)) {
        SDL_SetError("[SDL_Libretro] No core loaded");
        return false;
    }

    SDL_Libretro_CloseAudio(lr);

    SDL_Libretro_UpdateAudioThreshold(lr);
    double sampleRate = SDL_Libretro_GetSampleRate(lr);

    SDL_AudioSpec spec;
    // Truncating a fractional core rate (e.g. the SNES's 32040.5 Hz) is fine:
    // DRC absorbs sub-Hz drift, so don't bother rounding here.
    spec.freq = (int)sampleRate;
    // Match the S16 interleaved-stereo format cores deliver; SDL converts to
    // the device format internally, so samples are pushed straight through.
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;

    lr->core.audioStream = SDL_OpenAudioDeviceStream(
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
        &spec,
        NULL,
        (void*)lr);

    if (!lr->core.audioStream) {
        SDL_SetError("[SDL_Libretro] Failed to open audio device: %s", SDL_GetError());
        return false;
    }

    // Fresh drop-warning budget for this stream (InitAudio may run again on reopen).
    lr->core.audioDropWarnCount = 0;
    lr->core.audioReinitPending = false;

    // Dynamic Rate Control
    lr->core.drcAdjustment = 1.0f;
    lr->core.drcDriftAvg = 0.0;

    // A reinit can land while paused (speed 0) or rewinding (speed < 0), and
    // SDL rejects frequency ratios outside [0.01, 100] — failing here would
    // tear the stream back down and leave audio dead. Seed a valid ratio;
    // SetSpeed/UpdateDRC apply the real one as soon as playback moves.
    float ratio = SDL_fabsf(lr->core.speed) * lr->core.drcAdjustment;
    if (ratio < 0.01f) ratio = 1.0f;
    if (!SDL_Libretro_SetAudioRatio(lr, ratio)) {
        SDL_SetError("[SDL_Libretro] Failed to set audio frequency: %s", SDL_GetError());
        SDL_DestroyAudioStream(lr->core.audioStream);
        lr->core.audioStream = NULL;
        return false;
    }

    // Volume
    SDL_SetAudioStreamGain(lr->core.audioStream, lr->volume);

    // Start with headroom, so the first frames don't underrun while DRC ramps up.
    SDL_Libretro_PrefillAudio(lr);
    SDL_ResumeAudioStreamDevice(lr->core.audioStream);

    // Audio Callback
    if (lr->core.audio_callback.set_state) {
        lr->core.audio_callback.set_state(true);
    }

    SDL_Log("[SDL_Libretro] Audio initialized [%d Channels @ %d Hz]", spec.channels, spec.freq);

    return true;
}

static void SDL_Libretro_CloseAudio(SDL_Libretro* lr) {
    if (!lr) return;

    // Audio Callback
    if (lr->core.audio_callback.set_state) {
        lr->core.audio_callback.set_state(false);
    }

    if (lr->core.audioStream) {
        SDL_DestroyAudioStream(lr->core.audioStream);
        lr->core.audioStream = NULL;
    }

    SDL_free(lr->core.rewindAudioBuffer);
    lr->core.rewindAudioBuffer = NULL;
    lr->core.rewindAudioFrames = 0;
    lr->core.rewindAudioCapacity = 0;
}

/**
 * Set the desired minimum audio latency for the audio stream.
 *
 * The setting carries across cores. A core asking for more latency through
 * RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY raises the latency in effect
 * while it's loaded, without changing this setting. The latency in effect
 * never exceeds SDL_LIBRETRO_AUDIO_MAX_LATENCY_MS.
 *
 * @param lr the libretro context.
 * @param latencyMs the minimum latency in milliseconds, or 0 for SDL_LIBRETRO_AUDIO_DEFAULT_LATENCY_MS.
 *
 * @see SDL_LIBRETRO_AUDIO_DEFAULT_LATENCY_MS
 * @see SDL_Libretro_GetAudioLatency()
 */
void SDL_Libretro_SetAudioLatency(SDL_Libretro* lr, unsigned latencyMs) {
    if (!lr) return;
    lr->audioLatencyMs = latencyMs;

    // When the Audio Latency changes, make sure to update the threshold too.
    if (lr->core.audioStream) {
        SDL_Libretro_UpdateAudioThreshold(lr);
    }
}

/**
 * Get the minimum audio latency for the audio stream.
 *
 * @param lr the libretro context.
 * @returns the latency in milliseconds set with SDL_Libretro_SetAudioLatency(), SDL_LIBRETRO_AUDIO_DEFAULT_LATENCY_MS when none was set, or 0 when lr is NULL.
 *
 * @see SDL_Libretro_SetAudioLatency()
 */
unsigned SDL_Libretro_GetAudioLatency(const SDL_Libretro* lr) {
    if (!lr) return 0;
    return lr->audioLatencyMs ? lr->audioLatencyMs : SDL_LIBRETRO_AUDIO_DEFAULT_LATENCY_MS;
}

/**
 * Get the audio sample rate the loaded core outputs at.
 *
 * Reported by the core through retro_get_system_av_info() when the game loads,
 * and updated by RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO.
 *
 * @param lr the libretro context.
 * @returns the sample rate in Hz, or SDL_LIBRETRO_AUDIO_DEFAULT_SAMPLE_RATE when lr is NULL or the core hasn't reported one.
 */
double SDL_Libretro_GetSampleRate(const SDL_Libretro* lr) {
    return (lr && lr->core.sampleRate > 0.0) ? lr->core.sampleRate : SDL_LIBRETRO_AUDIO_DEFAULT_SAMPLE_RATE;
}

static void SDL_Libretro_AudioSample(int16_t left, int16_t right) {
    SDL_Libretro* lr = SDL_Libretro_active;
    if (!lr) return;

    if (lr->core.singleSampleCount >= SDL_LIBRETRO_AUDIO_SINGLE_SAMPLE_BUFFER_SIZE) {
        SDL_Libretro_FlushSingleSamples(lr);
    }

    size_t idx = lr->core.singleSampleCount * 2;
    lr->core.singleSampleBuffer[idx] = left;
    lr->core.singleSampleBuffer[idx + 1] = right;
    lr->core.singleSampleCount++;
}

static size_t SDL_Libretro_AudioSampleBatch(const int16_t* data, size_t frames) {
    SDL_Libretro* lr = SDL_Libretro_active;
    if (!lr || !lr->core.audioStream || frames == 0) return frames;

    if (lr->core.singleSampleCount > 0) {
        SDL_Libretro_FlushSingleSamples(lr);
    }

    // While rewinding, hold this step's audio to be reversed once the step ends.
    if (lr->rewindActive) {
        SDL_Libretro_CollectRewindAudio(lr, data, frames);
        return frames;
    }

    SDL_Libretro_QueueAudio(lr, data, (int)(frames * sizeof(int16_t) * 2));
    return frames;
}

static void SDL_Libretro_FlushSingleSamples(SDL_Libretro* lr) {
    if (!lr || lr->core.singleSampleCount == 0) return;

    // While rewinding, hold the buffered frames to be reversed once the step ends.
    if (lr->rewindActive) {
        SDL_Libretro_CollectRewindAudio(lr, lr->core.singleSampleBuffer, lr->core.singleSampleCount);
        lr->core.singleSampleCount = 0;
        return;
    }

    SDL_Libretro_QueueAudio(lr, lr->core.singleSampleBuffer, (int)(lr->core.singleSampleCount * sizeof(int16_t) * 2));
    lr->core.singleSampleCount = 0;
}

// Microphone

#ifndef SDL_LIBRETRO_MIC_DEFAULT_RATE
/**
 * The default sample rate for recording microphone input.
 *
 * @see SDL_Libretro_MicOpen()
 */
#define SDL_LIBRETRO_MIC_DEFAULT_RATE 44100
#endif

#ifndef SDL_LIBRETRO_MIC_MAX_QUEUED_MS
/**
 * The most captured microphone audio kept for the core, in milliseconds.
 *
 * Older audio is discarded when the core reads, so it doesn't get stale
 * input after a stretch of not reading (paused, menu open).
 *
 * @see SDL_Libretro_MicRead()
 */
#define SDL_LIBRETRO_MIC_MAX_QUEUED_MS 250
#endif

static retro_microphone_t* SDL_Libretro_MicOpen(const retro_microphone_params_t* params) {
    SDL_Libretro* lr = SDL_Libretro_active;
    if (!lr) return NULL;

    // Only one microphone is supported. Handing back the open one would give
    // the core two handles to the same mic, and closing either frees both.
    if (lr->core.microphone) {
        SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "[SDL_Libretro] Microphone already open");
        return NULL;
    }

    unsigned rate = (params && params->rate > 0) ? params->rate : SDL_LIBRETRO_MIC_DEFAULT_RATE;

    SDL_AudioSpec spec;
    spec.freq = (int)rate;
    spec.format = SDL_AUDIO_S16;
    spec.channels = 1;

    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, NULL, (void*)lr);
    if (!stream) {
        SDL_LogError(SDL_LOG_CATEGORY_AUDIO, "[SDL_Libretro] Failed to open microphone: %s", SDL_GetError());
        return NULL;
    }

    SDL_LibretroMicrophone* mic = (SDL_LibretroMicrophone*)SDL_calloc(1, sizeof(*mic));
    if (!mic) {
        SDL_DestroyAudioStream(stream);
        SDL_OutOfMemory();
        return NULL;
    }

    mic->stream = stream;
    mic->rate = rate;
    mic->active = false;
    mic->lr = lr;
    lr->core.microphone = mic;

    SDL_Log("[SDL_Libretro] Microphone opened (%u Hz)", rate);
    return (retro_microphone_t*)mic;
}

static void SDL_Libretro_MicClose(retro_microphone_t* microphone) {
    SDL_LibretroMicrophone* mic = (SDL_LibretroMicrophone*)microphone;
    if (!mic) return;

    // Dereference from the core if it's actively referencing itself.
    if (mic->lr && mic->lr->core.microphone == mic) {
        mic->lr->core.microphone = NULL;
    }

    // Destroy the stream.
    if (mic->stream) {
        SDL_DestroyAudioStream(mic->stream);
        mic->stream = NULL;
    }
    SDL_free(mic);
}

static bool SDL_Libretro_MicGetParams(const retro_microphone_t* microphone, retro_microphone_params_t* params) {
    const SDL_LibretroMicrophone* mic = (const SDL_LibretroMicrophone*)microphone;
    if (!mic || !params) return false;
    params->rate = mic->rate;
    return true;
}

static bool SDL_Libretro_MicSetState(retro_microphone_t* microphone, bool state) {
    SDL_LibretroMicrophone* mic = (SDL_LibretroMicrophone*)microphone;
    if (!mic || !mic->stream) return false;

    bool ok;
    if (state) {
        ok = SDL_ResumeAudioStreamDevice(mic->stream);
    }
    else {
        ok = SDL_PauseAudioStreamDevice(mic->stream);
    }

    // If the state changed successfully, update it accordingly.
    if (ok) {
        mic->active = state;
    }
    return ok;
}

static bool SDL_Libretro_MicGetState(const retro_microphone_t* microphone) {
    const SDL_LibretroMicrophone* mic = (const SDL_LibretroMicrophone*)microphone;
    if (!mic) return false;
    return mic->active;
}

static int SDL_Libretro_MicRead(retro_microphone_t* microphone, int16_t* samples, size_t num_samples) {
    SDL_LibretroMicrophone* mic = (SDL_LibretroMicrophone*)microphone;

    // Per libretro.h: -1 when the microphone is disabled or on error; 0 only means no samples yet.
    if (!mic || !mic->stream || !mic->active || !samples) return -1;
    if (num_samples == 0) return 0;
    if (num_samples > (size_t)SDL_MAX_SINT32 / sizeof(int16_t)) num_samples = (size_t)SDL_MAX_SINT32 / sizeof(int16_t);
    int wanted = (int)(num_samples * sizeof(int16_t));

    // The stream keeps filling while the core isn't reading (paused, menu
    // open). Drop the oldest capture beyond the bound, so the core gets
    // recent audio instead of working through a stale backlog.
    int bound = (int)((Uint64)mic->rate * SDL_LIBRETRO_MIC_MAX_QUEUED_MS / 1000) * (int)sizeof(int16_t);
    if (bound < wanted) bound = wanted;
    int excess = SDL_GetAudioStreamAvailable(mic->stream) - bound;
    excess -= excess % (int)sizeof(int16_t); // Keep whole samples.
    while (excess > 0) {
        int16_t discard[1024];
        int got = SDL_GetAudioStreamData(mic->stream, discard, excess > (int)sizeof(discard) ? (int)sizeof(discard) : excess);
        if (got <= 0) break;
        excess -= got;
    }

    int bytes = SDL_GetAudioStreamData(mic->stream, samples, wanted);
    if (bytes < 0) return -1;
    return bytes / (int)sizeof(int16_t);
}

static void SDL_Libretro_CloseMicrophone(SDL_Libretro* lr) {
    if (!lr || !lr->core.microphone) return;
    SDL_Libretro_MicClose((retro_microphone_t*)lr->core.microphone);
    lr->core.microphone = NULL;
}

#endif /* SDL_LIBRETRO_AUDIO_IMPL_ONCE */
