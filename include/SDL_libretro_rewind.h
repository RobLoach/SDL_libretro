/**
 * SDL_libretro - rewind
 *
 * Capturing states into the rewind buffer, the optional delta encoding
 * (SDL_LIBRETRO_ENABLE_REWIND_DELTA), its memory budget, and stepping back.
 * Included by SDL_libretro_serialize.h.
 *
 * @file SDL_libretro_rewind.h
 */

#if defined(SDL_LIBRETRO_SERIALIZE_IMPL_ONCE) && !defined(SDL_LIBRETRO_REWIND_IMPL_ONCE)
#define SDL_LIBRETRO_REWIND_IMPL_ONCE

#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA

/**
 * @internal
 * Worst-case encoded size of a delta over `len` bytes.
 *
 * Reached when every byte differs: the whole buffer becomes one literal run,
 * emitted in chunks of at most 128 bytes each prefixed by a one-byte header.
 * That is `len` data bytes plus ceil(len/128) headers; `len/128 + 1` is a tight
 * integer upper bound on the header count. Sizing the reusable encode scratch to
 * this lets the capture path encode in a single pass instead of a sizing pass
 * followed by a real one.
 *
 * @see SDL_LIBRETRO_ENABLE_REWIND_DELTA
 */
static size_t SDL_Libretro_RewindMaxEncodedSize(size_t len) {
    return len + (len / 128) + 1;
}

/**
 * @internal
 * Count the leading bytes that match between two buffers, scanning a machine word at a time and only dropping to a byte compare for the final partial word.
 *
 * The encoder spends most of its time skipping over the unchanged bulk of a serialized state; a per-byte compare there is the dominant capture cost for multi-megabyte cores. Comparing `sizeof(size_t)` bytes per step cuts that scan several-fold. This only accelerates *matching* runs: a whole-word inequality means "at least one byte differs", not "all differ", so the differing-byte scan in the literal path stays byte-wise. Endianness is irrelevant, it only asks whether the words are equal. SDL_memcpy is `memcpy`, so each fixed-size load lowers to a single (possibly unaligned) word read.
 *
 * @see SDL_Libretro_RewindEncodeDelta()
 */
static size_t SDL_Libretro_RewindMatchRun(const unsigned char* a, const unsigned char* b, size_t max) {
    size_t i = 0;
    for (; i + sizeof(size_t) <= max; i += sizeof(size_t)) {
        size_t wa, wb;
        SDL_memcpy(&wa, a + i, sizeof(size_t));
        SDL_memcpy(&wb, b + i, sizeof(size_t));
        if (wa != wb) break;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}

/**
 * @internal
 * Rewind: delta-compressed circular buffer.
 *
 * Instead of storing full serialized states, each entry holds an RLE-compressed XOR delta between consecutive captures. A single full "reference" state is kept; on rewind the delta is XOR'd back to reconstruct the previous state.
 *
 * Encoding format (operates on the XOR of two serialized states):
 *   0x00 LL HH - skip (LL | HH<<8) unchanged bytes (extended, 1-65535)
 *   0x01-0x7F - skip 1-127 unchanged bytes (short)
 *   0x80-0xFF - (tag & 0x7F)+1 literal XOR bytes follow (1-128)
 *
 * A matching run between two changed regions shorter than kMinSkip is folded into the surrounding literal run (emitted as zero XOR bytes) instead of as a skip: breaking a literal costs a skip tag plus a fresh literal header, so a skip only pays for itself once the gap is at least that long. Skips of 128-254 bytes use two short codes (2 bytes) rather than the extended form (3 bytes).
 */
static size_t SDL_Libretro_RewindEncodeDelta(const unsigned char* cur, const unsigned char* ref, size_t len, unsigned char* out, size_t outCap) {
    // A matching gap shorter than this is cheaper to fold into a literal than to emit as a skip. A skip also forces a new literal header afterwards.
    const size_t kMinSkip = 3;

    size_t op = 0, i = 0;
    while (i < len) {
        if (cur[i] == ref[i]) {
            size_t run = SDL_Libretro_RewindMatchRun(cur + i, ref + i, len - i);
            i += run;
            while (run > 0) {
                if (run <= 127) {
                    if (out) {
                        if (op >= outCap) return 0;
                        out[op] = (unsigned char)run;
                    }
                    op++;
                    run = 0;
                }
                else if (run < 255) {
                    // Two short skips (2 bytes) beat one extended skip (3)
                    if (out) {
                        if (op >= outCap) return 0;
                        out[op] = 127;
                    }
                    op++;
                    run -= 127;
                }
                else {
                    size_t chunk = run > 65535 ? 65535 : run;
                    if (out) {
                        if (op + 3 > outCap) return 0;
                        out[op] = 0x00;
                        out[op + 1] = (unsigned char)(chunk & 0xFF);
                        out[op + 2] = (unsigned char)(chunk >> 8);
                    }
                    op += 3;
                    run -= chunk;
                }
            }
        }
        else {
            // Literal segment: a span of differing bytes that absorbs any matching gaps shorter than kMinSkip (folded as zero XOR bytes).
            size_t segStart = i;
            size_t segEnd = i;
            size_t j = i;
            for (;;) {
                while (j < len && cur[j] != ref[j]) j++;
                segEnd = j;
                if (j >= len) break;
                size_t gapStart = j;
                j += SDL_Libretro_RewindMatchRun(cur + j, ref + j, len - j);
                if ((j - gapStart) >= kMinSkip || j >= len) break;
            }
            i = segEnd;
            for (size_t pos = segStart; pos < segEnd;) {
                size_t chunk = segEnd - pos;
                if (chunk > 128) chunk = 128;
                if (out) {
                    if (op + 1 + chunk > outCap) return 0;
                    out[op] = (unsigned char)(0x80 | (chunk - 1));
                }
                op++;
                for (size_t k = pos; k < pos + chunk; k++) {
                    if (out) out[op] = cur[k] ^ ref[k];
                    op++;
                }
                pos += chunk;
            }
        }
    }
    return op;
}

/**
 * @internal
 * Apply an encoded XOR delta to the `state` in place, reconstructing the prior state.
 *
 * Walks the delta produced by SDL_Libretro_RewindEncodeDelta(): skip codes advance past unchanged bytes, literal codes XOR their bytes into `state`. Given the newer serialized state in `state`, this yields the older one.
 *
 * @returns true on success, false if the delta is malformed (a code runs past the
 *          end of the delta or `state`).
 */
static bool SDL_Libretro_RewindDecodeDelta(const unsigned char* delta, size_t deltaLen, unsigned char* state, size_t stateLen) {
    size_t dp = 0, sp = 0;
    while (dp < deltaLen && sp < stateLen) {
        unsigned char tag = delta[dp++];
        if (tag == 0x00) {
            if (dp + 2 > deltaLen) return false;
            size_t skip = delta[dp] | ((size_t)delta[dp + 1] << 8);
            dp += 2;
            sp += skip;
        }
        else if (tag <= 0x7F) {
            sp += tag;
        }
        else {
            size_t count = (tag & 0x7F) + 1;
            if (dp + count > deltaLen || sp + count > stateLen) return false;
            for (size_t j = 0; j < count; j++)
                state[sp++] ^= delta[dp++];
        }
    }
    return (sp <= stateLen);
}

#endif /* SDL_LIBRETRO_ENABLE_REWIND_DELTA */

/**
 * @internal
 * Allocate the rewind buffers for the loaded game's current serialize size.
 *
 * Leaves the rewind settings alone, so a core that reports no state size yet can be retried later. An allocation failure is logged and remembered in `rewindAllocFailed`, which stops SDL_Libretro_RewindCapture() retrying it on every frame.
 *
 * @returns true on success, false when the core reports no state size or on allocation failure.
 */
static bool SDL_Libretro_RewindAllocate(SDL_Libretro* lr) {
    size_t slotSize = lr->core.symbols.retro_serialize_size();
    if (slotSize == 0) {
        SDL_SetError("[SDL_Libretro] Core does not support serialization");
        return false;
    }

    // Cores that flag their state as incomplete warn the frontend not to rely on it for frame-sensitive features (netplay, rerecording).
    if (lr->core.serializationQuirks & RETRO_SERIALIZATION_QUIRK_INCOMPLETE) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Core reports incomplete serialization, so rewind may be unreliable");
    }

    // Initialize the rewind slots.
    unsigned char* ref = (unsigned char*)SDL_calloc(1, slotSize);
    unsigned char* scratch = (unsigned char*)SDL_malloc(slotSize);
    SDL_LibretroRewindDelta* entries = (SDL_LibretroRewindDelta*)SDL_calloc(lr->rewindCapacity, sizeof(*entries));
    unsigned char* encScratch = NULL;
    bool ok = (ref && scratch && entries);
#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
    // Delta mode keeps a reusable worst-case-sized buffer for single-pass encoding. Full-state mode stores raw snapshots and needs none.
    encScratch = (unsigned char*)SDL_malloc(SDL_Libretro_RewindMaxEncodedSize(slotSize));
    ok = ok && (encScratch != NULL);
#endif
    if (!ok) {
        SDL_free(ref);
        SDL_free(scratch);
        SDL_free(encScratch);
        SDL_free(entries);
        if (!lr->rewindAllocFailed) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to allocate rewind buffers (%u snapshots, %zu byte states), so rewind is unavailable", lr->rewindCapacity, slotSize);
        }
        lr->rewindAllocFailed = true;
        SDL_SetError("[SDL_Libretro] Failed to allocate rewind buffers");
        return false;
    }

    // Set the initial state.
    lr->rewindReference = ref;
    lr->rewindScratch = scratch;
    lr->rewindEncodeScratch = encScratch; // NULL in full-state mode
    lr->rewindEntries = entries;
    lr->rewindSlotSize = slotSize;
    lr->rewindBytes = 0;
    lr->rewindHead = 0;
    lr->rewindCount = 0;
    lr->rewindFrameCounter = 0;
    lr->rewindHasReference = false;
    lr->rewindActive = false;
    lr->rewindAllocFailed = false;
    return true;
}

/**
 * Enable or disable the rewind system.
 *
 * When enabled, a circular buffer of serialized core states is maintained so that setting a negative speed (via SDL_Libretro_SetSpeed()) rewinds gameplay. The buffer is allocated lazily once a game is loaded and the core's serialize size is known. The setting itself carries across games and cores: a core that reports no state size yet (see RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE) gets its buffer once it does.
 *
 * History is bounded by two independent limits: the snapshot count (`bufferFrames`) and the delta memory budget (see SDL_Libretro_SetRewindMemoryLimit(), which defaults to SDL_LIBRETRO_REWIND_DEFAULT_MAX_BYTES at context creation). Whichever is reached first caps the rewind depth. This call does not change the memory budget, a budget you set beforehand, including 0 (unbounded), is preserved.
 *
 * Enable `SDL_LIBRETRO_ENABLE_REWIND_DELTA` to use the XOR compression between frames to reduce memory at the expense of performance.
 *
 * @param lr the libretro context.
 * @param enabled true to enable, false to disable.
 * @param bufferFrames maximum number of state snapshots to keep (0 for a sensible default of 300, roughly 5 seconds at 60 fps).
 * @param captureInterval capture a snapshot every N frames (0 for the default of 1, i.e. every frame). Provide a larger number in order to allow a longer rewind duration.
 * @returns true on success, false on allocation failure or if the loaded game reports no state size. Rewind stays enabled either way, and the buffer is allocated once it can be.
 * @see SDL_Libretro_SetRewindMemoryLimit()
 */
bool SDL_Libretro_SetRewindEnabled(SDL_Libretro* lr, bool enabled, unsigned bufferFrames, unsigned captureInterval) {
    if (!lr) {
        return SDL_InvalidParamError("lr");
    }

    SDL_Libretro_RewindFree(lr);

    if (!enabled) {
        lr->rewindEnabled = false;
        // Without rewind a negative speed would leave the game stuck.
        if (lr->core.speed < 0.0f) {
            SDL_Libretro_SetSpeed(lr, 1.0f);
        }
        return true;
    }

    // Sane defaults.
    if (bufferFrames == 0) bufferFrames = 300;
    if (captureInterval == 0) captureInterval = 1;

    lr->rewindEnabled = true;
    lr->rewindCapacity = bufferFrames;
    lr->rewindCaptureInterval = captureInterval;

    // The serialize size is only defined while a game is loaded, and for
    // RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE cores once it has run a frame,
    // so the buffer waits until then.
    if (!SDL_Libretro_IsStateReady(lr)) {
        return true;
    }
    return SDL_Libretro_RewindAllocate(lr);
}

/**
 * Check whether the rewind system is enabled (independent of current direction).
 *
 * @param lr the libretro context.
 * @returns true if rewind capture is enabled.
 */
bool SDL_Libretro_GetRewindEnabled(const SDL_Libretro* lr) {
    return lr && lr->rewindEnabled;
}

/**
 * Calculates the amount of rewind time remaining in the buffer.
 *
 * @param lr the libretro context.
 * @returns seconds of gameplay that can still be rewound, or 0.0 if rewind is disabled or the buffer is empty.
 */
double SDL_Libretro_GetRewindRemaining(const SDL_Libretro* lr) {
    if (!lr || !lr->rewindEnabled || lr->rewindCount == 0) return 0.0;
    double fps = lr->core.fps > 0.0 ? lr->core.fps : 60.0;
    return (double)lr->rewindCount * (double)lr->rewindCaptureInterval / fps;
}

/**
 * Get the approximate memory currently held by the rewind buffer, in bytes.
 *
 * Includes the encoded delta history plus the fixed reference/scratch buffers, the delta encode buffer (with SDL_LIBRETRO_ENABLE_REWIND_DELTA), the spare snapshot buffer and the entry table. Useful for debug overlays and tuning the memory limit.
 *
 * @param lr the libretro context.
 * @returns total bytes held by the rewind subsystem, or 0 if disabled.
 * @see SDL_Libretro_SetRewindMemoryLimit()
 */
size_t SDL_Libretro_GetRewindMemoryUsage(const SDL_Libretro* lr) {
    if (!lr || !lr->rewindEnabled) return 0;
    size_t total = lr->rewindBytes;
    if (lr->rewindReference) total += lr->rewindSlotSize;
    if (lr->rewindScratch) total += lr->rewindSlotSize;
#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
    if (lr->rewindEncodeScratch) total += SDL_Libretro_RewindMaxEncodedSize(lr->rewindSlotSize);
#endif
    total += lr->rewindSpareCapacity;
    if (lr->rewindEntries) total += (size_t)lr->rewindCapacity * sizeof(SDL_LibretroRewindDelta);
    return total;
}

/**
 * Set the maximum number of bytes of encoded delta history to retain.
 *
 * When the stored history exceeds this budget the oldest snapshots are dropped until it fits (the most recent snapshot is always kept), trading rewind duration for bounded memory. Applies immediately. Pass 0 to remove the byte limit and rely solely on the frame-count capacity.
 *
 * The budget defaults to SDL_LIBRETRO_REWIND_DEFAULT_MAX_BYTES at context creation. Whatever value is set here, including 0 (unbounded), persists across SDL_Libretro_SetRewindEnabled() calls.
 *
 * @param lr the libretro context.
 * @param maxBytes the budget in bytes, or 0 for unbounded.
 * @see SDL_Libretro_SetRewindEnabled()
 */
void SDL_Libretro_SetRewindMemoryLimit(SDL_Libretro* lr, size_t maxBytes) {
    if (!lr) return;
    lr->rewindMaxBytes = maxBytes;
    SDL_Libretro_RewindEvictToBudget(lr);
}

/**
 * Get the current rewind memory budget in bytes (0 if unbounded).
 *
 * @param lr the libretro context.
 * @returns the byte budget, or 0 if unbounded.
 */
size_t SDL_Libretro_GetRewindMemoryLimit(const SDL_Libretro* lr) {
    return lr ? lr->rewindMaxBytes : 0;
}

/**
 * Set the rewind memory budget by target duration instead of raw bytes.
 *
 * Computes the worst-case bytes needed to retain `seconds` of rewindable gameplay and forwards it to SDL_Libretro_SetRewindMemoryLimit(). The estimate is the number of snapshots that span the duration (the core's frame rate divided by the capture interval, times `seconds`) multiplied by the per-snapshot state size. With delta compression enabled (SDL_LIBRETRO_ENABLE_REWIND_DELTA) snapshots usually store far less than the full state, so this is a conservative upper bound that will typically hold longer than requested.
 *
 * The snapshot count (`bufferFrames` in SDL_Libretro_SetRewindEnabled()) is an independent limit; if it is smaller than the duration requires, it, not the byte budget, will cap the achievable rewind depth.
 *
 * Requires the core's serialize size to be known, so a game must be loaded, and have run a frame when the core sets RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE. A budget too large to represent is clamped to SDL_SIZE_MAX. Roughly the inverse of SDL_Libretro_GetRewindRemaining().
 *
 * @param lr the libretro context.
 * @param seconds the desired rewind duration in seconds (must be positive).
 * @returns true on success, false if `lr` or `seconds` is invalid or the core's serialize size is not yet available.
 * @see SDL_Libretro_SetRewindEnabled()
 * @see SDL_Libretro_SetRewindMemoryLimit()
 * @see SDL_Libretro_GetRewindRemaining()
 */
bool SDL_Libretro_SetRewindMemoryDuration(SDL_Libretro* lr, double seconds) {
    if (!lr) {
        return SDL_InvalidParamError("lr");
    }
    if (!(seconds > 0.0)) {
        SDL_SetError("[SDL_Libretro] Rewind duration must be positive");
        return false;
    }

    // Per-snapshot worst-case size. Prefer the size the rewind buffer is already
    // using; otherwise query the core directly so this works before rewind is enabled.
    size_t slotSize = lr->rewindSlotSize;
    if (slotSize == 0) {
        // Only defined while a game is loaded, like the save state functions.
        slotSize = SDL_Libretro_GetStateSize(lr);
    }
    if (slotSize == 0) {
        SDL_SetError("[SDL_Libretro] Rewind state size unknown; load a game on a serializable core first");
        return false;
    }

    double fps = (lr->core.fps > 0.0) ? lr->core.fps : 60.0;
    unsigned interval = (lr->rewindCaptureInterval > 0) ? lr->rewindCaptureInterval : 1;

    // Number of snapshots that cover the requested span, rounded up so the budget
    // never falls short of the duration. A span too long to count in a size_t,
    // or whose byte total would wrap, saturates instead.
    double snapshots = (seconds * fps) / (double)interval;
    if (snapshots < 1.0) snapshots = 1.0;
    size_t maxSnaps = SDL_SIZE_MAX / slotSize;
    size_t maxBytes = SDL_SIZE_MAX;
    if (snapshots < (double)maxSnaps) {
        size_t snaps = (size_t)snapshots;
        if ((double)snaps < snapshots) snaps++;
        if (snaps <= maxSnaps) maxBytes = snaps * slotSize;
    }

    SDL_Libretro_SetRewindMemoryLimit(lr, maxBytes);
    return true;
}

/**
 * @internal
 * Captures the current instance state into the rewind buffer.
 */
static void SDL_Libretro_RewindCapture(SDL_Libretro* lr) {
    if (!lr->rewindEnabled) return;

    // Some cores report no state size until they've run a frame
    // (RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE), so allocate once they do.
    // A failed allocation isn't retried: it would fail again on every frame.
    if (!lr->rewindReference) {
        if (lr->rewindAllocFailed || lr->core.symbols.retro_serialize_size() == 0 || !SDL_Libretro_RewindAllocate(lr)) return;
    }

    lr->rewindFrameCounter++;
    if (lr->rewindFrameCounter < lr->rewindCaptureInterval) return;
    lr->rewindFrameCounter = 0;

    // A core may change its serialize size mid-session
    // (RETRO_SERIALIZATION_QUIRK_CORE_VARIABLE_SIZE). The reference/scratch
    // buffers and every stored delta are sized to the old state, so resize the
    // working buffers and drop the now-incompatible history before continuing.
    // Without this, retro_serialize() into an undersized scratch fails and rewind
    // silently stops recording.
    size_t curSize = lr->core.symbols.retro_serialize_size();
    if (curSize == 0) return;
    if (curSize != lr->rewindSlotSize) {
        unsigned char* nref = (unsigned char*)SDL_calloc(1, curSize);
        unsigned char* nscr = (unsigned char*)SDL_malloc(curSize);
        unsigned char* nenc = NULL;
        bool ok = (nref && nscr);
#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
        nenc = (unsigned char*)SDL_malloc(SDL_Libretro_RewindMaxEncodedSize(curSize));
        ok = ok && (nenc != NULL);
#endif
        if (!ok) {
            SDL_free(nref);
            SDL_free(nscr);
            SDL_free(nenc);
            // Turn rewind off rather than retry the allocation on every capture.
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to resize rewind buffers to %zu byte states, disabling rewind", curSize);
            SDL_Libretro_SetRewindEnabled(lr, false, 0, 0);
            return;
        }
        SDL_free(lr->rewindReference);
        SDL_free(lr->rewindScratch);
        SDL_free(lr->rewindEncodeScratch);
        lr->rewindReference = nref;
        lr->rewindScratch = nscr;
        lr->rewindEncodeScratch = nenc; // NULL in full-state mode
        lr->rewindSlotSize = curSize;
        SDL_Libretro_ClearRewind(lr);
    }

    if (!lr->core.symbols.retro_serialize(lr->rewindScratch, lr->rewindSlotSize)) return;

    if (!lr->rewindHasReference) {
        SDL_memcpy(lr->rewindReference, lr->rewindScratch, lr->rewindSlotSize);
        lr->rewindHasReference = true;
        return;
    }

    // Store the step needed to walk back to the previous state. Both modes keep
    // `reference` holding the newest state and the slot holding the previous one,
    // so the head always represents "now" and step-back semantics are identical.
    SDL_LibretroRewindDelta* slot = &lr->rewindEntries[lr->rewindHead];
#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
    // Delta mode: encode the change between the new state (scratch) and the
    // previous one (reference) once into the reusable worst-case-sized buffer,
    // then copy just the produced bytes into the slot. The old approach ran the
    // encoder twice (a NULL pass to size, then a real pass), scanning the whole
    // state both times; for multi-megabyte states (e.g. PSX) that second pass
    // dominated capture cost. The copy here is only of the compressed delta.
    size_t storeSize = SDL_Libretro_RewindEncodeDelta(
        lr->rewindScratch,
        lr->rewindReference,
        lr->rewindSlotSize,
        lr->rewindEncodeScratch,
        SDL_Libretro_RewindMaxEncodedSize(lr->rewindSlotSize));
    if (storeSize == 0) return;

    // Reuse the slot's existing allocation when it's already big enough; only (re)allocate when the snapshot needs more room. At steady state this stops allocating entirely, avoiding a malloc/free on every captured frame.
    //
    // rewindBytes tracks allocated snapshot memory (capacity), so it stays accurate whether or not a slot is overwritten in place.
    if (slot->capacity < storeSize && lr->rewindSpareCapacity >= storeSize) {
        // The buffer of the snapshot last evicted for the byte budget fits, so take it rather than allocating.
        SDL_free(slot->data);
        lr->rewindBytes += lr->rewindSpareCapacity - slot->capacity;
        slot->data = lr->rewindSpare;
        slot->capacity = lr->rewindSpareCapacity;
        lr->rewindSpare = NULL;
        lr->rewindSpareCapacity = 0;
    }
    else if (slot->capacity < storeSize) {
        unsigned char* data = (unsigned char*)SDL_realloc(slot->data, storeSize);
        if (!data) return;
        lr->rewindBytes += storeSize - slot->capacity;
        slot->data = data;
        slot->capacity = storeSize;
    }
    SDL_memcpy(slot->data, lr->rewindEncodeScratch, storeSize);
    slot->length = storeSize;

    // Ping-pong: the freshly serialized state in `scratch` becomes the new reference, and the now-stale reference buffer is recycled as next frame's scratch (overwritten by the next retro_serialize). Swapping pointers avoids a full state-sized memcpy on every captured frame.
    unsigned char* swap = lr->rewindReference;
    lr->rewindReference = lr->rewindScratch;
    lr->rewindScratch = swap;
#else
    // Full-state mode. The slot must hold the previous state verbatim, which is exactly what `reference` already contains. Rather than memcpy a multi-MB state into the slot every frame, donate the reference buffer to the slot and recycle the slot's old (evicted) buffer as the next scratch, a few pointer assignments instead of a full state-sized copy. The new state in `scratch` becomes the reference. Both buffers are sized to slotSize, so in steady state no allocation happens at all.
    unsigned char* recycled = slot->data; // old state being evicted from this slot (NULL until first wrap)
    size_t recycledCap = slot->capacity;
    if (recycledCap < lr->rewindSlotSize && lr->rewindSpareCapacity == lr->rewindSlotSize) {
        // The buffer of the snapshot last evicted for the byte budget is the right size, so take it rather than allocating. Until the ring wraps the slot is empty, so this is what keeps a budget-limited buffer from allocating a state on every capture.
        SDL_free(recycled);
        recycled = lr->rewindSpare;
        recycledCap = lr->rewindSpareCapacity;
        lr->rewindSpare = NULL;
        lr->rewindSpareCapacity = 0;
    }
    else if (recycledCap < lr->rewindSlotSize) {
        // Slot's buffer can't serve as a full-state scratch; grow it before mutating anything so a failure leaves the ring and buffers untouched.
        unsigned char* grown = (unsigned char*)SDL_realloc(recycled, lr->rewindSlotSize);
        if (!grown) return;
        recycled = grown;
        recycledCap = lr->rewindSlotSize;
    }

    lr->rewindBytes += lr->rewindSlotSize - slot->capacity;
    slot->data = lr->rewindReference; // holds the previous state
    slot->length = lr->rewindSlotSize;
    slot->capacity = lr->rewindSlotSize;
    lr->rewindReference = lr->rewindScratch; // holds the new state
    lr->rewindScratch = recycled;
#endif

    lr->rewindHead = (lr->rewindHead + 1) % lr->rewindCapacity;
    if (lr->rewindCount < lr->rewindCapacity) {
        lr->rewindCount++;
    }

    // Keep total delta memory under the configured budget by dropping the oldest snapshots; this bounds worst-case memory for large/incompressible states.
    SDL_Libretro_RewindEvictToBudget(lr);
}

/**
 * @internal
 * Free a single delta slot and deduct its allocation from the byte total.
 */
static void SDL_Libretro_RewindFreeEntry(SDL_Libretro* lr, SDL_LibretroRewindDelta* entry) {
    lr->rewindBytes -= entry->capacity;
    SDL_free(entry->data);
    entry->data = NULL;
    entry->length = 0;
    entry->capacity = 0;
}

/**
 * @internal
 * Restore the previous snapshot from the rewind buffer (state only, no re-run).
 *
 * Reconstructs the previous state into the reference and hands it to the core via retro_unserialize. In delta mode the most recent delta is XOR'd back into the reference; in full-state mode the stored snapshot is copied over it. The consumed entry is freed. The caller is responsible for running the core afterwards if it needs fresh video/audio for the frame.
 */
static bool SDL_Libretro_RewindStepState(SDL_Libretro* lr) {
    if (!lr->rewindEnabled || !lr->rewindReference || lr->rewindCount == 0) return false;

    lr->rewindHead = (lr->rewindHead == 0) ? (lr->rewindCapacity - 1) : (lr->rewindHead - 1);
    lr->rewindCount--;

    SDL_LibretroRewindDelta* entry = &lr->rewindEntries[lr->rewindHead];
    if (!entry->data || entry->length == 0) return false;

#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
    bool reconstructed = SDL_Libretro_RewindDecodeDelta(entry->data, entry->length, lr->rewindReference, lr->rewindSlotSize);
#else
    // Full-state mode: the entry is the previous state verbatim.
    bool reconstructed = (entry->length == lr->rewindSlotSize);
    if (reconstructed) SDL_memcpy(lr->rewindReference, entry->data, lr->rewindSlotSize);
#endif

    SDL_Libretro_RewindFreeEntry(lr, entry);

    // A failed reconstruction (a malformed or partial XOR decode) or a rejected
    // unserialize leaves `reference` out of sync with the state the core still
    // holds, and the remaining deltas are anchored to a reference we can no
    // longer rebuild. Discard the now-untrustworthy history so the next forward
    // capture re-seeds from a clean serialize instead of encoding the next delta
    // against a corrupt base.
    if (!reconstructed || !lr->core.symbols.retro_unserialize(lr->rewindReference, lr->rewindSlotSize)) {
        SDL_Libretro_ClearRewind(lr);
        return false;
    }
    return true;
}

/**
 * @internal
 * Drop the oldest snapshots until the stored delta memory fits the budget.
 *
 * Always retains at least the most recent snapshot so a non-zero budget can't empty the buffer entirely. A zero budget means unbounded (no-op).
 *
 * One evicted buffer is kept as a spare, outside the budget, for the next capture to reuse. Otherwise a buffer held to its byte budget would free a snapshot and allocate another on every captured frame.
 */
static void SDL_Libretro_RewindEvictToBudget(SDL_Libretro* lr) {
    if (!lr->rewindEnabled || lr->rewindMaxBytes == 0 || !lr->rewindEntries) return;

    while (lr->rewindBytes > lr->rewindMaxBytes && lr->rewindCount > 1) {
        unsigned tail = (lr->rewindHead + lr->rewindCapacity - lr->rewindCount) % lr->rewindCapacity;
        SDL_LibretroRewindDelta* entry = &lr->rewindEntries[tail];
        if (!lr->rewindSpare && entry->data) {
            lr->rewindSpare = entry->data;
            lr->rewindSpareCapacity = entry->capacity;
            entry->data = NULL;
        }
        SDL_Libretro_RewindFreeEntry(lr, entry);
        lr->rewindCount--;
    }
}

/**
 * @internal
 * Discard all recorded rewind history without disabling rewind.
 *
 * Keeps the working buffers allocated; the next captured frame starts a fresh reference. Called internally after a discontinuity (state load, reset, serialize-size change, failed rewind step) so rewinding can't walk back across it into a stale timeline.
 *
 * @param lr the libretro context.
 */
static void SDL_Libretro_ClearRewind(SDL_Libretro* lr) {
    if (!lr) return;
    if (lr->rewindEntries) {
        for (unsigned i = 0; i < lr->rewindCapacity; i++) {
            SDL_free(lr->rewindEntries[i].data);
            lr->rewindEntries[i].data = NULL;
            lr->rewindEntries[i].length = 0;
            lr->rewindEntries[i].capacity = 0;
        }
    }
    SDL_free(lr->rewindSpare);
    lr->rewindSpare = NULL;
    lr->rewindSpareCapacity = 0;
    lr->rewindBytes = 0;
    lr->rewindHead = 0;
    lr->rewindCount = 0;
    lr->rewindFrameCounter = 0;
    lr->rewindHasReference = false;
}

/**
 * @internal
 * Frees the entire rewind buffer.
 */
static void SDL_Libretro_RewindFree(SDL_Libretro* lr) {
    // Clear the rewind data.
    SDL_Libretro_ClearRewind(lr);

    // Free all of the allocated memory.
    SDL_free(lr->rewindEntries);
    lr->rewindEntries = NULL;
    SDL_free(lr->rewindReference);
    lr->rewindReference = NULL;
    SDL_free(lr->rewindScratch);
    lr->rewindScratch = NULL;
    SDL_free(lr->rewindEncodeScratch);
    lr->rewindEncodeScratch = NULL;
    lr->rewindSlotSize = 0;
    lr->rewindActive = false;
    lr->rewindAllocFailed = false;
}

#endif /* SDL_LIBRETRO_REWIND_IMPL_ONCE */
